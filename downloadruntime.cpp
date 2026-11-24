#include "downloadruntime.h"

#include "downloadpage.h"
#include "playbackcoordinator.h"
#include "playablemedia.h"
#include "mediasourceresolver.h"
#include "playbackqueue.h"
#include "task_core/usertaskruntime.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

namespace
{
QString safeFileName(QString value)
{
    value.replace(
        QRegularExpression(QStringLiteral(R"([\\/:*?"<>|])")),
        QStringLiteral("_"));
    return value.trimmed();
}
}

DownloadRuntime::DownloadRuntime(QObject* parent)
    : QObject(parent)
    , m_resolver(new DefaultMediaSourceResolver(this))
{
    connect(m_resolver,
            &IMediaSourceResolver::mediaResolved,
            this,
            [this](quint64 operationId, const PlayableMedia& media) {
        const QString taskId = m_operationTasks.value(operationId);
        if (taskId.isEmpty() || !m_playbackCoordinator
            || !m_playbackCoordinator->requestMediaExport(
                operationId, media, m_operationOutputs.value(operationId)))
        {
            m_operationTasks.remove(operationId);
            m_operationOutputs.remove(operationId);
            if (!taskId.isEmpty() && m_taskRuntime)
            {
                m_taskRuntime->completeExternalTask(
                    taskId,
                    false,
                    {},
                    tr("媒体缺少稳定版本、长度或 HTTP Range 能力"));
            }
        }
    });
    connect(m_resolver,
            &IMediaSourceResolver::resolveFailed,
            this,
            [this](quint64 operationId, const MediaResolveError& error) {
        const QString taskId = m_operationTasks.take(operationId);
        m_operationOutputs.remove(operationId);
        if (!taskId.isEmpty() && m_taskRuntime)
        {
            m_taskRuntime->completeExternalTask(taskId, false, {}, error.message);
        }
    });
}

void DownloadRuntime::setPresentation(DownloadPage* page)
{
    m_page = page;
}

void DownloadRuntime::setMediaBaseUrl(const QUrl& baseUrl)
{
    m_mediaBaseUrl = baseUrl;
}

void DownloadRuntime::setLanConnectionService(
    ILanConnectionService* service)
{
    m_resolver->setLanConnectionService(service);
}

void DownloadRuntime::setPlaybackCoordinator(PlaybackCoordinator* coordinator)
{
    if (m_playbackCoordinator == coordinator)
    {
        return;
    }
    if (m_playbackCoordinator)
    {
        disconnect(m_playbackCoordinator, nullptr, this, nullptr);
    }
    m_playbackCoordinator = coordinator;
    if (!m_playbackCoordinator)
    {
        return;
    }
    connect(m_playbackCoordinator,
            &PlaybackCoordinator::mediaExportProgress,
            this,
            [this](quint64 operationId, int current, int total) {
        const QString taskId = m_operationTasks.value(operationId);
        if (taskId.isEmpty() || !m_taskRuntime)
        {
            return;
        }
        m_taskRuntime->updateExternalProgress(taskId, current, total);
        if (m_page && total > 0 && current >= total)
            m_page->updateTaskStatus(taskId, tr("正在校验并保存文件…"));
    });
    connect(m_playbackCoordinator,
            &PlaybackCoordinator::mediaExportReady,
            this,
            [this](quint64 operationId, const QString& outputPath) {
        const QString taskId = m_operationTasks.take(operationId);
        m_operationOutputs.remove(operationId);
        if (taskId.isEmpty() || !m_taskRuntime)
        {
            return;
        }
        m_taskRuntime->completeExternalTask(
            taskId, true, QJsonObject{{QStringLiteral("outputPath"), outputPath}}, {});
        if (m_page)
        {
            m_page->markTaskFinished(taskId, tr("下载完成：%1").arg(outputPath));
        }
        emit downloadFinished(outputPath);
    });
    connect(m_playbackCoordinator,
            &PlaybackCoordinator::mediaExportFailed,
            this,
            [this](quint64 operationId, const MediaCacheError& error) {
        const QString taskId = m_operationTasks.take(operationId);
        m_operationOutputs.remove(operationId);
        if (taskId.isEmpty() || !m_taskRuntime)
        {
            return;
        }
        m_taskRuntime->completeExternalTask(taskId, false, {}, error.message);
        if (m_page)
        {
            m_page->updateTaskStatus(taskId, tr("下载重试：%1").arg(error.message));
        }
    });
}

void DownloadRuntime::setTaskRuntime(UserTaskRuntime* taskRuntime)
{
    if (m_taskRuntime == taskRuntime)
    {
        return;
    }
    if (m_taskRuntime)
    {
        disconnect(m_taskRuntime, nullptr, this, nullptr);
    }
    m_taskRuntime = taskRuntime;
    if (!m_taskRuntime)
    {
        return;
    }
    connect(m_taskRuntime,
            &UserTaskRuntime::cacheExportRequested,
            this,
            [this](const UserTaskSnapshot& task) {
        if (!m_playbackCoordinator)
        {
            m_taskRuntime->completeExternalTask(
                task.taskId, false, {}, tr("播放缓存运行时不可用"));
            return;
        }
        const QJsonObject payload = task.payload;
        const quint64 operationId = m_nextOperationId++;
        m_operationTasks.insert(operationId, task.taskId);
        m_operationOutputs.insert(
            operationId,
            payload.value(QStringLiteral("outputPath")).toString());
        PlaybackQueueItem item;
        item.musicId = payload.value(QStringLiteral("mediaId")).toString();
        item.title = payload.value(QStringLiteral("title")).toString();
        item.artist = payload.value(QStringLiteral("artist")).toString();
        item.album = payload.value(QStringLiteral("album")).toString();
        item.url = QUrl(payload.value(QStringLiteral("sourceUrl")).toString());
        item.quality = payload.value(QStringLiteral("quality")).toString();
        item.requestContextId = payload.value(
            QStringLiteral("requestContextId")).toString();
        m_resolver->resolve(operationId, item);
    });
    connect(m_taskRuntime,
            &UserTaskRuntime::externalCancellationRequested,
            this,
            [this](const QString& taskId) {
        const quint64 operationId = m_operationTasks.key(taskId, 0);
        if (operationId != 0 && m_playbackCoordinator)
        {
            m_operationTasks.remove(operationId);
            m_operationOutputs.remove(operationId);
            m_resolver->cancelBefore(operationId + 1);
            m_playbackCoordinator->cancelMediaExport(operationId);
        }
    });
    connect(m_taskRuntime,
            &UserTaskRuntime::taskChanged,
            this,
            [this](const UserTaskSnapshot& task) {
        if (task.kind != UserTaskKind::CacheExport || !m_page)
        {
            return;
        }
        m_page->updateTaskProgress(task.taskId, task.progressCurrent, task.progressTotal);
    });
    connect(m_taskRuntime,
            &UserTaskRuntime::taskFailed,
            this,
            [this](const QString& taskId, const QString& message) {
        if (m_page)
        {
            m_page->updateTaskStatus(taskId, tr("下载失败：%1").arg(message));
        }
    });
}

void DownloadRuntime::setDownloadDirectory(
    const QString& directory)
{
    const QString trimmed = directory.trimmed();
    m_downloadDirectory = trimmed.isEmpty()
        ? QString()
        : QDir::cleanPath(trimmed);
}

bool DownloadRuntime::enqueue(const HostMediaTrack& track,
                              QString* errorString)
{
    const QUrl downloadUrl = normalizedDownloadUrl(track);
    if (!downloadUrl.isValid() || downloadUrl.isEmpty())
    {
        if (errorString)
        {
            *errorString = tr("下载地址无效");
        }
        return false;
    }

    const QString outputPath =
        uniqueOutputPath(track, downloadUrl);
    if (outputPath.isEmpty())
    {
        if (errorString)
        {
            *errorString = tr("无法确定下载目录");
        }
        return false;
    }

    if (!m_taskRuntime || !m_playbackCoordinator)
    {
        if (errorString)
        {
            *errorString = tr("持久化下载任务或媒体缓存不可用");
        }
        return false;
    }

    const QString title = track.title.trimmed().isEmpty()
        ? track.mediaId
        : track.title.trimmed();
    if (m_page)
    {
        m_page->setDownloadDirectory(
            QFileInfo(outputPath).absolutePath());
    }
    emit presentationRequested();
    QJsonObject payload{
        {QStringLiteral("mediaId"), track.mediaId},
        {QStringLiteral("title"), title},
        {QStringLiteral("artist"), track.artist},
        {QStringLiteral("album"), track.album},
        {QStringLiteral("sourceUrl"), downloadUrl.toString(QUrl::FullyEncoded)},
        {QStringLiteral("outputPath"), outputPath},
        {QStringLiteral("fileSize"), track.fileSize},
        {QStringLiteral("contentType"), track.contentType},
        {QStringLiteral("acceptsRanges"), track.acceptsRanges},
        {QStringLiteral("etag"), track.etag},
        {QStringLiteral("lastModified"), track.lastModified},
        {QStringLiteral("quality"), track.quality},
        {QStringLiteral("versionTag"), track.versionTag},
        {QStringLiteral("requestContextId"), track.requestContextId}
    };
    QString taskError;
    const QString taskId = m_taskRuntime->submitCacheExport(payload, &taskError);
    if (taskId.isEmpty())
    {
        if (errorString)
        {
            *errorString = taskError;
        }
        return false;
    }
    if (m_page)
    {
        m_page->addOrUpdateTask(taskId, title, downloadUrl.toString(), outputPath);
        m_page->updateTaskStatus(taskId, tr("已加入持久化下载队列"));
    }
    return true;
}

QUrl DownloadRuntime::normalizedDownloadUrl(
    const HostMediaTrack& track) const
{
    QUrl result = track.downloadUrl;
    if ((!result.isValid()
         || result.isEmpty()
         || result.path().isEmpty())
        && m_mediaBaseUrl.isValid())
    {
        result = m_mediaBaseUrl.resolved(
            QUrl(QStringLiteral("download/%1")
                     .arg(track.mediaId)));
    }
    if (result.isRelative()
        && m_mediaBaseUrl.isValid())
    {
        result = m_mediaBaseUrl.resolved(result);
    }
    return result;
}

QString DownloadRuntime::uniqueOutputPath(
    const HostMediaTrack& track,
    const QUrl& downloadUrl) const
{
    QString directory = m_downloadDirectory;
    if (directory.isEmpty())
    {
        directory =
            QStandardPaths::writableLocation(
                QStandardPaths::DownloadLocation);
    }
    if (!QDir().mkpath(directory))
    {
        return {};
    }

    QString baseName = safeFileName(track.title);
    if (baseName.isEmpty())
    {
        baseName = safeFileName(track.mediaId);
    }
    if (baseName.isEmpty())
    {
        baseName = QStringLiteral("music");
    }

    QString extension =
        QFileInfo(downloadUrl.path())
            .suffix()
            .toLower();
    if (extension.isEmpty()
        || extension.size() > 8)
    {
        extension = QStringLiteral("mp3");
    }

    QDir dir(directory);
    QString path = dir.filePath(
        QStringLiteral("%1.%2")
            .arg(baseName, extension));
    int duplicate = 1;
    while (QFile::exists(path))
    {
        path = dir.filePath(
            QStringLiteral("%1(%2).%3")
                .arg(baseName)
                .arg(duplicate++)
                .arg(extension));
    }
    return path;
}

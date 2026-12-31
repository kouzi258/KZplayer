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
        if (!taskId.isEmpty() && media.fileSize > 0) m_sizes.insert(operationId,media.fileSize);
        if (taskId.isEmpty() || !m_playbackCoordinator
            || !m_playbackCoordinator->requestMediaExport(
                operationId, media, m_operationOutputs.value(operationId)))
        {
            m_operationTasks.remove(operationId);
            m_operationOutputs.remove(operationId);
            m_sizes.remove(operationId);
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
        m_sizes.remove(operationId);
        if (!taskId.isEmpty() && m_taskRuntime)
        {
            m_taskRuntime->completeExternalTask(taskId, false, {}, error.message);
        }
    });
}

void DownloadRuntime::present(const UserTaskSnapshot& task)
{
    const auto p = task.payload;
    const auto id = task.taskId;
    const auto path = p.value("outputPath").toString();
    const auto key = p.value("sourceUrl").toString() + '\n' + p.value("requestContextId").toString()
        + '\n' + p.value("versionTag").toString();
    QString state;
    switch (task.state)
    {
    case UserTaskState::Queued: state = "queued"; break;
    case UserTaskState::Running: state = "running"; break;
    case UserTaskState::Paused: state = "paused"; break;
    case UserTaskState::Failed: state = "failed"; break;
    case UserTaskState::Cancelled: state = "canceled"; break;
    case UserTaskState::Succeeded: state = "succeeded"; break;
    }
    if (state == "succeeded" || state == "canceled")
        m_reserved.remove(path.toCaseFolded());
    else m_reserved.insert(path.toCaseFolded());
    if (state == "queued" || state == "running" || state == "paused")
        m_active.insert(key,id);
    else if (m_active.value(key) == id) m_active.remove(key);
    if (state == "failed") m_failed.insert(key,id);
    else if (m_failed.value(key) == id) m_failed.remove(key);
    if (!m_page) return;
    const auto size = qMax<qint64>(0,task.checkpoint.value("size").toInteger(p.value("fileSize").toInteger()));
    const double proportion = state == "succeeded" ? 1.0 : task.progressTotal > 0
        ? double(task.progressCurrent)/task.progressTotal : 0.0;
    auto title = p.value("title").toString();
    if (!p.value("artist").toString().isEmpty()) title += "  ·  " + p.value("artist").toString();
    m_page->updateRow({id,title,path,state,task.error,false,qRound64(size*proportion),size,proportion});
}

void DownloadRuntime::setPresentation(DownloadPage* page)
{
    m_page = page;
    if (!page) return;
    setDownloadDirectory(m_downloadDirectory);
    if (m_taskRuntime)
        for (const auto& task : m_taskRuntime->exports()) present(task);
    connect(page,&DownloadPage::actionRequested,this,[this](const QString& id,bool upload,const QString& action){
        if (upload || !m_taskRuntime) return;
        if (!m_taskRuntime->controlExport(id,action))
            m_page->showNotice(tr("无法更改下载任务，请检查当前状态"));
        else if (action == "clear") m_page->removeRow(id);
    });
}

int DownloadRuntime::enqueueBatch(const QList<HostMediaTrack>& tracks, QString* error)
{
    int count = 0;
    m_batch = true;
    for (const auto& track : tracks)
    {
        const int before = m_active.size();
        if (enqueue(track,error) && m_active.size() > before) ++count;
    }
    m_batch = false;
    return count;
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
        m_taskRuntime->updateExternalProgress(taskId,current,total,
            m_sizes.contains(operationId) ? QJsonObject{{"size",m_sizes.value(operationId)}} : QJsonObject{});
    });
    connect(m_playbackCoordinator,
            &PlaybackCoordinator::mediaExportReady,
            this,
            [this](quint64 operationId, const QString& outputPath) {
        const QString taskId = m_operationTasks.take(operationId);
        m_operationOutputs.remove(operationId);
        m_sizes.remove(operationId);
        if (taskId.isEmpty() || !m_taskRuntime)
        {
            return;
        }
        m_taskRuntime->completeExternalTask(
            taskId, true, QJsonObject{{QStringLiteral("outputPath"), outputPath}}, {});
        emit downloadFinished(outputPath);
    });
    connect(m_playbackCoordinator,
            &PlaybackCoordinator::mediaExportFailed,
            this,
            [this](quint64 operationId, const MediaCacheError& error) {
        const QString taskId = m_operationTasks.take(operationId);
        m_operationOutputs.remove(operationId);
        m_sizes.remove(operationId);
        if (taskId.isEmpty() || !m_taskRuntime)
        {
            return;
        }
        m_taskRuntime->completeExternalTask(taskId, false, {}, error.message);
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
            m_sizes.remove(operationId);
            // Older operations can still be resolving in parallel.
            if (m_operationTasks.isEmpty()) m_resolver->cancelBefore(m_nextOperationId);
            m_playbackCoordinator->cancelMediaExport(operationId);
        }
    });
    connect(m_taskRuntime,
            &UserTaskRuntime::taskChanged,
            this,
            [this](const UserTaskSnapshot& task) {
        if (task.kind == UserTaskKind::CacheExport) present(task);
    });
    for (const auto& task : m_taskRuntime->exports()) present(task);
}

void DownloadRuntime::setDownloadDirectory(
    const QString& directory)
{
    const QString trimmed = directory.trimmed();
    m_downloadDirectory = trimmed.isEmpty()
        ? QString()
        : QDir::cleanPath(trimmed);
    if (m_page) m_page->setDownloadDirectory(m_downloadDirectory.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : m_downloadDirectory);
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

    const auto key = downloadUrl.toString(QUrl::FullyEncoded) + '\n' + track.requestContextId
        + '\n' + track.versionTag;
    if (m_active.contains(key) || m_failed.contains(key))
    {
        if (!m_batch) emit presentationRequested();
        if (m_active.contains(key)) return true;
        return m_taskRuntime && m_taskRuntime->controlExport(m_failed.value(key),"retry");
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
    if (!m_batch) emit presentationRequested();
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

    const auto artist = safeFileName(track.artist);
    if (!artist.isEmpty()) baseName = artist + " - " + baseName;
    baseName = baseName.left(150);
    static const QHash<QString,QString> formats{
        {"audio/mpeg","mp3"},{"audio/mp3","mp3"},{"audio/flac","flac"},{"audio/x-flac","flac"},
        {"audio/mp4","m4a"},{"audio/x-m4a","m4a"},{"audio/aac","aac"},{"audio/ogg","ogg"},
        {"audio/wav","wav"},{"audio/x-wav","wav"},{"audio/wave","wav"},{"audio/opus","opus"},
        {"audio/x-ms-wma","wma"},{"audio/webm","webm"}};
    QString extension = formats.value(track.contentType.section(';',0,0).trimmed().toLower());
    if (extension.isEmpty()) extension = QFileInfo(downloadUrl.path()).suffix().toLower();
    if (!formats.values().contains(extension)) extension = track.quality.trimmed().toLower();
    if (!formats.values().contains(extension)) extension = QStringLiteral("mp3");

    QDir dir(directory);
    QString path = dir.filePath(
        QStringLiteral("%1.%2")
            .arg(baseName, extension));
    int duplicate = 1;
    while (QFile::exists(path) || m_reserved.contains(path.toCaseFolded()))
    {
        path = dir.filePath(
            QStringLiteral("%1(%2).%3")
                .arg(baseName)
                .arg(duplicate++)
                .arg(extension));
    }
    return path;
}

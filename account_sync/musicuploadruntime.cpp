#include "musicuploadruntime.h"

#include "accountsessionruntime.h"
#include "lan_connection/pinnedrequestpolicy.h"

#include "../task_core/transferlimits.h"
#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUuid>

#include <algorithm>
#include <cstring>
#include <utility>

namespace
{
constexpr qint64 PartBytes = 1024 * 1024;
constexpr qint64 UploadReadChunkBytes = 64 * 1024;

class StreamingMultipartDevice final : public QIODevice
{
public:
    StreamingMultipartDevice(QIODevice* source,
                             qint64 sourceSize,
                             QByteArray header,
                             QByteArray trailer,
                             QObject* parent)
        : QIODevice(parent)
        , m_source(source)
        , m_sourceSize(sourceSize)
        , m_header(std::move(header))
        , m_trailer(std::move(trailer))
    {
        if (m_source) m_source->setParent(this);
    }

    bool atEnd() const override
    {
        return m_trailerOffset == m_trailer.size() && QIODevice::bytesAvailable() == 0;
    }
    bool isSequential() const override { return true; }
    qint64 contentLength() const
    {
        return m_header.size() + m_sourceSize + m_trailer.size();
    }
    qint64 headerSize() const { return m_header.size(); }
    qint64 bytesAvailable() const override
    {
        const qint64 remaining = (m_header.size() - m_headerOffset)
            + (m_sourceSize - m_sourceBytesRead)
            + (m_trailer.size() - m_trailerOffset);
        return (m_waiting ? 0 : remaining) + QIODevice::bytesAvailable();
    }

    void close() override
    {
        if (m_source) m_source->close();
        QIODevice::close();
    }

protected:
    qint64 readData(char* data, qint64 maxSize) override
    {
        if (maxSize <= 0 || m_waiting) return 0;
        const int limit = TransferLimits::uploadKiB.load();
        if (limit > 0) maxSize = qMin(maxSize, limit * 1024LL / 10);
        qint64 written = 0;
        while (written < maxSize)
        {
            if (m_headerOffset < m_header.size())
            {
                const qint64 count = std::min<qint64>(
                    maxSize - written, m_header.size() - m_headerOffset);
                std::memcpy(data + written, m_header.constData() + m_headerOffset,
                            static_cast<size_t>(count));
                m_headerOffset += count;
                written += count;
                continue;
            }
            if (m_sourceBytesRead < m_sourceSize)
            {
                const qint64 count = std::min<qint64>(
                    {maxSize - written, UploadReadChunkBytes,
                     m_sourceSize - m_sourceBytesRead});
                const qint64 read = m_source ? m_source->read(data + written, count) : -1;
                if (read <= 0)
                {
                    m_sourceBytesRead = m_sourceSize;
                    continue;
                }
                m_sourceBytesRead += read;
                written += read;
                continue;
            }
            if (m_trailerOffset < m_trailer.size())
            {
                const qint64 count = std::min<qint64>(
                    maxSize - written, m_trailer.size() - m_trailerOffset);
                std::memcpy(data + written, m_trailer.constData() + m_trailerOffset,
                            static_cast<size_t>(count));
                m_trailerOffset += count;
                written += count;
                continue;
            }
            break;
        }
        if (written > 0 && limit > 0 && m_trailerOffset < m_trailer.size())
        {
            m_waiting = true;
            QTimer::singleShot(int(qMax<qint64>(1, written * 1000 / (limit * 1024LL))), this, [this]() {
                m_waiting = false;
                if (isOpen()) emit readyRead();
            });
        }
        return written > 0 ? written : -1;
    }

    qint64 writeData(const char*, qint64) override { return -1; }

private:
    bool m_waiting = false;
    QIODevice* m_source = nullptr;
    qint64 m_sourceSize = 0;
    QByteArray m_header;
    QByteArray m_trailer;
    qint64 m_headerOffset = 0;
    qint64 m_sourceBytesRead = 0;
    qint64 m_trailerOffset = 0;
};

QByteArray safeFileName(const QString& name)
{
    QString safe = name;
    safe.replace('\r', QLatin1Char('_'));
    safe.replace('\n', QLatin1Char('_'));
    safe.replace('"', QLatin1Char('_'));
    return safe.toUtf8();
}
}

MusicUploadRuntime::MusicUploadRuntime(AccountSessionRuntime* accountSession,
                                       QObject* parent)
    : MusicUploadRuntime(accountSession, nullptr, {}, parent)
{
}

MusicUploadRuntime::MusicUploadRuntime(
    AccountSessionRuntime* accountSession,
    QNetworkAccessManager* network,
    MusicUploadSourceFactory sourceFactory,
    QObject* parent)
    : QObject(parent)
    , m_accountSession(accountSession)
    , m_network(network)
    , m_sourceFactory(std::move(sourceFactory))
{
    if (!m_network)
    {
        m_ownedNetwork = std::make_unique<QNetworkAccessManager>();
        m_network = m_ownedNetwork.get();
    }
    if (!m_sourceFactory)
    {
        m_sourceFactory = [](const QString& path, QObject* owner) -> QIODevice* {
            return new QFile(path, owner);
        };
    }
    if (m_accountSession)
    {
        m_accountSession->observe(this, [this]() {
            if (m_accountSession->snapshot().state == AccountSessionState::Refreshing) return;
            cancelChangedSessions();
            switchHistory();
            pump();
        });
    }
}

MusicUploadRuntime::~MusicUploadRuntime()
{
    if (m_savePending) saveHistory();
    for (auto it = m_tasks.begin(); it != m_tasks.end(); ++it)
    {
        if (it->reply)
        {
            disconnect(it->reply, nullptr, this, nullptr);
            if (!it->reply->isFinished()) it->reply->abort();
        }
        releaseTransport(it.value());
    }
}

MusicUploadPolicy MusicUploadRuntime::policy() const
{
    return m_policy;
}

void MusicUploadRuntime::setStorageDirectory(const QString& path)
{
    m_storageDirectory = path;
    switchHistory();
}

void MusicUploadRuntime::switchHistory()
{
    if (m_storageDirectory.isEmpty() || !m_accountSession) return;
    const auto account = m_accountSession->snapshot();
    QString path;
    if (account.state == AccountSessionState::SignedIn || account.state == AccountSessionState::Refreshing)
    {
        const QByteArray owner = QJsonDocument(QJsonArray{account.serverId, account.userId}).toJson();
        const auto key = QCryptographicHash::hash(owner, QCryptographicHash::Sha256).toHex();
        path = QDir(m_storageDirectory).filePath(QStringLiteral("uploads-%1.json").arg(QString::fromLatin1(key)));
    }
    if (path == m_historyPath) return;
    if (m_savePending) saveHistory();
    m_historyPath = path;
    m_activePaths.clear();
    m_tasks.clear();
    m_taskOrder.clear();
    QFile file(path);
    if (!path.isEmpty() && file.open(QIODevice::ReadOnly))
    {
        const auto rows = QJsonDocument::fromJson(file.readAll()).array();
        for (const auto& row : rows)
        {
            const auto object = row.toObject();
            Task task;
            auto& item = task.snapshot;
            item.taskId = object["id"].toString();
            if (item.taskId.isEmpty() || m_tasks.contains(item.taskId)) continue;
            item.localPath = object["file"].toString();
            item.totalBytes = object["size"].toInteger();
            item.sentBytes = object["sent"].toInteger();
            item.state = object["state"].toString();
            item.errorMessage = object["error"].toString();
            item.errorCode = object["code"].toString();
            item.uploadId = object["receipt"].toString();
            task.modified = object["modified"].toInteger();
            task.transferId = object["transfer"].toString(item.taskId);
            task.confirmed = object["offset"].toInteger();
            task.legacy = object["legacy"].toBool();
            if (task.confirmed < 0 || task.confirmed >= item.totalBytes || task.confirmed % PartBytes)
                task.confirmed = 0;
            task.serverId = account.serverId;
            task.userId = account.userId;
            // An interrupted multipart POST may already have been accepted.
            // Never submit it again without an explicit user action.
            if (item.state == "queued" || item.state == "uploading") item.state = "paused";
            if (item.state == "paused") item.sentBytes = task.confirmed;
            if (item.state == "paused") m_activePaths.insert(item.localPath.toCaseFolded(),item.taskId);
            m_taskOrder.append(item.taskId);
            m_tasks.insert(item.taskId, task);
        }
    }
    emit historyReset();
    emit snapshotChanged();
}

void MusicUploadRuntime::saveHistory()
{
    m_savePending = false;
    if (m_historyPath.isEmpty()) return;
    QJsonArray rows;
    for (const auto& id : std::as_const(m_taskOrder))
    {
        const auto& task = m_tasks.constFind(id).value();
        const auto& item = task.snapshot;
        rows.append(QJsonObject{{"id", id}, {"file", item.localPath}, {"size", item.totalBytes},
            {"sent", item.sentBytes}, {"modified", task.modified}, {"transfer", task.transferId},
            {"offset", task.confirmed}, {"legacy", task.legacy}, {"receipt", item.uploadId},
            {"state", item.state}, {"error", item.errorMessage}, {"code", item.errorCode}});
    }
    const auto bytes = QJsonDocument(rows).toJson(QJsonDocument::Compact);
    QSaveFile file(m_historyPath);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        emit storageError(tr("无法保存上传队列，重启后可能丢失任务。"));
}

void MusicUploadRuntime::publish(const QString& id, bool persist)
{
    if (persist && !m_historyPath.isEmpty() && !m_savePending)
    {
        m_savePending = true;
        QTimer::singleShot(0, this, [this]() { if (m_savePending) saveHistory(); });
    }
    if (m_tasks.contains(id))
    {
        const auto item = m_tasks.value(id).snapshot;
        const auto key = item.localPath.toCaseFolded();
        if (item.state == "queued" || item.state == "uploading" || item.state == "paused")
            m_activePaths.insert(key,id);
        else if (m_activePaths.value(key) == id) m_activePaths.remove(key);
        emit taskUpdated(item);
    }
    if (m_batch) return;
    if (persist) emit snapshotChanged();
    else if (!m_progressPending)
    {
        // Legacy upload plugins rebuild their full task view on notification.
        m_progressPending = true;
        QTimer::singleShot(250,this,[this]() {
            m_progressPending = false;
            emit snapshotChanged();
        });
    }
}

void MusicUploadRuntime::setConcurrency(int limit)
{
    m_limit = qBound(1, limit, 6);
    pump();
}

void MusicUploadRuntime::enqueueFiles(const QStringList& files)
{
    m_batch = true;
    for (const auto& path : files) enqueue(path);
    m_batch = false;
    emit snapshotChanged();
    pump();
}

void MusicUploadRuntime::pump()
{
    if (m_pumping || m_batch || (m_accountSession
        && m_accountSession->snapshot().state == AccountSessionState::Refreshing)) return;
    QScopedValueRollback<bool> guard(m_pumping, true);
    int running = 0;
    for (const auto& task : std::as_const(m_tasks))
        if (task.snapshot.state == "uploading") ++running;
    const auto ids = m_taskOrder;
    for (const auto& id : ids)
    {
        if (running >= m_limit) break;
        if (m_tasks.value(id).snapshot.state != "queued") continue;
        startTask(id);
        if (m_tasks.value(id).snapshot.state == "uploading") ++running;
    }
}

bool MusicUploadRuntime::control(const QString& id, const QString& action)
{
    auto it = m_tasks.find(id);
    if (it == m_tasks.end()) return false;
    auto& item = it->snapshot;
    if (action == "clear" && (item.state == "canceled" || item.state == "pending_review"))
    {
        m_tasks.erase(it);
        m_taskOrder.removeOne(id);
    }
    else if (action == "cancel" && (item.state == "failed" || item.state == "paused" || item.state == "uploading" || item.state == "queued"))
    {
        cancel(id);
        return true;
    }
    else if (action == "pause" && (item.state == "uploading" || item.state == "queued"))
    {
        item.state = QStringLiteral("paused");
        item.sentBytes = it->confirmed;
        releaseTransport(*it);
    }
    else if ((action == "resume" && item.state == "paused") || (action == "retry" && item.state == "failed"))
    {
        const auto existing = m_activePaths.value(item.localPath.toCaseFolded());
        if (!existing.isEmpty() && existing != id) return false;
        item.state = QStringLiteral("queued");
        if (item.errorCode == "transfer_expired")
        {
            it->transferId = QUuid::createUuid().toString(QUuid::WithoutBraces);
            it->confirmed = 0;
        }
        item.sentBytes = it->confirmed;
        item.errorCode.clear();
        item.errorMessage.clear();
    }
    else return false;
    publish(id);
    QTimer::singleShot(0, this, &MusicUploadRuntime::pump);
    return true;
}

QString MusicUploadRuntime::enqueue(const QString& localPath)
{
    const QFileInfo file(localPath);
    QString path = file.canonicalFilePath();
    if (path.isEmpty()) path = file.absoluteFilePath();
    const auto previous = m_activePaths.value(path.toCaseFolded());
    if (!previous.isEmpty()) return previous;
    const auto account = m_accountSession ? m_accountSession->snapshot() : AccountSessionSnapshot{};
    const auto id = createTask(path, file.isFile() ? file.size() : 0);
    auto& task = m_tasks[id];
    task.modified = file.lastModified().toMSecsSinceEpoch();
    task.serverId = account.serverId;
    task.userId = account.userId;
    publish(id);
    pump();
    return id;
}

void MusicUploadRuntime::startTask(const QString& taskId)
{
    const auto queued = m_tasks.value(taskId);
    const auto normalizedPath = queued.snapshot.localPath;
    const QFileInfo info(normalizedPath);
    const auto fileSize = info.size();
    if (info.isFile() && (info.lastModified().toMSecsSinceEpoch() != queued.modified
                          || fileSize != queued.snapshot.totalBytes))
    {
        failTask(taskId, "source_changed", tr("文件已变动，请重新添加"));
        return;
    }
    if (!info.exists() || !info.isFile())
    {
        failTask(taskId, QStringLiteral("invalid_file"),
                 QStringLiteral("上传文件不存在或不是普通文件"));
        return;
    }
    const QString extension = QStringLiteral(".") + info.suffix().toLower();
    if (!m_policy.normalizedExtensions().contains(extension))
    {
        failTask(taskId, QStringLiteral("unsupported_extension"),
                 QStringLiteral("服务器不接受该音频格式"));
        return;
    }
    if (fileSize <= 0 || fileSize > m_policy.maxFileBytes)
    {
        failTask(taskId, QStringLiteral("file_too_large"),
                 QStringLiteral("文件为空或超过上传大小限制"));
        return;
    }
    const AccountSessionSnapshot account = m_accountSession
        ? m_accountSession->snapshot() : AccountSessionSnapshot{};
    const LanRequestContext context = m_accountSession
        ? m_accountSession->accountRequestContext() : LanRequestContext{};
    const QUrl baseUrl = m_accountSession ? m_accountSession->serverBaseUrl() : QUrl{};
    if (account.state != AccountSessionState::SignedIn
        || (!queued.userId.isEmpty() && (account.serverId != queued.serverId || account.userId != queued.userId))
        || !context.isValid() || !baseUrl.isValid())
    {
        failTask(taskId, QStringLiteral("account_required"),
                 QStringLiteral("请先登录已配对服务器账户"));
        return;
    }

    QIODevice* source = m_sourceFactory(normalizedPath, this);
    if (!source || (!source->isOpen() && !source->open(QIODevice::ReadOnly)))
    {
        if (source) source->deleteLater();
        failTask(taskId, QStringLiteral("source_open_failed"),
                 QStringLiteral("无法读取上传文件"));
        return;
    }

    const bool parts = !queued.legacy && fileSize > PartBytes;
    const qint64 offset = parts ? queued.confirmed : 0;
    if (offset && !source->seek(offset))
    {
        source->deleteLater();
        failTask(taskId, "seek_failed", tr("无法定位上传断点"));
        return;
    }

    const QByteArray boundary = QByteArrayLiteral("----QtMusicBoundary")
        + QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    const QString mimeType = QMimeDatabase().mimeTypeForFile(info).name();
    QByteArray header = QByteArrayLiteral("--") + boundary
        + QByteArrayLiteral("\r\nContent-Disposition: form-data; name=\"file\"; filename=\"")
        + safeFileName(info.fileName())
        + QByteArrayLiteral("\"\r\nContent-Type: ")
        + mimeType.toUtf8()
        + QByteArrayLiteral("\r\n\r\n");
    QByteArray trailer = QByteArrayLiteral("\r\n--") + boundary
        + QByteArrayLiteral("--\r\n");
    auto* body = new StreamingMultipartDevice(
        source, parts ? qMin(PartBytes,fileSize-offset) : fileSize, std::move(header), std::move(trailer), this);
    if (!body->open(QIODevice::ReadOnly))
    {
        body->deleteLater();
        failTask(taskId, QStringLiteral("source_open_failed"),
                 QStringLiteral("无法准备上传数据"));
        return;
    }

    QNetworkRequest request(baseUrl.resolved(QUrl(parts ? QStringLiteral("/v1/uploads/parts")
                                                        : QStringLiteral("/upload"))));
    if (!queued.legacy)
    {
        request.setRawHeader("X-QtMusic-Transfer",queued.transferId.toLatin1());
        request.setRawHeader("X-QtMusic-Offset",QByteArray::number(offset));
        request.setRawHeader("X-QtMusic-Total",QByteArray::number(fileSize));
    }
    PinnedRequestPolicy::applyHeaders(request, context);
    request.setAttribute(QNetworkRequest::DoNotBufferUploadDataAttribute, true);
    request.setHeader(QNetworkRequest::ContentTypeHeader,
        QStringLiteral("multipart/form-data; boundary=%1")
            .arg(QString::fromLatin1(boundary)));
    request.setHeader(QNetworkRequest::ContentLengthHeader, body->contentLength());

    Task& task = m_tasks[taskId];
    task.serverId = account.serverId;
    task.userId = account.userId;
    task.source = source;
    task.body = body;
    task.multipartHeaderBytes = body->headerSize();
    task.snapshot.state = QStringLiteral("uploading");

    QNetworkReply* reply = m_network->post(request, body);
    task.reply = reply;
    auto rejection = std::make_shared<QString>();
    PinnedRequestPolicy::attachTlsGuard(
        reply, context, this,
        [rejection](const QString& message) { *rejection = message; });
    connect(reply, &QNetworkReply::uploadProgress, this,
            [this, taskId, reply](qint64 bytesSent, qint64) {
        auto it = m_tasks.find(taskId);
        if (it == m_tasks.end() || it->reply != reply || it->snapshot.state != QStringLiteral("uploading"))
            return;
        const qint64 payloadBytes = std::clamp<qint64>(
            it->confirmed + bytesSent - it->multipartHeaderBytes, it->confirmed,
            it->legacy ? it->snapshot.totalBytes : qMin(it->snapshot.totalBytes,it->confirmed + PartBytes));
        if (payloadBytes > it->snapshot.sentBytes)
        {
            it->snapshot.sentBytes = payloadBytes;
            publish(taskId, false);
        }
    });
    connect(reply, &QNetworkReply::finished, this,
            [this, taskId, reply, rejection]() {
        if (m_tasks.value(taskId).reply == reply) finishTask(taskId, *rejection);
    });
    publish(taskId);
}

void MusicUploadRuntime::cancel(const QString& taskId)
{
    cancelTask(taskId.trimmed(), QStringLiteral("canceled"),
               QStringLiteral("上传已取消"));
}

QList<MusicUploadSnapshot> MusicUploadRuntime::tasks() const
{
    QList<MusicUploadSnapshot> result;
    result.reserve(m_taskOrder.size());
    for (const QString& taskId : m_taskOrder)
    {
        const auto it = m_tasks.constFind(taskId);
        if (it != m_tasks.cend()) result.append(it->snapshot);
    }
    return result;
}

void MusicUploadRuntime::observe(QObject* context,
                                 std::function<void()> observer)
{
    // The context owns the connection. Release plugin callbacks before DLL unload.
    if (context && observer)
        connect(this, &MusicUploadRuntime::snapshotChanged, context, std::move(observer));
}

QString MusicUploadRuntime::createTask(const QString& localPath, qint64 totalBytes)
{
    const QString taskId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    Task task;
    task.snapshot.taskId = taskId;
    task.transferId = taskId;
    task.snapshot.localPath = localPath;
    task.snapshot.totalBytes = totalBytes;
    task.snapshot.state = QStringLiteral("queued");
    m_tasks.insert(taskId, task);
    m_taskOrder.append(taskId);
    return taskId;
}

void MusicUploadRuntime::failTask(const QString& taskId,
                                  const QString& code,
                                  const QString& message)
{
    auto it = m_tasks.find(taskId);
    if (it == m_tasks.end()) return;
    it->snapshot.state = QStringLiteral("failed");
    it->snapshot.errorCode = code;
    it->snapshot.errorMessage = message;
    releaseTransport(it.value());
    publish(taskId);
}

void MusicUploadRuntime::finishTask(const QString& taskId,
                                    const QString& tlsRejection)
{
    auto it = m_tasks.find(taskId);
    if (it == m_tasks.end()) return;
    Task& task = it.value();
    QNetworkReply* reply = task.reply.data();
    if (!reply) return;
    if (task.snapshot.state == QStringLiteral("canceled"))
    {
        releaseTransport(task);
        return;
    }

    const QByteArray responseBytes = reply->readAll();
    const QJsonObject envelope = QJsonDocument::fromJson(responseBytes).object();
    const QJsonObject payload = envelope.value(QStringLiteral("payload")).toObject();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool parts = !task.legacy && task.snapshot.totalBytes > PartBytes;
    const auto nextPart = [&]() {
        releaseTransport(task);
        task.snapshot.sentBytes = task.confirmed;
        if (m_accountSession && m_accountSession->snapshot().state == AccountSessionState::SignedIn)
            startTask(taskId);
        else
        {
            task.snapshot.state = "queued";
            publish(taskId);
        }
        QTimer::singleShot(0,this,&MusicUploadRuntime::pump);
    };
    if (parts && status == 404 && tlsRejection.isEmpty() && task.confirmed == 0)
    {
        // Older servers only implement a single full-file multipart request.
        task.legacy = true;
        nextPart();
        return;
    }
    if (!tlsRejection.isEmpty() || reply->error() != QNetworkReply::NoError
        || status < 200 || status >= 300)
    {
        task.snapshot.state = QStringLiteral("failed");
        task.snapshot.errorCode = payload.value(QStringLiteral("error_code"))
            .toString(QStringLiteral("upload_failed"));
        // The server rejects the request before the body is drained, so the
        // response is usually unreadable and all that is left is Qt's
        // "Unable to write". Keep the HTTP status visible so a rejection can
        // be told apart from a genuine transport failure.
        const QString serverMessage =
            envelope.value(QStringLiteral("message")).toString();
        if (!tlsRejection.isEmpty())
        {
            task.snapshot.errorMessage = tlsRejection;
        }
        else if (status == 429)
            task.snapshot.errorMessage = tr("已达到今日上传限额，请稍后重试");
        else if (status == 410)
            task.snapshot.errorMessage = tr("上传断点已过期，重试将重新发送此文件");
        else if (!serverMessage.isEmpty())
        {
            task.snapshot.errorMessage = status > 0
                ? QStringLiteral("%1（HTTP %2）").arg(serverMessage).arg(status)
                : serverMessage;
        }
        else if (status > 0)
        {
            task.snapshot.errorMessage = QStringLiteral("HTTP %1：%2")
                .arg(status).arg(reply->errorString());
        }
        else
        {
            task.snapshot.errorMessage = reply->errorString();
        }
    }
    else
    {
        const auto receipt = payload.value("upload_id").toString();
        if (parts && payload.value("status").toString() == "receiving")
        {
            const auto offset = payload.value("received_bytes").toInteger(-1);
            if (!receipt.isEmpty() && offset >= 0 && offset < task.snapshot.totalBytes
                && offset % PartBytes == 0 && offset != task.confirmed)
            {
                task.confirmed = offset;
                nextPart();
                return;
            }
        }
        if (receipt.isEmpty() || payload.value("status").toString() != "pending_review"
            || (parts && payload.value("received_bytes").toInteger() != task.snapshot.totalBytes))
        {
            failTask(taskId, "invalid_receipt", tr("上传回执异常，请重试"));
            pump();
            return;
        }
        task.snapshot.uploadId = receipt;
        task.snapshot.state = payload.value(QStringLiteral("status"))
            .toString(QStringLiteral("pending_review"));
        task.snapshot.sentBytes = task.snapshot.totalBytes;
        task.snapshot.errorCode.clear();
        task.snapshot.errorMessage.clear();
    }
    const bool full = task.snapshot.errorCode == "daily_quota";
    releaseTransport(task);
    if (full)
    {
        // Queued files have not reserved server space yet. Do not send the
        // first megabyte of every remaining file just to receive another 429.
        QScopedValueRollback<bool> guard(m_batch,true);
        const auto ids = m_taskOrder;
        for (const auto& id : ids)
        {
            const auto& pending = m_tasks.constFind(id).value();
            if (pending.snapshot.state == "queued" && !pending.confirmed)
                failTask(id,"daily_quota",tr("今日上传名额已用完，文件尚未发送"));
        }
    }
    publish(taskId);
    pump();
}

void MusicUploadRuntime::cancelTask(const QString& taskId,
                                    const QString& code,
                                    const QString& message)
{
    auto it = m_tasks.find(taskId);
    if (it == m_tasks.end() || (it->snapshot.state != "uploading" && it->snapshot.state != "queued"
        && it->snapshot.state != "paused" && it->snapshot.state != "failed")) return;
    Task& task = it.value();
    if (code == "canceled" && (task.confirmed > 0 || task.reply) && !task.legacy && task.snapshot.totalBytes > PartBytes
        && m_accountSession && m_accountSession->snapshot().userId == task.userId
        && m_accountSession->snapshot().serverId == task.serverId)
    {
        const auto context = m_accountSession->accountRequestContext();
        if (context.isValid())
        {
            QNetworkRequest request(m_accountSession->serverBaseUrl().resolved(
                QUrl(QStringLiteral("/v1/uploads/parts/") + task.transferId)));
            PinnedRequestPolicy::applyHeaders(request,context);
            auto* discard = m_network->deleteResource(request);
            PinnedRequestPolicy::attachTlsGuard(discard,context,this,[](const QString&){});
            connect(discard,&QNetworkReply::finished,discard,&QObject::deleteLater);
        }
    }
    task.snapshot.state = QStringLiteral("canceled");
    task.snapshot.errorCode = code;
    task.snapshot.errorMessage = message;
    releaseTransport(task);
    publish(taskId);
    QTimer::singleShot(0, this, &MusicUploadRuntime::pump);
}

void MusicUploadRuntime::cancelChangedSessions()
{
    const AccountSessionSnapshot account = m_accountSession
        ? m_accountSession->snapshot() : AccountSessionSnapshot{};
    const QStringList ids = m_taskOrder;
    for (const QString& taskId : ids)
    {
        const auto it = m_tasks.constFind(taskId);
        if (it == m_tasks.cend() || (it->snapshot.state != "uploading" && it->snapshot.state != "queued"))
            continue;
        if (account.state != AccountSessionState::SignedIn
            || account.serverId != it->serverId || account.userId != it->userId)
        {
            cancelTask(taskId, QStringLiteral("session_changed"),
                       QStringLiteral("登录状态已变化，上传已取消"));
        }
    }
}

void MusicUploadRuntime::releaseTransport(Task& task)
{
    if (task.reply)
    {
        disconnect(task.reply, nullptr, this, nullptr);
        if (!task.reply->isFinished()) task.reply->abort();
    }
    if (task.source) task.source->close();
    if (task.body)
    {
        task.body->close();
        task.body->deleteLater();
    }
    if (task.reply) task.reply->deleteLater();
    task.source = nullptr;
    task.body = nullptr;
    task.reply = nullptr;
}

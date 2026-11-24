#include "musicuploadruntime.h"

#include "accountsessionruntime.h"
#include "lan_connection/pinnedrequestpolicy.h"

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
        return remaining + QIODevice::bytesAvailable();
    }

    void close() override
    {
        if (m_source) m_source->close();
        QIODevice::close();
    }

protected:
    qint64 readData(char* data, qint64 maxSize) override
    {
        if (maxSize <= 0) return 0;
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
        return written > 0 ? written : -1;
    }

    qint64 writeData(const char*, qint64) override { return -1; }

private:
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
        m_accountSession->observe(this, [this]() { cancelChangedSessions(); });
    }
}

MusicUploadRuntime::~MusicUploadRuntime()
{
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

QString MusicUploadRuntime::enqueue(const QString& localPath)
{
    const QString normalizedPath = QFileInfo(localPath).absoluteFilePath();
    const QFileInfo info(normalizedPath);
    const qint64 fileSize = info.exists() && info.isFile() ? info.size() : 0;
    const QString taskId = createTask(normalizedPath, fileSize);

    if (!info.exists() || !info.isFile())
    {
        failTask(taskId, QStringLiteral("invalid_file"),
                 QStringLiteral("上传文件不存在或不是普通文件"));
        return taskId;
    }
    const QString extension = QStringLiteral(".") + info.suffix().toLower();
    if (!m_policy.acceptedExtensions.contains(extension))
    {
        failTask(taskId, QStringLiteral("unsupported_extension"),
                 QStringLiteral("服务器不接受该音频格式"));
        return taskId;
    }
    if (fileSize > m_policy.maxFileBytes)
    {
        failTask(taskId, QStringLiteral("file_too_large"),
                 QStringLiteral("文件超过上传大小限制"));
        return taskId;
    }
    const AccountSessionSnapshot account = m_accountSession
        ? m_accountSession->snapshot() : AccountSessionSnapshot{};
    const LanRequestContext context = m_accountSession
        ? m_accountSession->accountRequestContext() : LanRequestContext{};
    const QUrl baseUrl = m_accountSession ? m_accountSession->serverBaseUrl() : QUrl{};
    if (account.state != AccountSessionState::SignedIn
        || !context.isValid() || !baseUrl.isValid())
    {
        failTask(taskId, QStringLiteral("account_required"),
                 QStringLiteral("请先登录已配对服务器账户"));
        return taskId;
    }

    QIODevice* source = m_sourceFactory(normalizedPath, this);
    if (!source || (!source->isOpen() && !source->open(QIODevice::ReadOnly)))
    {
        if (source) source->deleteLater();
        failTask(taskId, QStringLiteral("source_open_failed"),
                 QStringLiteral("无法读取上传文件"));
        return taskId;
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
        source, fileSize, std::move(header), std::move(trailer), this);
    if (!body->open(QIODevice::ReadOnly))
    {
        body->deleteLater();
        failTask(taskId, QStringLiteral("source_open_failed"),
                 QStringLiteral("无法准备上传数据"));
        return taskId;
    }

    QNetworkRequest request(baseUrl.resolved(QUrl(QStringLiteral("/upload"))));
    PinnedRequestPolicy::applyHeaders(request, context);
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
            [this, taskId](qint64 bytesSent, qint64) {
        auto it = m_tasks.find(taskId);
        if (it == m_tasks.end() || it->snapshot.state != QStringLiteral("uploading"))
            return;
        const qint64 payloadBytes = std::clamp<qint64>(
            bytesSent - it->multipartHeaderBytes, 0, it->snapshot.totalBytes);
        if (payloadBytes > it->snapshot.sentBytes)
        {
            it->snapshot.sentBytes = payloadBytes;
            notifyObservers();
        }
    });
    connect(reply, &QNetworkReply::finished, this,
            [this, taskId, rejection]() { finishTask(taskId, *rejection); });
    notifyObservers();
    return taskId;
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
    if (context && observer) m_observers.append({context, std::move(observer)});
}

QString MusicUploadRuntime::createTask(const QString& localPath, qint64 totalBytes)
{
    const QString taskId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    Task task;
    task.snapshot.taskId = taskId;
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
    notifyObservers();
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
        task.snapshot.uploadId = payload.value(QStringLiteral("upload_id")).toString();
        task.snapshot.state = payload.value(QStringLiteral("status"))
            .toString(QStringLiteral("pending_review"));
        task.snapshot.sentBytes = task.snapshot.totalBytes;
        task.snapshot.errorCode.clear();
        task.snapshot.errorMessage.clear();
    }
    releaseTransport(task);
    notifyObservers();
}

void MusicUploadRuntime::cancelTask(const QString& taskId,
                                    const QString& code,
                                    const QString& message)
{
    auto it = m_tasks.find(taskId);
    if (it == m_tasks.end() || it->snapshot.state != QStringLiteral("uploading")) return;
    Task& task = it.value();
    task.snapshot.state = QStringLiteral("canceled");
    task.snapshot.errorCode = code;
    task.snapshot.errorMessage = message;
    if (task.source) task.source->close();
    if (task.body) task.body->close();
    QNetworkReply* reply = task.reply.data();
    notifyObservers();
    if (reply && !reply->isFinished()) reply->abort();
    else releaseTransport(task);
}

void MusicUploadRuntime::cancelChangedSessions()
{
    const AccountSessionSnapshot account = m_accountSession
        ? m_accountSession->snapshot() : AccountSessionSnapshot{};
    const QStringList ids = m_taskOrder;
    for (const QString& taskId : ids)
    {
        const auto it = m_tasks.constFind(taskId);
        if (it == m_tasks.cend() || it->snapshot.state != QStringLiteral("uploading"))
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

void MusicUploadRuntime::notifyObservers()
{
    for (auto it = m_observers.begin(); it != m_observers.end();)
    {
        if (!it->context) it = m_observers.erase(it);
        else
        {
            it->callback();
            ++it;
        }
    }
}

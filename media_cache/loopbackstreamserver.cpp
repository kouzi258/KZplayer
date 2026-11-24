#include "media_cache/loopbackstreamserver.h"

#include "media_cache/chunklayout.h"
#include "media_cache/httpbyterange.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QHostAddress>
#include <QList>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <iterator>

namespace
{
constexpr qsizetype kMaximumHeaderBytes = 16 * 1024;
constexpr qsizetype kMaximumRequestLineBytes = 4 * 1024;
constexpr qsizetype kChunkWindowSize = 8;
constexpr qint64 kSocketHighWaterBytes = 2LL * 1024 * 1024;

QByteArray statusLine(int status, const QByteArray& reason)
{
    return QByteArrayLiteral("HTTP/1.1 ")
           + QByteArray::number(status)
           + ' '
           + reason
           + QByteArrayLiteral("\r\n");
}

bool validCacheKey(const QString& cacheKey)
{
    static const QRegularExpression expression(
        QStringLiteral("^[0-9a-f]{64}$"));
    return expression.match(cacheKey).hasMatch();
}

QString safeContentType(const QString& contentType)
{
    static const QRegularExpression expression(
        QStringLiteral(
            "^[A-Za-z0-9!#$&^_.+-]+/"
            "[A-Za-z0-9!#$&^_.+-]+$"));
    const QString candidate = contentType.trimmed();
    return expression.match(candidate).hasMatch()
               ? candidate
               : QStringLiteral("application/octet-stream");
}
}

LoopbackStreamServer::LoopbackStreamServer(QObject* parent)
    : QObject(parent)
    , m_server(new QTcpServer(this))
    , m_expiryTimer(new QTimer(this))
{
    m_expiryTimer->setInterval(60 * 1000);
    connect(m_server,
            &QTcpServer::newConnection,
            this,
            &LoopbackStreamServer::acceptConnections);
    connect(m_expiryTimer,
            &QTimer::timeout,
            this,
            &LoopbackStreamServer::removeExpiredLeases);
}

LoopbackStreamServer::~LoopbackStreamServer()
{
    stop();
}

bool LoopbackStreamServer::start(QString* error)
{
    if (m_server->isListening())
    {
        return true;
    }
    if (!m_server->listen(QHostAddress::LocalHost, 0))
    {
        if (error)
        {
            *error = m_server->errorString();
        }
        return false;
    }
    m_expiryTimer->start();
    return true;
}

void LoopbackStreamServer::stop()
{
    m_expiryTimer->stop();
    const QList<QTcpSocket*> sockets =
        m_connections.keys();
    for (QTcpSocket* socket : sockets)
    {
        removeConnection(socket);
        socket->abort();
        socket->deleteLater();
    }
    m_connections.clear();
    m_chunkRequests.clear();
    m_leases.clear();
    m_server->close();
}

bool LoopbackStreamServer::isListening() const
{
    return m_server->isListening();
}

quint16 LoopbackStreamServer::port() const
{
    return m_server->serverPort();
}

QUrl LoopbackStreamServer::createLease(
    quint64 sessionId,
    const QString& cacheKey,
    qint64 fileSize,
    qint64 chunkSize,
    const QString& contentType,
    qint64 expiresUtcMs)
{
    if (!isListening()
        || sessionId == 0
        || !validCacheKey(cacheKey)
        || fileSize <= 0
        || chunkSize <= 0
        || expiresUtcMs
               <= QDateTime::currentMSecsSinceEpoch())
    {
        return {};
    }

    const QByteArray token = createToken();
    const QByteArray tokenHash = hashToken(token);
    m_leases.insert(
        tokenHash,
        Lease{
            sessionId,
            tokenHash,
            cacheKey,
            fileSize,
            chunkSize,
            safeContentType(contentType),
            expiresUtcMs,
            0,
            false});

    QUrl url;
    url.setScheme(QStringLiteral("http"));
    url.setHost(QStringLiteral("127.0.0.1"));
    url.setPort(port());
    url.setPath(
        QStringLiteral("/%1/%2")
            .arg(QString::fromLatin1(token),
                 cacheKey));
    return url;
}

void LoopbackStreamServer::revokeSession(
    quint64 sessionId)
{
    for (auto lease = m_leases.begin();
         lease != m_leases.end();
         ++lease)
    {
        if (lease->sessionId == sessionId)
        {
            lease->revoked = true;
        }
    }

    const QList<QTcpSocket*> sockets =
        m_connections.keys();
    for (QTcpSocket* socket : sockets)
    {
        const auto connection =
            m_connections.constFind(socket);
        const auto lease =
            connection == m_connections.cend()
                ? m_leases.cend()
                : m_leases.constFind(
                      connection->leaseHash);
        if (lease != m_leases.cend()
            && lease->sessionId == sessionId)
        {
            removeConnection(socket);
            socket->disconnectFromHost();
        }
    }
    removeExpiredLeases();
}

void LoopbackStreamServer::acceptChunk(
    quint64 requestId,
    const ChunkKey& key,
    const QByteArray& bytes,
    CacheChunkLevel)
{
    QTcpSocket* socket = socketForRequest(requestId);
    auto connection = m_connections.find(socket);
    if (!socket
        || connection == m_connections.end()
        || connection->cacheKey != key.cacheKey)
    {
        return;
    }
    connection->chunks.insert(key.chunkIndex, bytes);
    flushConnection(socket);
}

void LoopbackStreamServer::completeChunkRequest(
    quint64 requestId)
{
    QTcpSocket* socket = socketForRequest(requestId);
    auto connection = m_connections.find(socket);
    if (!socket || connection == m_connections.end())
    {
        return;
    }
    m_chunkRequests.remove(requestId);
    connection->chunkRequestId = 0;
    connection->requestComplete = true;
    flushConnection(socket);
}

void LoopbackStreamServer::failChunkRequest(
    quint64 requestId,
    const MediaCacheError&)
{
    QTcpSocket* socket = socketForRequest(requestId);
    auto connection = m_connections.find(socket);
    if (!socket || connection == m_connections.end())
    {
        return;
    }
    m_chunkRequests.remove(requestId);
    connection->chunkRequestId = 0;
    if (!connection->headersSent)
    {
        sendError(
            socket,
            503,
            QByteArrayLiteral("Service Unavailable"));
    }
    else
    {
        removeConnection(socket);
        socket->disconnectFromHost();
    }
}

void LoopbackStreamServer::acceptConnections()
{
    while (m_server->hasPendingConnections())
    {
        QTcpSocket* socket =
            m_server->nextPendingConnection();
        if (!socket)
        {
            continue;
        }
        m_connections.insert(socket, Connection{});
        connect(socket,
                &QTcpSocket::readyRead,
                this,
                [this, socket]() {
            readRequest(socket);
        });
        connect(socket,
                &QTcpSocket::bytesWritten,
                this,
                [this, socket](qint64) {
            flushConnection(socket);
        });
        connect(socket,
                &QTcpSocket::disconnected,
                this,
                [this, socket]() {
            removeConnection(socket);
            socket->deleteLater();
        });
    }
}

void LoopbackStreamServer::removeExpiredLeases()
{
    const qint64 now =
        QDateTime::currentMSecsSinceEpoch();
    for (auto lease = m_leases.begin();
         lease != m_leases.end();)
    {
        if (lease->activeConsumers == 0
            && (lease->revoked
                || lease->expiresUtcMs <= now))
        {
            lease = m_leases.erase(lease);
        }
        else
        {
            ++lease;
        }
    }
}

void LoopbackStreamServer::readRequest(
    QTcpSocket* socket)
{
    auto connection = m_connections.find(socket);
    if (connection == m_connections.end()
        || connection->parsed)
    {
        return;
    }

    connection->requestBytes.append(socket->readAll());
    if (connection->requestBytes.size()
        > kMaximumHeaderBytes)
    {
        sendError(
            socket,
            431,
            QByteArrayLiteral(
                "Request Header Fields Too Large"));
        return;
    }
    if (!connection->requestBytes.contains(
            QByteArrayLiteral("\r\n\r\n")))
    {
        return;
    }
    connection->parsed = true;
    handleRequest(socket);
}

void LoopbackStreamServer::handleRequest(
    QTcpSocket* socket)
{
    auto connection = m_connections.find(socket);
    if (connection == m_connections.end())
    {
        return;
    }

    const qsizetype headerEnd =
        connection->requestBytes.indexOf(
            QByteArrayLiteral("\r\n\r\n"));
    const QByteArray header =
        connection->requestBytes.left(headerEnd);
    const QList<QByteArray> lines =
        header.split('\n');
    if (lines.isEmpty())
    {
        sendError(socket, 400, QByteArrayLiteral("Bad Request"));
        return;
    }

    const QByteArray requestLine =
        lines.constFirst().trimmed();
    if (requestLine.size() > kMaximumRequestLineBytes)
    {
        sendError(socket, 414, QByteArrayLiteral("URI Too Long"));
        return;
    }
    const QList<QByteArray> parts =
        requestLine.split(' ');
    if (parts.size() != 3
        || (parts.at(2) != QByteArrayLiteral("HTTP/1.1")
            && parts.at(2)
                   != QByteArrayLiteral("HTTP/1.0")))
    {
        sendError(socket, 400, QByteArrayLiteral("Bad Request"));
        return;
    }

    const QByteArray method = parts.at(0);
    if (method != QByteArrayLiteral("GET")
        && method != QByteArrayLiteral("HEAD"))
    {
        sendError(
            socket,
            405,
            QByteArrayLiteral("Method Not Allowed"),
            QByteArrayLiteral("Allow: GET, HEAD\r\n"));
        return;
    }

    const QByteArray target = parts.at(1);
    if (!target.startsWith('/')
        || target.contains('?')
        || target.contains('#'))
    {
        sendError(socket, 400, QByteArrayLiteral("Bad Request"));
        return;
    }
    const QList<QByteArray> pathParts =
        target.mid(1).split('/');
    if (pathParts.size() != 2
        || pathParts.at(0).isEmpty()
        || pathParts.at(1).isEmpty())
    {
        sendError(socket, 404, QByteArrayLiteral("Not Found"));
        return;
    }

    QHash<QByteArray, QByteArray> headers;
    for (qsizetype index = 1;
         index < lines.size();
         ++index)
    {
        const QByteArray line = lines.at(index).trimmed();
        if (line.isEmpty())
        {
            continue;
        }
        const qsizetype separator = line.indexOf(':');
        if (separator <= 0)
        {
            sendError(
                socket,
                400,
                QByteArrayLiteral("Bad Request"));
            return;
        }
        const QByteArray name =
            line.left(separator).trimmed().toLower();
        if (headers.contains(name))
        {
            sendError(
                socket,
                400,
                QByteArrayLiteral("Bad Request"));
            return;
        }
        headers.insert(
            name,
            line.mid(separator + 1).trimmed());
    }
    bool contentLengthOk = true;
    const qint64 contentLength =
        headers.contains(QByteArrayLiteral("content-length"))
            ? headers.value(
                  QByteArrayLiteral("content-length"))
                  .toLongLong(&contentLengthOk)
            : 0;
    if (headers.contains(
            QByteArrayLiteral("transfer-encoding"))
        || !contentLengthOk
        || contentLength > 0)
    {
        sendError(socket, 400, QByteArrayLiteral("Bad Request"));
        return;
    }

    const QByteArray token = pathParts.at(0);
    const QString cacheKey =
        QString::fromLatin1(pathParts.at(1));
    Lease* lease = findLease(token, cacheKey);
    if (!lease)
    {
        sendError(socket, 404, QByteArrayLiteral("Not Found"));
        return;
    }

    const bool rangePresent =
        headers.contains(QByteArrayLiteral("range"));
    const HttpByteRangeResult parsedRange =
        HttpByteRange::parseRequest(
            headers.value(QByteArrayLiteral("range")),
            lease->fileSize,
            rangePresent);
    if (parsedRange.kind == HttpByteRangeKind::Invalid)
    {
        sendError(socket, 400, QByteArrayLiteral("Bad Request"));
        return;
    }
    if (parsedRange.kind == HttpByteRangeKind::Multipart
        || parsedRange.kind
               == HttpByteRangeKind::Unsatisfiable)
    {
        sendError(
            socket,
            416,
            QByteArrayLiteral("Range Not Satisfiable"),
            QByteArrayLiteral("Content-Range: bytes */")
                + QByteArray::number(lease->fileSize)
                + QByteArrayLiteral("\r\n"));
        return;
    }

    const bool partial =
        parsedRange.kind == HttpByteRangeKind::Single;
    const ByteSpan selectedRange =
        partial
            ? parsedRange.range
            : ByteSpan{0, lease->fileSize - 1};
    connection->leaseHash = lease->tokenHash;
    connection->cacheKey = lease->cacheKey;
    connection->requestedRange = selectedRange;
    connection->responseHeader =
        responseHeader(*lease, selectedRange, partial);
    connection->priority =
        partial && selectedRange.start > 0
            ? CacheRequestPriority::Seek
            : CacheRequestPriority::Playback;

    ++lease->activeConsumers;
    connection->leaseCounted = true;

    if (method == QByteArrayLiteral("HEAD"))
    {
        socket->write(connection->responseHeader);
        connection->headersSent = true;
        connection->slices.clear();
        finishConnection(socket);
        return;
    }

    const ChunkLayout layout(
        lease->fileSize,
        lease->chunkSize);
    connection->slices =
        layout.slicesFor(selectedRange);
    if (connection->slices.isEmpty())
    {
        sendError(
            socket,
            503,
            QByteArrayLiteral("Service Unavailable"));
        return;
    }
    requestNextWindow(socket);
}

void LoopbackStreamServer::flushConnection(
    QTcpSocket* socket)
{
    auto connection = m_connections.find(socket);
    if (connection == m_connections.end()
        || !connection->parsed)
    {
        return;
    }

    if (!connection->headersSent
        && !connection->chunks.isEmpty())
    {
        if (socket->write(connection->responseHeader) < 0)
        {
            removeConnection(socket);
            socket->abort();
            return;
        }
        connection->headersSent = true;
    }

    while (connection->headersSent
           && connection->nextSlice
                  < connection->slices.size()
           && socket->bytesToWrite()
                  < kSocketHighWaterBytes)
    {
        const ChunkSlice slice =
            connection->slices.at(
                connection->nextSlice);
        const auto chunk =
            connection->chunks.constFind(
                slice.chunkIndex);
        if (chunk == connection->chunks.cend())
        {
            break;
        }
        const QByteArray output =
            chunk->mid(
                static_cast<qsizetype>(
                    slice.offsetInChunk),
                static_cast<qsizetype>(slice.length));
        if (output.size() != slice.length
            || socket->write(output) != output.size())
        {
            removeConnection(socket);
            socket->abort();
            return;
        }
        connection->chunks.remove(slice.chunkIndex);
        ++connection->nextSlice;
    }

    if (connection->nextSlice
            >= connection->slices.size())
    {
        finishConnection(socket);
        return;
    }
    if (connection->requestComplete
        && connection->chunkRequestId == 0
        && connection->nextSlice + kChunkWindowSize / 2
               >= connection->windowEndSlice)
    {
        requestNextWindow(socket);
    }
}

void LoopbackStreamServer::requestNextWindow(
    QTcpSocket* socket)
{
    auto connection = m_connections.find(socket);
    if (connection == m_connections.end()
        || connection->chunkRequestId != 0
        || connection->nextSlice
               >= connection->slices.size())
    {
        return;
    }

    const qsizetype firstSlice = qMax(connection->nextSlice, connection->windowEndSlice);
    if (firstSlice >= connection->slices.size()) return;
    connection->windowEndSlice =
        qMin(firstSlice + kChunkWindowSize,
             connection->slices.size());
    QVector<qint64> chunkIndices;
    chunkIndices.reserve(
        connection->windowEndSlice
        - firstSlice);
    for (qsizetype index = firstSlice;
         index < connection->windowEndSlice;
         ++index)
    {
        chunkIndices.append(
            connection->slices.at(index).chunkIndex);
    }

    quint64 requestId = m_nextChunkRequestId++;
    if (requestId == 0)
    {
        requestId = m_nextChunkRequestId++;
    }
    connection->chunkRequestId = requestId;
    connection->requestComplete = false;
    m_chunkRequests.insert(requestId, socket);
    emit chunksRequested(
        requestId,
        connection->cacheKey,
        chunkIndices,
        connection->priority);
}

void LoopbackStreamServer::finishConnection(
    QTcpSocket* socket)
{
    auto connection = m_connections.find(socket);
    if (connection == m_connections.end())
    {
        return;
    }
    if (connection->chunkRequestId != 0)
    {
        m_chunkRequests.remove(
            connection->chunkRequestId);
        if (connection->nextSlice
            < connection->slices.size())
        {
            emit chunkRequestCancelled(
                connection->chunkRequestId);
        }
        connection->chunkRequestId = 0;
    }
    if (socket->bytesToWrite() == 0)
    {
        removeConnection(socket);
        socket->disconnectFromHost();
    }
}

void LoopbackStreamServer::removeConnection(
    QTcpSocket* socket)
{
    auto connection = m_connections.find(socket);
    if (connection == m_connections.end())
    {
        return;
    }
    if (connection->chunkRequestId != 0)
    {
        emit chunkRequestCancelled(
            connection->chunkRequestId);
        m_chunkRequests.remove(
            connection->chunkRequestId);
    }
    if (connection->leaseCounted)
    {
        auto lease =
            m_leases.find(connection->leaseHash);
        if (lease != m_leases.end())
        {
            lease->activeConsumers =
                qMax(0, lease->activeConsumers - 1);
        }
    }
    m_connections.erase(connection);
}

void LoopbackStreamServer::sendError(
    QTcpSocket* socket,
    int status,
    const QByteArray& reason,
    const QByteArray& extraHeader)
{
    if (!m_connections.contains(socket))
    {
        return;
    }
    const QByteArray response =
        statusLine(status, reason)
        + extraHeader
        + QByteArrayLiteral(
            "Content-Length: 0\r\n"
            "Connection: close\r\n"
            "Cache-Control: no-store\r\n\r\n");
    socket->write(response);
    removeConnection(socket);
    socket->disconnectFromHost();
}

QByteArray LoopbackStreamServer::responseHeader(
    const Lease& lease,
    const ByteSpan& range,
    bool partial) const
{
    QByteArray header =
        statusLine(
            partial ? 206 : 200,
            partial
                ? QByteArrayLiteral("Partial Content")
                : QByteArrayLiteral("OK"));
    header += QByteArrayLiteral("Content-Type: ")
              + lease.contentType.toLatin1()
              + QByteArrayLiteral("\r\n");
    header += QByteArrayLiteral("Content-Length: ")
              + QByteArray::number(range.length())
              + QByteArrayLiteral("\r\n");
    header += QByteArrayLiteral(
        "Accept-Ranges: bytes\r\n"
        "Connection: close\r\n"
        "Cache-Control: no-store\r\n");
    if (partial)
    {
        header += QByteArrayLiteral("Content-Range: bytes ")
                  + QByteArray::number(range.start)
                  + '-'
                  + QByteArray::number(range.end)
                  + '/'
                  + QByteArray::number(lease.fileSize)
                  + QByteArrayLiteral("\r\n");
    }
    header += QByteArrayLiteral("\r\n");
    return header;
}

QByteArray LoopbackStreamServer::createToken() const
{
    quint32 words[8];
    QRandomGenerator::system()->generate(
        std::begin(words),
        std::end(words));
    const QByteArray bytes(
        reinterpret_cast<const char*>(words),
        sizeof(words));
    return bytes.toBase64(
        QByteArray::Base64UrlEncoding
        | QByteArray::OmitTrailingEquals);
}

QByteArray LoopbackStreamServer::hashToken(
    const QByteArray& token) const
{
    return QCryptographicHash::hash(
        token,
        QCryptographicHash::Sha256);
}

LoopbackStreamServer::Lease*
LoopbackStreamServer::findLease(
    const QByteArray& token,
    const QString& cacheKey)
{
    auto lease = m_leases.find(hashToken(token));
    if (lease == m_leases.end()
        || lease->revoked
        || lease->expiresUtcMs
               <= QDateTime::currentMSecsSinceEpoch()
        || lease->cacheKey != cacheKey)
    {
        return nullptr;
    }
    return &lease.value();
}

QTcpSocket* LoopbackStreamServer::socketForRequest(
    quint64 requestId) const
{
    return m_chunkRequests.value(requestId, nullptr);
}

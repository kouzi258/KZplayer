#ifndef LOOPBACKSTREAMSERVER_H
#define LOOPBACKSTREAMSERVER_H

#include "media_cache/mediacachetypes.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QVector>
#include <QtGlobal>

class QTcpServer;
class QTcpSocket;
class QTimer;

class LoopbackStreamServer final : public QObject
{
    Q_OBJECT

public:
    explicit LoopbackStreamServer(QObject* parent = nullptr);
    ~LoopbackStreamServer() override;

    bool start(QString* error = nullptr);
    void stop();
    bool isListening() const;
    quint16 port() const;

    QUrl createLease(quint64 sessionId,
                     const QString& cacheKey,
                     qint64 fileSize,
                     qint64 chunkSize,
                     const QString& contentType,
                     qint64 expiresUtcMs);
    void revokeSession(quint64 sessionId);

public slots:
    void acceptChunk(quint64 requestId,
                     const ChunkKey& key,
                     const QByteArray& bytes,
                     CacheChunkLevel level);
    void completeChunkRequest(quint64 requestId);
    void failChunkRequest(quint64 requestId,
                          const MediaCacheError& error);

signals:
    void chunksRequested(
        quint64 requestId,
        const QString& cacheKey,
        const QVector<qint64>& chunkIndices,
        CacheRequestPriority priority);
    void chunkRequestCancelled(quint64 requestId);

private slots:
    void acceptConnections();
    void removeExpiredLeases();

private:
    struct Lease
    {
        quint64 sessionId = 0;
        QByteArray tokenHash;
        QString cacheKey;
        qint64 fileSize = 0;
        qint64 chunkSize = 0;
        QString contentType;
        qint64 expiresUtcMs = 0;
        int activeConsumers = 0;
        bool revoked = false;
    };

    struct Connection
    {
        QByteArray requestBytes;
        QByteArray leaseHash;
        QString cacheKey;
        QByteArray responseHeader;
        ByteSpan requestedRange;
        QVector<ChunkSlice> slices;
        QHash<qint64, QByteArray> chunks;
        qsizetype nextSlice = 0;
        qsizetype windowEndSlice = 0;
        quint64 chunkRequestId = 0;
        CacheRequestPriority priority =
            CacheRequestPriority::Playback;
        bool parsed = false;
        bool headersSent = false;
        bool requestComplete = false;
        bool leaseCounted = false;
    };

    void readRequest(QTcpSocket* socket);
    void handleRequest(QTcpSocket* socket);
    void flushConnection(QTcpSocket* socket);
    void requestNextWindow(QTcpSocket* socket);
    void finishConnection(QTcpSocket* socket);
    void removeConnection(QTcpSocket* socket);
    void sendError(QTcpSocket* socket,
                   int status,
                   const QByteArray& reason,
                   const QByteArray& extraHeader = {});
    QByteArray responseHeader(
        const Lease& lease,
        const ByteSpan& range,
        bool partial) const;
    QByteArray createToken() const;
    QByteArray hashToken(const QByteArray& token) const;
    Lease* findLease(const QByteArray& token,
                     const QString& cacheKey);
    QTcpSocket* socketForRequest(quint64 requestId) const;

    QTcpServer* m_server = nullptr;
    QTimer* m_expiryTimer = nullptr;
    QHash<QByteArray, Lease> m_leases;
    QHash<QTcpSocket*, Connection> m_connections;
    QHash<quint64, QTcpSocket*> m_chunkRequests;
    quint64 m_nextChunkRequestId =
        (quint64(1) << 63);
};

#endif // LOOPBACKSTREAMSERVER_H

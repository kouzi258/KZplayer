#pragma once
#include "lanconnectiontypes.h"
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QSharedPointer>
#include <functional>
class ILanConnectionService;
class QNetworkAccessManager;
class QNetworkReply;
class MediaCacheGateway;
struct ServerMvVideo {
    QString serverId, mvId, musicId, title, etag, lastModified, versionTag, contentType;
    QUrl streamUrl;
    qint64 fileSize = 0;
};
class LanMvClient final : public QObject {
    Q_OBJECT
public:
    using Callback = std::function<void(const QUrl&, const QString&)>;
    explicit LanMvClient(QObject* parent = nullptr);
    ~LanMvClient() override;
    void setConnections(ILanConnectionService* service);
    void refresh();
    QList<ServerMvVideo> videos() const;
    void resolve(const ServerMvVideo& video, QObject* context, Callback callback);
    void cancel(QObject* context = nullptr);
    void cancelPending(QObject* context) { if (m_callback) cancel(context); }
    static bool decodePage(const QByteArray&, const QUrl& base, const QString& serverId,
                           QString* revision, int* total, QList<ServerMvVideo>* videos, QString* error);
signals:
    void changed();
private:
    struct Operation;
    void requestPage(const QSharedPointer<Operation>& operation);
    void finishResolution(quint64 session, const QUrl& source, const QString& error);
    ILanConnectionService* m_connections = nullptr;
    QObject* m_observer = nullptr;
    QNetworkAccessManager* m_network;
    MediaCacheGateway* m_gateway;
    QHash<QString, QList<ServerMvVideo>> m_videos;
    QHash<QString, QNetworkReply*> m_replies;
    QTimer m_refreshTimer;
    QTimer m_resolveTimer;
    quint64 m_session = 0;
    QString m_activeServer;
    QPointer<QObject> m_context;
    QMetaObject::Connection m_destroyed;
    Callback m_callback;
};

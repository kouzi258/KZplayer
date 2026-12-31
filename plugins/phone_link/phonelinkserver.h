#pragma once
#include <QObject>
#include <QHostAddress>
#include <QTimer>
#include <QPointer>
#include <QTemporaryFile>
#include <QHash>
#include <memory>
#include "interface/IPhoneInbox.h"
#include "interface/IPhonePlayback.h"
class QSslServer;
class QSslSocket;

class PhoneLinkServer final : public QObject
{
    Q_OBJECT
public:
    explicit PhoneLinkServer(IPhonePlayback* host, QObject* parent = nullptr);
    ~PhoneLinkServer() override;
    bool start(QHostAddress address, QHostAddress broadcast = {});
    void stop();
    void setAssistantProvider(QObject* provider) { m_assistant = provider; }
    bool assistantAvailable() const;
    bool assistantEnabled() const { return !m_chat.isNull(); }
    void setRateProvider(QObject* provider) { m_rate = provider; }
    bool inboxAvailable() const;
    bool receivingAllowed() const { return m_receive; }
    void approve(bool allowAssistant = false, bool allowReceive = false);
    void revoke();
    bool active() const { return !m_server.isNull(); }
    bool paired() const { return !m_token.isEmpty(); }
    QString code() const { return m_code; }
    QString peer() const { return m_peer.toString(); }
    QString error;
    static constexpr quint16 port = 42965;
signals:
    void changed();
private:
    void read(QSslSocket* socket);
    void receivePart(QSslSocket* socket, const QJsonObject& request);
    struct Incoming {
        QString name;
        qint64 total = 0;
        std::shared_ptr<QTemporaryFile> file;
    };
    bool m_receive = false;
    QPointer<QObject> m_rate;
    QHash<QString,Incoming> m_incoming;
    QHash<QString,QJsonObject> m_receipts;
    QJsonObject assistantRequest(const QJsonObject& request);
    IPhonePlayback* m_host;
    QPointer<QObject> m_assistant, m_chat;
    QPointer<QSslServer> m_server;
    QTimer m_announcements, m_expiry;
    QHostAddress m_peer, m_broadcast;
    QByteArray m_fingerprint;
    QString m_code, m_pending, m_token, m_libraryId;
};

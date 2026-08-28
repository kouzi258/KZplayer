#ifndef WSCLIENT_H
#define WSCLIENT_H

#include <QObject>
#include <QJsonObject>
#include <QTimer>
#include <QUrl>
#include <QWebSocket>

class WebSocketClient : public QObject
{
    Q_OBJECT

public:
    explicit WebSocketClient(QObject* parent = nullptr);

    void start(const QUrl& serverUrl);
    void stop();
    bool isConnected() const;
    bool sendMessage(const QJsonObject& object);

signals:
    void connected();
    void disconnected();
    void healthReady();
    void messageReceived(const QJsonObject& message);
    void errorOccurred(const QString& error);

private slots:
    void onConnected();
    void onDisconnected();
    void onTextMessageReceived(const QString& payload);
    void onReconnectTimeout();
    void onHeartbeatTimeout();
    void onHealthCheckTimeout();

private:
    void sendHello();
    void sendHealth();
    void sendJson(const QJsonObject& object);
    QString nextRequestId();
    void scheduleReconnect();

private:
    QWebSocket _socket;
    QUrl _serverUrl;

    QTimer _reconnectTimer;
    QTimer _heartbeatTimer;
    QTimer _healthCheckTimer;

    bool _manualStop;
    bool _healthAcked;
    int _reconnectAttempts;
    quint64 _requestSeq;
    static constexpr int _maxReconnectAttempts = 5;
};

#endif // WSCLIENT_H

#pragma once
#include <QElapsedTimer>
#include <QJsonObject>
#include <QSerialPort>
#include <QTimer>
#include <functional>

// The page never blocks the GUI thread waiting for an ACK. The synchronous
// plugin tool interface and the page share a single numbered command slot.
class LingxiLink final : public QObject
{
    Q_OBJECT
  public:
    // An already-open stream supplies the same protocol without port discovery.
    explicit LingxiLink(QIODevice* stream = nullptr);
    void start();
    void stop();
    void choosePort(const QString& name);
    QString portName() const { return m_port.portName(); }
    bool online() const { return m_stream.isOpen() && m_identified; }
    bool busy() const { return m_waiting != 0; }
    using Reply = std::function<void(const QJsonObject&)>;
    void requestAsync(const QByteArray& command, Reply done, int timeout = 640);
    void cancelRequest();
    QJsonObject request(const QByteArray& command, int timeout = 640);
    void telemetry(const QByteArray& command);
    void requestItem(int index);
    const QJsonObject& state() const { return m_state; }
    void acceptBytes(const QByteArray& bytes);
    QStringList candidates() const;
  signals:
    void statusChanged();
    void itemReady(const QJsonObject& item, const QString& source);
    void keyPressed(const QString& key, int value);
    void linkChanged();
    void heartbeat();

  private:
    void tick();
    void disconnectBoard();
    void resetBoard();
    void finishAsync(const QJsonObject& result);
    bool sendRequest(const QByteArray& command);
    void parse(const QByteArray& frame);
    bool enqueue(const QByteArray& data);
    int sequence();
    QSerialPort m_port;
    QIODevice& m_stream;
    QTimer m_tick, m_deadline;
    Reply m_reply;
    QElapsedTimer m_contact, m_statusSent, m_syncSent, m_itemSent;
    int m_itemSeq = 0;
    QString m_itemSource;
    QByteArray m_rx;
    QJsonObject m_state, m_answer;
    QString m_portPreference;
    bool m_identified = false, m_started = false, m_drop = false;
    int m_serial = 0, m_waiting = 0, m_poll = 0;
};

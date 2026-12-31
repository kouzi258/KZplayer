#pragma once
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTimer>

struct VoiceMcpConfig {
    QString program;
    QStringList arguments;
    QString outputDirectory;
    int timeoutMs = 180000;
    static VoiceMcpConfig local();
};

class VoiceMcpClient final : public QObject {
    Q_OBJECT
public:
    explicit VoiceMcpClient(VoiceMcpConfig config, QObject* parent = nullptr);
    ~VoiceMcpClient() override;
    void start();
    bool synthesize(const QString& text, const QString& requestId);
    void cancel();
    void shutdown();
    bool ready() const { return m_phase == Idle; }
    bool busy() const { return m_phase == Synthesizing || m_phase == Cancelling; }
    const VoiceMcpConfig& config() const { return m_config; }
signals:
    void initialized();
    void segmentReady(const QString& requestId, const QJsonObject& segment);
    void synthesisFinished(const QString& requestId, const QJsonObject& result);
    void failed(const QString& requestId, const QString& error);
private:
    enum Phase { Stopped, Starting, Initializing, Listing, Checking, Idle, Synthesizing, Cancelling, Stopping };
    void readOutput();
    void processEnded(const QString& error);
    void send(const QString& method, const QJsonObject& params, bool notification = false);
    void fail(const QString& error);
    QProcess m_process;
    QTimer m_deadline;
    VoiceMcpConfig m_config;
    Phase m_phase = Stopped;
    bool m_restart = false;
    qint64 m_counter = 0, m_wireId = 0;
    QByteArray m_buffer;
    QString m_requestId;
};

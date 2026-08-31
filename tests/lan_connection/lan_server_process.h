#ifndef LANSERVERPROCESS_H
#define LANSERVERPROCESS_H

#include <QByteArray>
#include <QJsonArray>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QUrl>

class LanServerProcess final : public QObject
{
public:
    explicit LanServerProcess(
        QString nodeExecutable,
        QString serverRoot,
        QObject* parent = nullptr);
    ~LanServerProcess() override;

    bool start(const QString& dataRoot,
               QString* error = nullptr);
    bool restart(QString* error = nullptr);
    void stop();
    bool replaceCertificate(QString* error = nullptr);

    bool isRunning() const;
    QUrl serverUrl() const;
    QUrl adminUrl() const;
    QString dataRoot() const;
    QString musicDirectory() const;
    QString certificatePath() const;
    QString privateKeyPath() const;
    QString redactedLogs() const;
    bool capturedOutputContains(const QByteArray& value) const;

    bool issuePairingCode(QString* code,
                          QString* error = nullptr);
    bool devices(QJsonArray* values,
                 QString* error = nullptr);

private:
    struct HttpResult
    {
        int status = 0;
        QByteArray body;
        QString error;
    };

    static quint16 freeLoopbackPort();
    static QString redact(QString text);
    bool waitForHealth(QString* error);
    bool adminCsrfToken(QString* token,
                        QString* error);
    HttpResult request(const QByteArray& method,
                       const QUrl& url,
                       const QByteArray& body = {},
                       const QList<QPair<QByteArray, QByteArray>>& headers = {});
    bool writeEnvironmentFile(QString* error) const;
    bool fail(QString* error,
              const QString& message) const;
    void captureOutput();

    QString m_nodeExecutable;
    QString m_serverRoot;
    QString m_dataRoot;
    quint16 m_serverPort = 0;
    quint16 m_adminPort = 0;
    QProcess m_process;
    QString m_logs;
};

#endif // LANSERVERPROCESS_H

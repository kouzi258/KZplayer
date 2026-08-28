#ifndef FAKERANGEORIGINPROCESS_H
#define FAKERANGEORIGINPROCESS_H

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QUrl>
#include <QtGlobal>

class FakeRangeOriginProcess final : public QObject
{
public:
    FakeRangeOriginProcess(
        QString pythonExecutable,
        QString scriptPath,
        QObject* parent = nullptr);
    ~FakeRangeOriginProcess() override;

    bool start(qint64 payloadSize,
               int seed,
               QString* error = nullptr);
    void stop();

    bool isRunning() const;
    QUrl originUrl() const;
    qint64 payloadSize() const;
    int seed() const;
    QByteArray expectedBytes(qint64 start,
                             qint64 length) const;

    bool setProfile(const QJsonObject& profile,
                    QString* error = nullptr);
    bool reset(QString* error = nullptr);
    bool state(QJsonObject* state,
               QString* error = nullptr);
    QString standardError();

private:
    bool requestJson(const QByteArray& method,
                     const QString& path,
                     const QJsonObject& requestBody,
                     QJsonObject* responseBody,
                     QString* error);
    bool fail(QString* error,
              const QString& message) const;

    QString m_pythonExecutable;
    QString m_scriptPath;
    QProcess m_process;
    QUrl m_baseUrl;
    qint64 m_payloadSize = 0;
    int m_seed = 0;
};

#endif // FAKERANGEORIGINPROCESS_H

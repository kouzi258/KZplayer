#include "tests/lan_connection/lan_server_process.h"

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSslConfiguration>
#include <QSslError>
#include <QSslSocket>
#include <QTcpServer>
#include <QThread>
#include <QTimer>

#include <utility>

namespace
{
constexpr int kStartupTimeoutMs = 15000;
constexpr int kRequestTimeoutMs = 5000;
constexpr int kShutdownTimeoutMs = 3000;
}

LanServerProcess::LanServerProcess(
    QString nodeExecutable,
    QString serverRoot,
    QObject* parent)
    : QObject(parent)
    , m_nodeExecutable(std::move(nodeExecutable))
    , m_serverRoot(QDir::cleanPath(std::move(serverRoot)))
{
    m_process.setProcessChannelMode(QProcess::SeparateChannels);
    connect(&m_process, &QProcess::readyReadStandardOutput,
            this, &LanServerProcess::captureOutput);
    connect(&m_process, &QProcess::readyReadStandardError,
            this, &LanServerProcess::captureOutput);
}

LanServerProcess::~LanServerProcess()
{
    stop();
}

bool LanServerProcess::start(
    const QString& dataRoot,
    QString* error)
{
    stop();
    if (!QFileInfo::exists(m_nodeExecutable))
    {
        return fail(error, QStringLiteral("Node executable is unavailable"));
    }
    const QString entryPoint = QDir(m_serverRoot)
        .filePath(QStringLiteral("dist/main.js"));
    if (!QFileInfo::exists(entryPoint))
    {
        return fail(error,
                    QStringLiteral("Built LAN server is unavailable: %1")
                        .arg(entryPoint));
    }

    m_dataRoot = QDir::cleanPath(dataRoot);
    if (m_dataRoot.isEmpty() || !QDir().mkpath(m_dataRoot))
    {
        return fail(error, QStringLiteral("Cannot create LAN test data root"));
    }
    if (m_serverPort == 0)
    {
        m_serverPort = freeLoopbackPort();
    }
    if (m_adminPort == 0)
    {
        m_adminPort = freeLoopbackPort();
    }
    if (m_serverPort == 0 || m_adminPort == 0
        || m_serverPort == m_adminPort)
    {
        return fail(error, QStringLiteral("Cannot reserve LAN test ports"));
    }
    if (!writeEnvironmentFile(error))
    {
        return false;
    }

    QProcessEnvironment environment =
        QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("QTMUSIC_SERVER_HOST"),
                       QStringLiteral("127.0.0.1"));
    environment.insert(QStringLiteral("QTMUSIC_SERVER_PORT"),
                       QString::number(m_serverPort));
    environment.insert(QStringLiteral("QTMUSIC_ADMIN_PORT"),
                       QString::number(m_adminPort));
    QString publicBaseUrl = serverUrl().toString();
    if (publicBaseUrl.endsWith(QLatin1Char('/')))
    {
        publicBaseUrl.chop(1);
    }
    environment.insert(QStringLiteral("QTMUSIC_PUBLIC_BASE_URL"),
                       publicBaseUrl);
    environment.insert(QStringLiteral("QTMUSIC_DATA_DIR"), m_dataRoot);
    environment.insert(QStringLiteral("QTMUSIC_STORAGE_DRIVER"),
                       QStringLiteral("json"));
    environment.insert(QStringLiteral("QTMUSIC_MDNS_ENABLED"),
                       QStringLiteral("false"));
    environment.insert(QStringLiteral("QTMUSIC_CATALOG_RESCAN_SECONDS"),
                       QStringLiteral("1"));
    environment.insert(QStringLiteral("QTMUSIC_PROTOCOL_VERSION"),
                       QStringLiteral("1"));

    m_process.setProcessEnvironment(environment);
    m_process.setWorkingDirectory(m_serverRoot);
    m_process.setProgram(m_nodeExecutable);
    m_process.setArguments({entryPoint});
    m_process.start();
    if (!m_process.waitForStarted(kRequestTimeoutMs))
    {
        return fail(error,
                    QStringLiteral("LAN server did not start: %1")
                        .arg(m_process.errorString()));
    }
    return waitForHealth(error);
}

bool LanServerProcess::restart(QString* error)
{
    if (m_dataRoot.isEmpty())
    {
        return fail(error, QStringLiteral("LAN server has no data root"));
    }
    return start(m_dataRoot, error);
}

void LanServerProcess::stop()
{
    if (m_process.state() == QProcess::NotRunning)
    {
        captureOutput();
        return;
    }
    m_process.terminate();
    if (!m_process.waitForFinished(kShutdownTimeoutMs))
    {
        m_process.kill();
        m_process.waitForFinished(kShutdownTimeoutMs);
    }
    captureOutput();
}

bool LanServerProcess::replaceCertificate(QString* error)
{
    if (isRunning())
    {
        return fail(error,
                    QStringLiteral("Stop the LAN server before replacing TLS identity"));
    }
    const bool certificateRemoved =
        QFile::remove(certificatePath())
        || !QFileInfo::exists(certificatePath());
    const bool keyRemoved =
        QFile::remove(privateKeyPath())
        || !QFileInfo::exists(privateKeyPath());
    if (!certificateRemoved || !keyRemoved)
    {
        return fail(error,
                    QStringLiteral("Cannot remove LAN test TLS identity"));
    }
    return true;
}

bool LanServerProcess::isRunning() const
{
    return m_process.state() != QProcess::NotRunning;
}

QUrl LanServerProcess::serverUrl() const
{
    return QUrl(QStringLiteral("https://127.0.0.1:%1/")
                    .arg(m_serverPort));
}

QUrl LanServerProcess::adminUrl() const
{
    return QUrl(QStringLiteral("http://127.0.0.1:%1/")
                    .arg(m_adminPort));
}

QString LanServerProcess::dataRoot() const
{
    return m_dataRoot;
}

QString LanServerProcess::musicDirectory() const
{
    return QDir(m_dataRoot).filePath(QStringLiteral("music"));
}

QString LanServerProcess::certificatePath() const
{
    return QDir(m_dataRoot)
        .filePath(QStringLiteral("tls/server-cert.pem"));
}

QString LanServerProcess::privateKeyPath() const
{
    return QDir(m_dataRoot)
        .filePath(QStringLiteral("tls/server-key.pem"));
}

QString LanServerProcess::redactedLogs() const
{
    return redact(m_logs);
}

bool LanServerProcess::capturedOutputContains(
    const QByteArray& value) const
{
    return !value.isEmpty()
        && m_logs.toUtf8().contains(value);
}

bool LanServerProcess::issuePairingCode(
    QString* code,
    QString* error)
{
    if (!code)
    {
        return fail(error, QStringLiteral("Pairing-code output is null"));
    }
    QString csrf;
    if (!adminCsrfToken(&csrf, error))
    {
        return false;
    }
    const HttpResult result = request(
        QByteArrayLiteral("POST"),
        adminUrl().resolved(QUrl(QStringLiteral("api/pairing-code"))),
        {},
        {{QByteArrayLiteral("x-qtmusic-csrf"), csrf.toUtf8()}});
    const QJsonObject payload =
        QJsonDocument::fromJson(result.body)
            .object()
            .value(QStringLiteral("payload"))
            .toObject();
    *code = payload.value(QStringLiteral("code")).toString();
    if (result.status != 200
        || !QRegularExpression(QStringLiteral("^[0-9]{6}$"))
                .match(*code)
                .hasMatch())
    {
        return fail(error,
                    QStringLiteral("Cannot issue pairing code (%1): %2")
                        .arg(result.status)
                        .arg(result.error));
    }
    return true;
}

bool LanServerProcess::devices(
    QJsonArray* values,
    QString* error)
{
    if (!values)
    {
        return fail(error, QStringLiteral("Device output is null"));
    }
    const HttpResult result = request(
        QByteArrayLiteral("GET"),
        adminUrl().resolved(QUrl(QStringLiteral("api/devices"))));
    const QJsonObject payload =
        QJsonDocument::fromJson(result.body)
            .object()
            .value(QStringLiteral("payload"))
            .toObject();
    *values = payload.value(QStringLiteral("devices")).toArray();
    if (result.status != 200)
    {
        return fail(error,
                    QStringLiteral("Cannot list paired devices (%1): %2")
                        .arg(result.status)
                        .arg(result.error));
    }
    return true;
}

quint16 LanServerProcess::freeLoopbackPort()
{
    QTcpServer socket;
    if (!socket.listen(QHostAddress::LocalHost, 0))
    {
        return 0;
    }
    return socket.serverPort();
}

QString LanServerProcess::redact(QString text)
{
    text.replace(
        QRegularExpression(
            QStringLiteral("Bearer\\s+[A-Za-z0-9._~+\\/-]+=*"),
            QRegularExpression::CaseInsensitiveOption),
        QStringLiteral("Bearer <redacted>"));
    text.replace(
        QRegularExpression(
            QStringLiteral("(\\\"token\\\"\\s*:\\s*\\\")[^\\\"]+(\\\")"),
            QRegularExpression::CaseInsensitiveOption),
        QStringLiteral("\\1<redacted>\\2"));
    text.replace(
        QRegularExpression(
            QStringLiteral("-----BEGIN [^-]*PRIVATE KEY-----[\\s\\S]*?-----END [^-]*PRIVATE KEY-----")),
        QStringLiteral("<redacted-private-key>"));
    return text;
}

bool LanServerProcess::waitForHealth(QString* error)
{
    QElapsedTimer timer;
    timer.start();
    QString lastError;
    while (timer.elapsed() < kStartupTimeoutMs)
    {
        if (m_process.state() == QProcess::NotRunning)
        {
            captureOutput();
            return fail(error,
                        QStringLiteral("LAN server exited during startup:\n%1")
                            .arg(redactedLogs()));
        }
        const HttpResult result = request(
            QByteArrayLiteral("GET"),
            serverUrl().resolved(QUrl(QStringLiteral("health"))));
        if (result.status == 200)
        {
            return true;
        }
        lastError = result.error;
        QThread::msleep(75);
    }
    stop();
    return fail(error,
                QStringLiteral("LAN server health check timed out: %1\n%2")
                    .arg(lastError, redactedLogs()));
}

bool LanServerProcess::adminCsrfToken(
    QString* token,
    QString* error)
{
    const HttpResult result = request(QByteArrayLiteral("GET"), adminUrl());
    const QRegularExpression matchExpression(
        QStringLiteral("const csrf=(\\\"(?:[^\\\"\\\\]|\\\\.)*\\\");"));
    const QRegularExpressionMatch match =
        matchExpression.match(QString::fromUtf8(result.body));
    if (result.status != 200 || !match.hasMatch())
    {
        return fail(error,
                    QStringLiteral("Cannot read LAN admin CSRF token (%1): %2")
                        .arg(result.status)
                        .arg(result.error));
    }
    const QJsonDocument encoded = QJsonDocument::fromJson(
        QByteArrayLiteral("[") + match.captured(1).toUtf8()
        + QByteArrayLiteral("]"));
    if (!encoded.isArray() || encoded.array().isEmpty())
    {
        return fail(error, QStringLiteral("LAN admin CSRF token is malformed"));
    }
    *token = encoded.array().at(0).toString();
    return !token->isEmpty();
}

LanServerProcess::HttpResult LanServerProcess::request(
    const QByteArray& method,
    const QUrl& url,
    const QByteArray& body,
    const QList<QPair<QByteArray, QByteArray>>& headers)
{
    QNetworkAccessManager manager;
    QNetworkRequest networkRequest(url);
    if (url.scheme() == QStringLiteral("https"))
    {
        QSslConfiguration ssl =
            QSslConfiguration::defaultConfiguration();
        ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
        networkRequest.setSslConfiguration(ssl);
    }
    for (const auto& header : headers)
    {
        networkRequest.setRawHeader(header.first, header.second);
    }
    QNetworkReply* reply = method == QByteArrayLiteral("GET")
        ? manager.get(networkRequest)
        : manager.sendCustomRequest(networkRequest, method, body);
    connect(reply, &QNetworkReply::sslErrors,
            reply, [reply](const QList<QSslError>&) {
        reply->ignoreSslErrors();
    });

    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(reply, &QNetworkReply::finished,
            &loop, &QEventLoop::quit);
    connect(&timeout, &QTimer::timeout,
            &loop, &QEventLoop::quit);
    timeout.start(kRequestTimeoutMs);
    loop.exec();

    HttpResult result;
    if (!reply->isFinished())
    {
        reply->abort();
        result.error = QStringLiteral("request timed out");
    }
    else
    {
        result.status = reply->attribute(
            QNetworkRequest::HttpStatusCodeAttribute).toInt();
        result.body = reply->readAll();
        result.error = reply->errorString();
    }
    reply->deleteLater();
    return result;
}

bool LanServerProcess::writeEnvironmentFile(QString* error) const
{
    QString publicBaseUrl = serverUrl().toString();
    if (publicBaseUrl.endsWith(QLatin1Char('/')))
    {
        publicBaseUrl.chop(1);
    }
    const QString contents = QStringLiteral(
        "QTMUSIC_SERVER_HOST=127.0.0.1\n"
        "QTMUSIC_SERVER_PORT=%1\n"
        "QTMUSIC_ADMIN_PORT=%2\n"
        "QTMUSIC_PUBLIC_BASE_URL=%3\n"
        "QTMUSIC_DATA_DIR=%4\n"
        "QTMUSIC_STORAGE_DRIVER=json\n"
        "QTMUSIC_MDNS_ENABLED=false\n"
        "QTMUSIC_CATALOG_RESCAN_SECONDS=1\n")
        .arg(m_serverPort)
        .arg(m_adminPort)
        .arg(publicBaseUrl, m_dataRoot);
    QSaveFile file(QDir(m_dataRoot).filePath(QStringLiteral("test.env")));
    if (!file.open(QIODevice::WriteOnly)
        || file.write(contents.toUtf8()) < 0
        || !file.commit())
    {
        return fail(error, QStringLiteral("Cannot write LAN test environment"));
    }
    return true;
}

bool LanServerProcess::fail(
    QString* error,
    const QString& message) const
{
    if (error)
    {
        *error = message;
    }
    return false;
}

void LanServerProcess::captureOutput()
{
    if (!m_process.isOpen())
    {
        return;
    }
    m_logs.append(QString::fromUtf8(m_process.readAllStandardOutput()));
    m_logs.append(QString::fromUtf8(m_process.readAllStandardError()));
}

#include "tests/media_cache/fakerangeoriginprocess.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStringList>
#include <QTimer>

#include <utility>

namespace
{
constexpr int kStartupTimeoutMs = 5000;
constexpr int kRequestTimeoutMs = 5000;
constexpr int kShutdownTimeoutMs = 2000;
}

FakeRangeOriginProcess::FakeRangeOriginProcess(
    QString pythonExecutable,
    QString scriptPath,
    QObject* parent)
    : QObject(parent)
    , m_pythonExecutable(std::move(pythonExecutable))
    , m_scriptPath(std::move(scriptPath))
{
    m_process.setProcessChannelMode(
        QProcess::SeparateChannels);
}

FakeRangeOriginProcess::~FakeRangeOriginProcess()
{
    stop();
}

bool FakeRangeOriginProcess::start(
    qint64 payloadSize,
    int seed,
    QString* error)
{
    stop();
    if (!QFileInfo::exists(m_pythonExecutable)
        || !QFileInfo(m_pythonExecutable).isFile())
    {
        return fail(
            error,
            QStringLiteral("Python executable is unavailable"));
    }
    if (!QFileInfo::exists(m_scriptPath)
        || !QFileInfo(m_scriptPath).isFile())
    {
        return fail(
            error,
            QStringLiteral("Fake origin script is unavailable"));
    }
    if (payloadSize <= 0)
    {
        return fail(
            error,
            QStringLiteral("Payload size must be positive"));
    }

    m_process.setProgram(m_pythonExecutable);
    m_process.setArguments(
        QStringList{
            m_scriptPath,
            QStringLiteral("--host"),
            QStringLiteral("127.0.0.1"),
            QStringLiteral("--port"),
            QStringLiteral("0"),
            QStringLiteral("--size"),
            QString::number(payloadSize),
            QStringLiteral("--seed"),
            QString::number(seed)});
    m_process.start();
    if (!m_process.waitForStarted(kStartupTimeoutMs))
    {
        return fail(
            error,
            QStringLiteral("Fake origin did not start: %1")
                .arg(m_process.errorString()));
    }

    QElapsedTimer timer;
    timer.start();
    QByteArray readyLine;
    while (timer.elapsed() < kStartupTimeoutMs)
    {
        if (m_process.canReadLine())
        {
            readyLine = m_process.readLine().trimmed();
            if (!readyLine.isEmpty())
            {
                break;
            }
        }
        const int remaining =
            kStartupTimeoutMs
            - static_cast<int>(timer.elapsed());
        if (remaining <= 0
            || !m_process.waitForReadyRead(remaining))
        {
            break;
        }
    }

    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(
            readyLine,
            &parseError);
    const QJsonObject ready = document.object();
    const int port = ready.value(
        QStringLiteral("port")).toInt();
    if (parseError.error
            != QJsonParseError::NoError
        || !document.isObject()
        || ready.value(QStringLiteral("event")).toString()
               != QStringLiteral("ready")
        || ready.value(QStringLiteral("host")).toString()
               != QStringLiteral("127.0.0.1")
        || port <= 0
        || port > 65535)
    {
        const QString details = standardError();
        stop();
        return fail(
            error,
            QStringLiteral(
                "Fake origin emitted an invalid ready record: %1")
                .arg(details));
    }

    m_payloadSize = payloadSize;
    m_seed = seed;
    m_baseUrl = QUrl(
        QStringLiteral("http://127.0.0.1:%1/")
            .arg(port));
    return true;
}

void FakeRangeOriginProcess::stop()
{
    m_baseUrl.clear();
    m_payloadSize = 0;
    m_seed = 0;
    if (m_process.state() == QProcess::NotRunning)
    {
        return;
    }
    m_process.terminate();
    if (!m_process.waitForFinished(kShutdownTimeoutMs))
    {
        m_process.kill();
        m_process.waitForFinished(kShutdownTimeoutMs);
    }
}

bool FakeRangeOriginProcess::isRunning() const
{
    return m_process.state() != QProcess::NotRunning
           && m_baseUrl.isValid();
}

QUrl FakeRangeOriginProcess::originUrl() const
{
    return m_baseUrl.resolved(
        QUrl(QStringLiteral("media")));
}

qint64 FakeRangeOriginProcess::payloadSize() const
{
    return m_payloadSize;
}

int FakeRangeOriginProcess::seed() const
{
    return m_seed;
}

QByteArray FakeRangeOriginProcess::expectedBytes(
    qint64 start,
    qint64 length) const
{
    if (start < 0
        || length <= 0
        || start >= m_payloadSize)
    {
        return {};
    }
    const qint64 available =
        qMin(length, m_payloadSize - start);
    QByteArray bytes;
    bytes.resize(static_cast<qsizetype>(available));
    for (qint64 offset = 0;
         offset < available;
         ++offset)
    {
        bytes[static_cast<qsizetype>(offset)] =
            static_cast<char>(
                ((start + offset) * 31 + m_seed)
                & 0xFF);
    }
    return bytes;
}

bool FakeRangeOriginProcess::setProfile(
    const QJsonObject& profile,
    QString* error)
{
    return requestJson(
        QByteArrayLiteral("POST"),
        QStringLiteral("__control"),
        profile,
        nullptr,
        error);
}

bool FakeRangeOriginProcess::reset(QString* error)
{
    return requestJson(
        QByteArrayLiteral("POST"),
        QStringLiteral("__reset"),
        {},
        nullptr,
        error);
}

bool FakeRangeOriginProcess::state(
    QJsonObject* state,
    QString* error)
{
    if (!state)
    {
        return fail(
            error,
            QStringLiteral("State output is null"));
    }
    return requestJson(
        QByteArrayLiteral("GET"),
        QStringLiteral("__state"),
        {},
        state,
        error);
}

QString FakeRangeOriginProcess::standardError()
{
    return QString::fromUtf8(
        m_process.readAllStandardError());
}

bool FakeRangeOriginProcess::requestJson(
    const QByteArray& method,
    const QString& path,
    const QJsonObject& requestBody,
    QJsonObject* responseBody,
    QString* error)
{
    if (!isRunning())
    {
        return fail(
            error,
            QStringLiteral("Fake origin is not running"));
    }

    QNetworkAccessManager manager;
    QNetworkRequest request(
        m_baseUrl.resolved(QUrl(path)));
    request.setHeader(
        QNetworkRequest::ContentTypeHeader,
        QStringLiteral("application/json"));

    QNetworkReply* reply = nullptr;
    if (method == QByteArrayLiteral("GET"))
    {
        reply = manager.get(request);
    }
    else
    {
        reply = manager.post(
            request,
            QJsonDocument(requestBody)
                .toJson(QJsonDocument::Compact));
    }

    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(
        reply,
        &QNetworkReply::finished,
        &loop,
        &QEventLoop::quit);
    QObject::connect(
        &timeout,
        &QTimer::timeout,
        &loop,
        &QEventLoop::quit);
    timeout.start(kRequestTimeoutMs);
    loop.exec();

    if (!reply->isFinished())
    {
        reply->abort();
        reply->deleteLater();
        return fail(
            error,
            QStringLiteral("Fake origin request timed out"));
    }
    const int status = reply->attribute(
        QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    const QString networkError = reply->errorString();
    const bool networkSucceeded =
        reply->error() == QNetworkReply::NoError;
    reply->deleteLater();

    if (!networkSucceeded
        || status < 200
        || status >= 300)
    {
        return fail(
            error,
            QStringLiteral(
                "Fake origin request failed (%1): %2")
                .arg(status)
                .arg(networkError));
    }

    if (responseBody)
    {
        QJsonParseError parseError;
        const QJsonDocument document =
            QJsonDocument::fromJson(
                body,
                &parseError);
        if (parseError.error
                != QJsonParseError::NoError
            || !document.isObject())
        {
            return fail(
                error,
                QStringLiteral(
                    "Fake origin returned invalid JSON"));
        }
        *responseBody = document.object();
    }
    return true;
}

bool FakeRangeOriginProcess::fail(
    QString* error,
    const QString& message) const
{
    if (error)
    {
        *error = message;
    }
    return false;
}

#ifndef HTTPMEDIAPROBE_H
#define HTTPMEDIAPROBE_H

#include "lan_connection/lanconnectiontypes.h"

#include <QMetaType>
#include <QObject>
#include <QString>
#include <QUrl>

class QNetworkReply;

struct HttpProbeRequest
{
    QUrl url;
    LanRequestContext requestContext;
};

struct HttpMediaDescription
{
    QUrl finalUrl;
    QString contentType;
    qint64 fileSize = -1;
    bool acceptsRanges = false;
    QString etag;
    QString lastModified;
    bool compatibilityFallback = false;
};

enum class HttpProbeErrorCode
{
    InvalidUrl,
    NetworkFailure,
    TransportUnavailable,
    HttpClientFailure,
    AuthenticationRequired,
    ServerFailure,
    RedirectFailure,
    Cancelled
};

struct HttpProbeError
{
    HttpProbeErrorCode code = HttpProbeErrorCode::NetworkFailure;
    QString message;
    bool recoverable = true;
};

Q_DECLARE_METATYPE(HttpMediaDescription)
Q_DECLARE_METATYPE(HttpProbeError)

class IHttpMediaProbe : public QObject
{
    Q_OBJECT

public:
    explicit IHttpMediaProbe(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    ~IHttpMediaProbe() override = default;

    virtual void probe(
        quint64 sessionId,
        const HttpProbeRequest& request) = 0;
    virtual void cancelBefore(quint64 sessionId) = 0;

signals:
    void probeSucceeded(
        quint64 sessionId,
        const HttpMediaDescription& description);
    void probeFailed(quint64 sessionId,
                     const HttpProbeError& error);
};

class QtHttpMediaProbe final : public IHttpMediaProbe
{
    Q_OBJECT

public:
    explicit QtHttpMediaProbe(QObject* parent = nullptr);
    ~QtHttpMediaProbe() override;

    void probe(
        quint64 sessionId,
        const HttpProbeRequest& request) override;
    void cancelBefore(quint64 sessionId) override;

private:
    void finishReply(QNetworkReply* reply);

    class Impl;
    Impl* d;
};

#endif // HTTPMEDIAPROBE_H

#include "httpmediaprobe.h"

#include "lan_connection/pinnedrequestpolicy.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace
{
HttpProbeError probeError(HttpProbeErrorCode code,
                          const QString& message,
                          bool recoverable = true)
{
    return HttpProbeError{code, message, recoverable};
}

bool transportUnavailable(
    QNetworkReply::NetworkError error)
{
    switch (error)
    {
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::TimeoutError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::ProxyConnectionRefusedError:
    case QNetworkReply::ProxyConnectionClosedError:
    case QNetworkReply::ProxyNotFoundError:
    case QNetworkReply::ProxyTimeoutError:
        return true;
    default:
        return false;
    }
}
}

class QtHttpMediaProbe::Impl
{
public:
    struct RequestContext
    {
        quint64 sessionId = 0;
        QUrl requestedUrl;
        LanRequestContext requestContext;
        QString tlsRejection;
    };

    QNetworkAccessManager* manager = nullptr;
    QHash<QNetworkReply*, RequestContext> requests;
};

QtHttpMediaProbe::QtHttpMediaProbe(QObject* parent)
    : IHttpMediaProbe(parent)
    , d(new Impl)
{
    d->manager = new QNetworkAccessManager(this);
}

QtHttpMediaProbe::~QtHttpMediaProbe()
{
    const QList<QNetworkReply*> replies = d->requests.keys();
    for (QNetworkReply* reply : replies)
    {
        if (reply)
        {
            disconnect(reply, nullptr, this, nullptr);
            reply->abort();
        }
    }
    delete d;
}

void QtHttpMediaProbe::probe(
    quint64 sessionId,
    const HttpProbeRequest& probeRequest)
{
    const QUrl url = probeRequest.url;
    const QString scheme = url.scheme().toLower();
    if (!url.isValid()
        || url.isEmpty()
        || (scheme != QStringLiteral("http")
            && scheme != QStringLiteral("https")))
    {
        emit probeFailed(
            sessionId,
            probeError(HttpProbeErrorCode::InvalidUrl,
                       QStringLiteral("HTTP 媒体地址无效。")));
        return;
    }

    QNetworkRequest request(url);
    request.setAttribute(
        QNetworkRequest::RedirectPolicyAttribute,
        probeRequest.requestContext.isValid()
            ? QNetworkRequest::SameOriginRedirectPolicy
            : QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(
        QNetworkRequest::UserAgentHeader,
        QStringLiteral("QtMusic/1.0"));
    PinnedRequestPolicy::applyHeaders(
        request,
        probeRequest.requestContext);

    QNetworkReply* reply = d->manager->head(request);
    d->requests.insert(
        reply,
        Impl::RequestContext{
            sessionId,
            url,
            probeRequest.requestContext,
            {}});
    PinnedRequestPolicy::attachTlsGuard(
        reply,
        probeRequest.requestContext,
        this,
        [this, reply](const QString& message) {
        const auto found = d->requests.find(reply);
        if (found != d->requests.end())
        {
            found->tlsRejection = message;
        }
    });
    connect(reply,
            &QNetworkReply::finished,
            this,
            [this, reply]() {
        finishReply(reply);
    });
}

void QtHttpMediaProbe::cancelBefore(quint64 sessionId)
{
    const QList<QNetworkReply*> replies = d->requests.keys();
    for (QNetworkReply* reply : replies)
    {
        const auto iterator = d->requests.constFind(reply);
        if (iterator != d->requests.cend()
            && iterator->sessionId < sessionId
            && reply
            && !reply->isFinished())
        {
            reply->abort();
        }
    }
}

void QtHttpMediaProbe::finishReply(QNetworkReply* reply)
{
    const auto iterator = d->requests.find(reply);
    if (iterator == d->requests.end())
    {
        if (reply)
        {
            reply->deleteLater();
        }
        return;
    }

    const Impl::RequestContext context = iterator.value();
    d->requests.erase(iterator);
    const auto finish = [reply]() {
        reply->deleteLater();
    };

    if (!context.tlsRejection.isEmpty())
    {
        emit probeFailed(
            context.sessionId,
            probeError(
                HttpProbeErrorCode::AuthenticationRequired,
                context.tlsRejection,
                false));
        finish();
        return;
    }

    if (reply->error()
        == QNetworkReply::OperationCanceledError)
    {
        finish();
        return;
    }

    const int status = reply->attribute(
        QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status >= 200 && status < 300)
    {
        bool sizeOk = false;
        const qint64 fileSize =
            reply->rawHeader("Content-Length").toLongLong(&sizeOk);
        HttpMediaDescription description;
        description.finalUrl =
            reply->url().isValid()
                ? reply->url()
                : context.requestedUrl;
        description.contentType =
            QString::fromLatin1(
                reply->rawHeader("Content-Type")).trimmed();
        description.fileSize = sizeOk ? fileSize : -1;
        description.acceptsRanges =
            reply->rawHeader("Accept-Ranges")
                .trimmed()
                .toLower() == QByteArrayLiteral("bytes");
        description.etag =
            QString::fromLatin1(
                reply->rawHeader("ETag")).trimmed();
        description.lastModified =
            QString::fromLatin1(
                reply->rawHeader("Last-Modified")).trimmed();
        emit probeSucceeded(context.sessionId, description);
        finish();
        return;
    }

    if (status == 405 || status == 501)
    {
        HttpMediaDescription description;
        description.finalUrl =
            reply->url().isValid()
                ? reply->url()
                : context.requestedUrl;
        description.compatibilityFallback = true;
        emit probeSucceeded(context.sessionId, description);
        finish();
        return;
    }

    HttpProbeError error;
    if (status == 401 || status == 403)
    {
        error = probeError(
            HttpProbeErrorCode::AuthenticationRequired,
            QStringLiteral("服务器拒绝访问该媒体。"),
            false);
    }
    else if (status >= 500)
    {
        error = probeError(
            HttpProbeErrorCode::ServerFailure,
            QStringLiteral("媒体服务器暂时不可用。"));
    }
    else if (status >= 400)
    {
        error = probeError(
            HttpProbeErrorCode::HttpClientFailure,
            QStringLiteral(
                "媒体服务器拒绝了该请求。"),
            status == 408 || status == 429);
    }
    else if (reply->error()
             == QNetworkReply::TooManyRedirectsError
             || reply->error()
                == QNetworkReply::InsecureRedirectError)
    {
        error = probeError(
            HttpProbeErrorCode::RedirectFailure,
            QStringLiteral("媒体地址重定向失败。"));
    }
    else if (status == 0
             && transportUnavailable(reply->error()))
    {
        const QString detail = reply->errorString().trimmed();
        error = probeError(
            HttpProbeErrorCode::TransportUnavailable,
            detail.isEmpty()
                ? QStringLiteral("当前网络不可用。")
                : detail);
    }
    else
    {
        const QString detail = reply->errorString().trimmed();
        error = probeError(
            HttpProbeErrorCode::NetworkFailure,
            detail.isEmpty()
                ? QStringLiteral("无法探测网络媒体。")
                : detail);
    }

    emit probeFailed(context.sessionId, error);
    finish();
}

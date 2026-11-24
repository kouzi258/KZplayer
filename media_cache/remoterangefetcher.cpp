#include "media_cache/remoterangefetcher.h"

#include "media_cache/httpbyterange.h"
#include "lan_connection/pinnedrequestpolicy.h"

#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include <utility>

namespace
{
RemoteRangeError rangeError(
    RemoteRangeErrorCode code,
    const QString& message,
    bool recoverable = true)
{
    return RemoteRangeError{code, message, recoverable};
}

bool isStrongEtag(const QString& value)
{
    const QString etag = value.trimmed();
    return etag.size() >= 2
           && etag.startsWith(QLatin1Char('"'))
           && etag.endsWith(QLatin1Char('"'))
           && !etag.startsWith(
               QStringLiteral("W/"),
               Qt::CaseInsensitive);
}

bool isTransportUnavailable(
    QNetworkReply::NetworkError error)
{
    return error == QNetworkReply::HostNotFoundError
           || error
                  == QNetworkReply::NetworkSessionFailedError
           || error
                  == QNetworkReply::TemporaryNetworkFailureError;
}
}

bool RemoteRangeRequest::isValid() const
{
    const QString scheme = originUrl.scheme().toLower();
    return requestId != 0
           && originUrl.isValid()
           && (scheme == QStringLiteral("http")
               || scheme == QStringLiteral("https"))
           && range.isValid()
           && expectedTotalSize > 0
           && range.end < expectedTotalSize
           && (isStrongEtag(strongEtag)
               || !lastModified.trimmed().isEmpty());
}

RemoteRangeFetcher::RemoteRangeFetcher(
    qint64 maximumRequestBytes,
    QObject* parent)
    : QObject(parent)
    , m_maximumRequestBytes(
          qMax<qint64>(1, maximumRequestBytes))
    , m_manager(new QNetworkAccessManager(this))
{
    qRegisterMetaType<RemoteRangeRequest>();
    qRegisterMetaType<RemoteRangeError>();
}

RemoteRangeFetcher::~RemoteRangeFetcher()
{
    const QList<QNetworkReply*> replies =
        m_requests.keys();
    for (QNetworkReply* reply : replies)
    {
        if (!reply)
        {
            continue;
        }
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
    m_requests.clear();
}

void RemoteRangeFetcher::fetch(
    const RemoteRangeRequest& request)
{
    if (!request.isValid()
        || request.range.length()
               > m_maximumRequestBytes)
    {
        emit fetchFailed(
            request.requestId,
            rangeError(
                RemoteRangeErrorCode::InvalidResponse,
                QStringLiteral(
                    "远端分片请求参数无效。"),
                false));
        return;
    }

    Context context;
    context.request = request;
    context.bytes.reserve(static_cast<qsizetype>(request.range.length()));
    startRequest(std::move(context));
}

void RemoteRangeFetcher::startRequest(Context context)
{
    const RemoteRangeRequest request = context.request;
    context.responseStart = request.range.start + context.bytes.size();
    context.headersValidated = false;
    context.responseRejected = false;
    QNetworkRequest networkRequest(request.originUrl);
    // This is an inactivity timeout; a slow but progressing transfer remains alive.
    networkRequest.setTransferTimeout(15000);
    networkRequest.setAttribute(
        QNetworkRequest::RedirectPolicyAttribute,
        request.requestContext.isValid()
            ? QNetworkRequest::SameOriginRedirectPolicy
            : QNetworkRequest::NoLessSafeRedirectPolicy);
    networkRequest.setHeader(
        QNetworkRequest::UserAgentHeader,
        QStringLiteral("QtMusic/1.0"));
    networkRequest.setRawHeader(QByteArrayLiteral("Accept-Encoding"), QByteArrayLiteral("identity"));
    networkRequest.setRawHeader(
        QByteArrayLiteral("Range"),
        QByteArrayLiteral("bytes=")
            + QByteArray::number(context.responseStart)
            + '-'
            + QByteArray::number(request.range.end));
    if (isStrongEtag(request.strongEtag))
    {
        networkRequest.setRawHeader(
            QByteArrayLiteral("If-Range"),
            request.strongEtag.trimmed().toLatin1());
    }
    else
    {
        networkRequest.setRawHeader(
            QByteArrayLiteral("If-Range"),
            request.lastModified.trimmed().toLatin1());
    }
    PinnedRequestPolicy::applyHeaders(
        networkRequest,
        request.requestContext);

    QNetworkReply* reply = m_manager->get(networkRequest);
    m_requests.insert(reply, std::move(context));
    PinnedRequestPolicy::attachTlsGuard(
        reply,
        request.requestContext,
        this,
        [this, reply](const QString& message) {
        const auto found = m_requests.find(reply);
        if (found == m_requests.end())
        {
            return;
        }
        found->forcedFailure = true;
        found->forcedError = rangeError(
            RemoteRangeErrorCode::AuthenticationRequired,
            message,
            false);
    });

    connect(reply,
            &QNetworkReply::readyRead,
            this,
            [this, reply]() {
        readAvailable(reply);
    });
    connect(reply,
            &QNetworkReply::finished,
            this,
            [this, reply]() {
        finish(reply);
    });
}

void RemoteRangeFetcher::cancel(quint64 requestId)
{
    if (m_retries.remove(requestId))
        emit fetchFailed(requestId, rangeError(RemoteRangeErrorCode::Cancelled,
            QStringLiteral("远端分片请求已取消。"), false));
    const QList<QNetworkReply*> replies =
        m_requests.keys();
    for (QNetworkReply* reply : replies)
    {
        const auto context = m_requests.constFind(reply);
        if (context == m_requests.cend()
            || context->request.requestId != requestId)
        {
            continue;
        }
        Context& mutableContext = m_requests[reply];
        mutableContext.forcedFailure = true;
        mutableContext.forcedError = rangeError(
            RemoteRangeErrorCode::Cancelled,
            QStringLiteral("远端分片请求已取消。"));
        reply->abort();
    }
}

void RemoteRangeFetcher::cancelAll()
{
    const auto pending = m_retries.keys();
    m_retries.clear();
    for (const quint64 requestId : pending)
        emit fetchFailed(requestId, rangeError(RemoteRangeErrorCode::Cancelled,
            QStringLiteral("远端分片请求已取消。"), false));
    const QList<QNetworkReply*> replies =
        m_requests.keys();
    for (QNetworkReply* reply : replies)
    {
        Context& context = m_requests[reply];
        context.forcedFailure = true;
        context.forcedError = rangeError(
            RemoteRangeErrorCode::Cancelled,
            QStringLiteral("远端分片请求已取消。"));
        reply->abort();
    }
}

void RemoteRangeFetcher::readAvailable(
    QNetworkReply* reply)
{
    auto context = m_requests.find(reply);
    if (context == m_requests.end()
        || context->forcedFailure || context->responseRejected)
    {
        return;
    }

    if (!validateHeaders(reply))
    {
        context = m_requests.find(reply);
        if (context != m_requests.end() && !context->forcedFailure
            && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() > 0)
        {
            context->responseRejected = true;
            reply->abort();
        }
        return;
    }
    context = m_requests.find(reply);
    if (context == m_requests.end()) return;
    const QByteArray incoming = reply->readAll();
    context->bytes.append(incoming);
    if (context->bytes.size()
        > context->request.range.length())
    {
        context->forcedFailure = true;
        context->forcedError = rangeError(
            RemoteRangeErrorCode::InvalidResponse,
            QStringLiteral(
                "远端返回的分片超过请求范围。"),
            false);
        reply->abort();
        return;
    }
    if (!incoming.isEmpty())
    {
        const auto request = context->request;
        const QByteArray bytes = context->bytes;
        emit fetchProgress(request.requestId, request.range, bytes);
    }
}

bool RemoteRangeFetcher::validateHeaders(QNetworkReply* reply)
{
    auto context = m_requests.find(reply);
    if (context == m_requests.end() || context->forcedFailure) return false;
    if (context->headersValidated) return true;
    if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 206) return false;
    const auto contentRange = HttpByteRange::parseContentRange(reply->rawHeader("Content-Range"));
    RemoteRangeError failure;
    bool invalid = false;
    if (contentRange.kind != HttpContentRangeKind::Range
        || contentRange.range.start != context->responseStart
        || contentRange.range.end != context->request.range.end
        || contentRange.totalSize != context->request.expectedTotalSize)
    {
        invalid = true;
        failure = rangeError(RemoteRangeErrorCode::InvalidResponse,
            QStringLiteral("远端分片响应范围不一致。"), false);
    }
    const QString etag = QString::fromLatin1(reply->rawHeader("ETag")).trimmed();
    const QString modified = QString::fromLatin1(reply->rawHeader("Last-Modified")).trimmed();
    if ((isStrongEtag(context->request.strongEtag) && !etag.isEmpty()
         && etag != context->request.strongEtag.trimmed())
        || (!isStrongEtag(context->request.strongEtag) && !modified.isEmpty()
            && modified != context->request.lastModified.trimmed()))
    {
        invalid = true;
        failure = rangeError(RemoteRangeErrorCode::OriginVersionChanged,
            QStringLiteral("远端媒体版本已变化。"), false);
    }
    if (invalid)
    {
        context->forcedFailure = true;
        context->forcedError = failure;
        reply->abort();
        return false;
    }
    context->headersValidated = true;
    return true;
}

bool RemoteRangeFetcher::scheduleRetry(QNetworkReply* reply, const RemoteRangeError& error)
{
    auto found = m_requests.find(reply);
    if (found == m_requests.end() || !error.recoverable
        || error.code == RemoteRangeErrorCode::Cancelled || found->retryCount >= 3) return false;
    Context context = *found;
    // An unvalidated response never contributes bytes to the resumed range.
    ++context.retryCount;
    context.retrySerial = m_nextRetrySerial++;
    const quint64 serial = context.retrySerial;
    const quint64 requestId = context.request.requestId;
    const int delays[] = {250, 750, 1500};
    const int delay = delays[context.retryCount - 1];
    m_requests.erase(found);
    reply->deleteLater();
    m_retries.insert(requestId, std::move(context));
    QTimer::singleShot(delay, this, [this, requestId, serial]() {
        const auto pending = m_retries.constFind(requestId);
        if (pending == m_retries.cend() || pending->retrySerial != serial) return;
        Context next = m_retries.take(requestId);
        startRequest(std::move(next));
    });
    return true;
}

void RemoteRangeFetcher::finish(
    QNetworkReply* reply)
{
    auto contextIterator = m_requests.find(reply);
    if (contextIterator == m_requests.end())
    {
        reply->deleteLater();
        return;
    }

    readAvailable(reply);
    contextIterator = m_requests.find(reply);
    if (contextIterator == m_requests.end())
    {
        return;
    }
    const Context context = *contextIterator;
    if (context.forcedFailure)
    {
        failAndDispose(reply, context.forcedError);
        return;
    }

    const int status = reply->attribute(
        QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool completeRange = status == 206 && context.headersValidated
        && context.bytes.size() == context.request.range.length();
    if (status != 206 || (reply->error() != QNetworkReply::NoError && !completeRange))
    {
        const auto failure = classifyFailure(reply, status);
        if (scheduleRetry(reply, failure)) return;
        failAndDispose(reply, failure);
        return;
    }

    if (!completeRange)
    {
        failAndDispose(
            reply,
            rangeError(
                RemoteRangeErrorCode::InvalidResponse,
                QStringLiteral(
                    "远端分片响应范围不一致。"),
                false));
        return;
    }

    const quint64 requestId =
        context.request.requestId;
    const ByteSpan range = context.request.range;
    const QByteArray bytes = context.bytes;
    m_requests.erase(contextIterator);
    reply->deleteLater();
    emit fetchSucceeded(requestId, range, bytes);
}

void RemoteRangeFetcher::failAndDispose(
    QNetworkReply* reply,
    const RemoteRangeError& error)
{
    const auto context = m_requests.find(reply);
    if (context == m_requests.end())
    {
        reply->deleteLater();
        return;
    }
    const quint64 requestId =
        context->request.requestId;
    m_requests.erase(context);
    reply->deleteLater();
    emit fetchFailed(requestId, error);
}

RemoteRangeError RemoteRangeFetcher::classifyFailure(
    QNetworkReply* reply,
    int httpStatus) const
{
    if (httpStatus == 401 || httpStatus == 403)
    {
        return rangeError(
            RemoteRangeErrorCode::AuthenticationRequired,
            QStringLiteral("服务器拒绝读取媒体分片。"),
            false);
    }
    if (httpStatus == 416)
    {
        return rangeError(
            RemoteRangeErrorCode::RangeRejected,
            QStringLiteral("服务器拒绝该字节范围。"),
            false);
    }
    if (httpStatus >= 500 || httpStatus == 408 || httpStatus == 429)
    {
        return rangeError(
            RemoteRangeErrorCode::ServerFailure,
            QStringLiteral("媒体服务器暂时不可用。"));
    }
    if (httpStatus == 200)
    {
        return rangeError(
            RemoteRangeErrorCode::OriginVersionChanged,
            QStringLiteral(
                "媒体版本变化或服务器忽略了条件范围。"),
            false);
    }
    if (httpStatus >= 400)
        return rangeError(RemoteRangeErrorCode::InvalidResponse,
            QStringLiteral("服务器无法提供该媒体分片。"), false);
    if (isTransportUnavailable(reply->error()))
    {
        return rangeError(
            RemoteRangeErrorCode::NetworkUnavailable,
            QStringLiteral("当前网络不可用。"));
    }
    if (reply->error()
        == QNetworkReply::OperationCanceledError)
    {
        return rangeError(
            RemoteRangeErrorCode::Cancelled,
            QStringLiteral("远端分片请求已取消。"));
    }

    const QString detail = reply->errorString().trimmed();
    return rangeError(
        RemoteRangeErrorCode::NetworkFailure,
        detail.isEmpty()
            ? QStringLiteral("无法读取远端媒体分片。")
            : detail);
}

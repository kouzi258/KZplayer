#include "lanrepresentationclient.h"

#include "pinnedrequestpolicy.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

LanRepresentationClient::LanRepresentationClient(QObject* parent)
    : ILanRepresentationClient(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

void LanRepresentationClient::prepare(
    quint64 sessionId,
    const PlaybackQueueItem& item,
    const LanRequestContext& context)
{
    QUrl endpoint = item.url;
    endpoint.setPath(
        QStringLiteral("/media/representations/%1/%2/prepare")
            .arg(item.musicId,
                 item.requestedQualityProfile));
    endpoint.setQuery(QString());
    endpoint.setFragment(QString());

    QNetworkRequest request(endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));
    PinnedRequestPolicy::applyHeaders(request, context);
    QNetworkReply* reply = m_network->post(request, QByteArrayLiteral("{}"));
    m_pending.insert(sessionId, Pending{item, reply, false, {}});
    PinnedRequestPolicy::attachTlsGuard(
        reply,
        context,
        this,
        [this, sessionId](const QString& message) {
        auto iterator = m_pending.find(sessionId);
        if (iterator != m_pending.end())
        {
            iterator->tlsRejected = true;
            iterator->tlsError = message;
        }
    });
    connect(reply, &QNetworkReply::finished,
            this, [this, sessionId]() { finish(sessionId); });
}

void LanRepresentationClient::cancelBefore(quint64 sessionId)
{
    QMutableHashIterator<quint64, Pending> iterator(m_pending);
    while (iterator.hasNext())
    {
        iterator.next();
        if (iterator.key() < sessionId)
        {
            if (iterator.value().reply)
            {
                iterator.value().reply->abort();
                iterator.value().reply->deleteLater();
            }
            iterator.remove();
        }
    }
}

void LanRepresentationClient::finish(quint64 sessionId)
{
    auto iterator = m_pending.find(sessionId);
    if (iterator == m_pending.end())
    {
        return;
    }
    const Pending pending = iterator.value();
    m_pending.erase(iterator);
    QNetworkReply* reply = pending.reply;
    const QByteArray body = reply ? reply->readAll() : QByteArray();
    const QString transportError = reply
        ? reply->errorString()
        : tr("表征请求已失效");
    const bool networkFailed = !reply
        || pending.tlsRejected
        || (reply->error() != QNetworkReply::NoError
            && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 0);
    if (reply)
    {
        reply->deleteLater();
    }
    if (networkFailed)
    {
        emit failed(sessionId,
                    pending.tlsRejected
                        ? pending.tlsError
                        : transportError);
        return;
    }

    const QJsonObject envelope = QJsonDocument::fromJson(body).object();
    const QJsonObject payload = envelope.value(QStringLiteral("payload")).toObject();
    const QJsonObject representation =
        payload.value(QStringLiteral("representation")).toObject();
    const QJsonObject fallback =
        payload.value(QStringLiteral("fallback")).toObject();
    const QString state = payload.value(QStringLiteral("state")).toString();
    QUrl selectedUrl;
    QString actualProfile;
    if (state == QStringLiteral("ready") && !representation.isEmpty())
    {
        selectedUrl = pending.item.url.resolved(
            QUrl(representation.value(QStringLiteral("content_url")).toString()));
        actualProfile = representation.value(QStringLiteral("profile")).toString();
    }
    else
    {
        selectedUrl = QUrl(fallback.value(QStringLiteral("stream_url")).toString());
        actualProfile = fallback.value(QStringLiteral("actual_profile")).toString();
    }
    if (!selectedUrl.isValid() || selectedUrl.isEmpty())
    {
        emit failed(sessionId, tr("服务器没有返回可播放的媒体地址"));
        return;
    }
    emit selected(sessionId,
                  selectedUrl,
                  actualProfile.isEmpty() ? pending.item.quality : actualProfile,
                  payload.value(QStringLiteral("message")).toString());
}

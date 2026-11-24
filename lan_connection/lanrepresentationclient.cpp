#include "lanrepresentationclient.h"
#include "pinnedrequestpolicy.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

namespace {
bool sameOrigin(const QUrl& first, const QUrl& second)
{
    const auto port = [](const QUrl& url) { return url.port(url.scheme() == QStringLiteral("https") ? 443 : 80); };
    return second.isValid() && !second.isEmpty() && second.userInfo().isEmpty()
        && first.scheme() == second.scheme() && first.host() == second.host()
        && port(first) == port(second);
}
}

LanRepresentationClient::LanRepresentationClient(QObject* parent)
    : ILanRepresentationClient(parent), m_network(new QNetworkAccessManager(this)) {}

void LanRepresentationClient::prepare(quint64 sessionId, const PlaybackQueueItem& item,
                                      const LanRequestContext& context)
{
    discard(sessionId);
    Pending pending;
    pending.item = item;
    pending.context = context;
    pending.pollTimer = new QTimer(this);
    pending.pollTimer->setSingleShot(true);
    pending.deadline = new QTimer(this);
    pending.deadline->setSingleShot(true);
    connect(pending.pollTimer, &QTimer::timeout, this, [this, sessionId]() { send(sessionId); });
    connect(pending.deadline, &QTimer::timeout, this, [this, sessionId]() {
        discard(sessionId);
        emit failed(sessionId, tr("低码率音频准备超时，请稍后重试或检查服务器转码状态。"));
    });
    m_pending.insert(sessionId, pending);
    pending.deadline->start(180000);
    send(sessionId);
}

void LanRepresentationClient::send(quint64 sessionId)
{
    auto pending = m_pending.find(sessionId);
    if (pending == m_pending.end()) return;
    QUrl endpoint = pending->item.url;
    // Library asset IDs are client-owned; the server identity comes from its advertised audio URL.
    const int streamPath = endpoint.path().lastIndexOf(QStringLiteral("/media/stream/"));
    const QString serverMediaId = streamPath >= 0 ? endpoint.fileName() : pending->item.musicId;
    const QString prefix = streamPath >= 0 ? endpoint.path().left(streamPath) : QString();
    endpoint.setPath(prefix + QStringLiteral("/media/representations/%1/%2/prepare")
                         .arg(serverMediaId, pending->item.requestedQualityProfile));
    endpoint.setQuery(QString());
    endpoint.setFragment(QString());
    QNetworkRequest request(endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    PinnedRequestPolicy::applyHeaders(request, pending->context);
    const auto& hints = pending->item.networkHints;
    const QJsonObject body{{QStringLiteral("network"), QJsonObject{
        {QStringLiteral("throughput_kbps"), hints.throughputKbps},
        {QStringLiteral("current_profile"), hints.currentProfile},
        {QStringLiteral("rebuffer_count"), hints.rebufferCount},
        {QStringLiteral("stable_seconds"), hints.stableSeconds}}}};
    QNetworkReply* reply = m_network->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    pending->reply = reply;
    pending->tlsRejected = false;
    pending->tlsError.clear();
    PinnedRequestPolicy::attachTlsGuard(reply, pending->context, this,
        [this, sessionId, reply](const QString& message) {
            auto current = m_pending.find(sessionId);
            if (current != m_pending.end() && current->reply == reply) {
                current->tlsRejected = true;
                current->tlsError = message;
            }
        });
    connect(reply, &QNetworkReply::finished, this,
            [this, sessionId, reply]() { finish(sessionId, reply); });
}

void LanRepresentationClient::discard(quint64 sessionId)
{
    const auto pending = m_pending.take(sessionId);
    for (QTimer* timer : {pending.pollTimer, pending.deadline}) {
        if (timer) { timer->stop(); timer->deleteLater(); }
    }
    if (pending.reply) {
        pending.reply->disconnect(this);
        pending.reply->abort();
        pending.reply->deleteLater();
    }
}

void LanRepresentationClient::cancelBefore(quint64 sessionId)
{
    const auto sessions = m_pending.keys();
    for (const quint64 old : sessions) if (old < sessionId) discard(old);
}

void LanRepresentationClient::finish(quint64 sessionId, QNetworkReply* reply)
{
    auto iterator = m_pending.find(sessionId);
    if (iterator == m_pending.end() || iterator->reply != reply) return;
    const Pending pending = *iterator;
    iterator->reply = nullptr;
    const auto body = reply->readAll();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool networkFailed = pending.tlsRejected || (reply->error() != QNetworkReply::NoError && status == 0);
    const QString networkError = pending.tlsRejected ? pending.tlsError : reply->errorString();
    reply->deleteLater();
    const bool automatic = pending.item.requestedQualityProfile == QStringLiteral("auto");
    if (networkFailed) {
        if (automatic && !pending.tlsRejected && iterator->transportRetries < 3) {
            iterator->pollTimer->start(1000 * ++iterator->transportRetries);
            return;
        }
        discard(sessionId);
        emit failed(sessionId, networkError);
        return;
    }
    const QJsonObject envelope = QJsonDocument::fromJson(body).object();
    const QJsonObject payload = envelope.value(QStringLiteral("payload")).toObject();
    const QString state = payload.value(QStringLiteral("state")).toString();
    if (automatic && status == 202 && state == QStringLiteral("preparing")) {
        const int seconds = qBound(1, payload.value(QStringLiteral("retry_after_seconds")).toInt(2), 5);
        iterator->pollTimer->start(seconds * 1000);
        return;
    }
    discard(sessionId);
    const QJsonObject representation = payload.value(QStringLiteral("representation")).toObject();
    const bool ready = status == 200 && state == QStringLiteral("ready") && !representation.isEmpty();
    if (automatic && !ready) {
        QString message = payload.value(QStringLiteral("message")).toString();
        if (message.isEmpty()) message = envelope.value(QStringLiteral("message")).toString();
        emit failed(sessionId, tr("自动流畅播放不可用，请确认服务端已更新并启用 FFmpeg 转码。%1").arg(message));
        return;
    }
    const QJsonObject source = ready ? representation : payload.value(QStringLiteral("fallback")).toObject();
    const QUrl selectedUrl = pending.item.url.resolved(QUrl(source.value(
        ready ? QStringLiteral("content_url") : QStringLiteral("stream_url")).toString()));
    const QString actualProfile = source.value(ready ? QStringLiteral("profile") : QStringLiteral("actual_profile")).toString();
    const bool automaticProfile = actualProfile == QStringLiteral("balanced")
        || actualProfile == QStringLiteral("data-saver") || actualProfile == QStringLiteral("speech-saver");
    if (source.isEmpty() || !sameOrigin(pending.item.url, selectedUrl)
        || (automatic && (!automaticProfile || !selectedUrl.path().startsWith(QStringLiteral("/media/representations/"))))) {
        emit failed(sessionId, tr("服务器没有返回有效的同源低码率媒体地址。"));
        return;
    }
    emit selected(sessionId, selectedUrl,
                  actualProfile.isEmpty() ? pending.item.quality : actualProfile,
                  payload.value(QStringLiteral("message")).toString());
}

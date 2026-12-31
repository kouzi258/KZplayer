#include "lanmvclient.h"
#include "pinnedrequestpolicy.h"
#include "interface/ILanConnectionService.h"
#include "media_cache/mediacachegateway.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include "user_data/applicationpaths.h"
#include <QUrlQuery>
#include <algorithm>

namespace {
bool sameOrigin(const QUrl& url, const QUrl& base) {
    return url.isValid() && url.scheme() == QStringLiteral("https") && url.userInfo().isEmpty()
        && url.host().compare(base.host(), Qt::CaseInsensitive) == 0 && url.port(443) == base.port(443);
}
QString endpointPath(const QUrl& base, const QString& suffix) {
    QString prefix = base.path();
    while (prefix.endsWith(QLatin1Char('/'))) prefix.chop(1);
    return prefix + suffix;
}
}
struct LanMvClient::Operation {
    QString serverId, revision;
    QUrl base;
    LanRequestContext context;
    QList<ServerMvVideo> entries;
    int total = -1;
    bool tlsRejected = false;
};
LanMvClient::LanMvClient(QObject* parent) : QObject(parent),
    m_network(new QNetworkAccessManager(this)), m_gateway(new MediaCacheGateway(this)) {
    m_refreshTimer.setInterval(30000);
    connect(&m_refreshTimer, &QTimer::timeout, this, &LanMvClient::refresh);
    m_resolveTimer.setSingleShot(true);
    m_resolveTimer.setInterval(20000);
    connect(&m_resolveTimer, &QTimer::timeout, this, [this] {
        finishResolution(m_session, {}, tr("服务器 MV 打开超时，请重试。"));
    });
    connect(m_gateway, &MediaCacheGateway::leaseReady, this, [this](quint64 session, const PlayableMedia& media) {
        finishResolution(session, media.playbackUrl, {});
    });
    connect(m_gateway, &MediaCacheGateway::leaseBypassed, this, [this](quint64 session, const PlayableMedia&) {
        finishResolution(session, {}, tr("MV 安全流缓存不可用，无法打开服务器视频。"));
    });
}
LanMvClient::~LanMvClient() { cancel(); }
void LanMvClient::setConnections(ILanConnectionService* service) {
    delete m_observer; m_observer = nullptr;
    const auto replies = m_replies; m_replies.clear();
    for (auto* reply : replies) { reply->disconnect(this); reply->abort(); reply->deleteLater(); }
    cancel(); m_videos.clear(); m_connections = service;
    if (service) {
        m_observer = new QObject(this);
        service->observe(m_observer, [this] { refresh(); });
        m_refreshTimer.start(); refresh();
    } else m_refreshTimer.stop();
    emit changed();
}
QList<ServerMvVideo> LanMvClient::videos() const {
    QList<ServerMvVideo> result;
    for (const auto& entries : m_videos) result.append(entries);
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.serverId == b.serverId ? a.mvId < b.mvId : a.serverId < b.serverId;
    });
    return result;
}
bool LanMvClient::decodePage(const QByteArray& body, const QUrl& base, const QString& serverId,
    QString* revision, int* total, QList<ServerMvVideo>* entries, QString* error) {
    const auto fail = [error] { if (error) *error = QStringLiteral("服务器 MV 目录无效。"); return false; };
    const auto envelope = QJsonDocument::fromJson(body).object();
    if (!envelope.value("code").isDouble() || envelope.value("code").toInt(-1) != 0 || !envelope.value("payload").isObject()) return fail();
    const auto payload = envelope.value("payload").toObject();
    const double count = payload.value("total").toDouble(-1);
    if (count < 0 || count > 10000 || count != int(count) || !payload.value("list").isArray()) return fail();
    *revision = payload.value("revision").toString();
    if (revision->isEmpty()) return fail();
    *total = int(count); entries->clear();
    for (const auto& value : payload.value("list").toArray()) {
        const auto object = value.toObject(); ServerMvVideo video;
        video.serverId = serverId; video.mvId = object.value("mv_id").toString();
        video.musicId = object.value("music_id").toString(); video.title = object.value("title").toString();
        video.streamUrl = base.resolved(QUrl(object.value("stream_url").toString()));
        video.etag = object.value("etag").toString(); video.versionTag = object.value("version_tag").toString();
        video.lastModified = object.value("last_modified").toString(); video.contentType = object.value("content_type").toString();
        const double size = object.value("file_size").toDouble(-1);
        if (video.mvId.isEmpty() || video.musicId.isEmpty() || video.versionTag.isEmpty()
            || video.etag != QStringLiteral("\"%1\"").arg(video.versionTag) || !sameOrigin(video.streamUrl, base)
            || video.streamUrl.path() != endpointPath(base, QStringLiteral("/media/mv/%1").arg(video.mvId))
            || !video.contentType.startsWith(QStringLiteral("video/")) || !object.value("accepts_ranges").toBool()
            || size <= 0 || size > 9007199254740991.0 || size != qint64(size)) return fail();
        video.fileSize = qint64(size); entries->append(video);
    }
    return entries->size() <= 500 && entries->size() <= *total;
}
void LanMvClient::refresh() {
    if (!m_connections) return;
    QSet<QString> online;
    for (const auto& server : m_connections->candidates()) {
        const auto context = m_connections->requestContext(server.serverId);
        const auto state = m_connections->state(server.serverId);
        if (!context.isValid() || (state != LanConnectionState::Online && state != LanConnectionState::Paired)) continue;
        const auto address = std::find_if(server.addresses.cbegin(), server.addresses.cend(),
            [](const QUrl& url) { return url.scheme() == QStringLiteral("https") && !url.host().isEmpty() && url.userInfo().isEmpty(); });
        if (address == server.addresses.cend()) continue;
        online.insert(server.serverId);
        if (m_replies.contains(server.serverId)) continue;
        auto operation = QSharedPointer<Operation>::create();
        operation->serverId = server.serverId; operation->base = *address; operation->context = context;
        requestPage(operation);
    }
    bool removed = false;
    for (const auto& id : m_videos.keys()) if (!online.contains(id)) { m_videos.remove(id); removed = true; }
    for (const auto& id : m_replies.keys()) if (!online.contains(id)) {
        auto* reply = m_replies.take(id); reply->disconnect(this); reply->abort(); reply->deleteLater();
    }
    if (!m_activeServer.isEmpty() && !online.contains(m_activeServer)) {
        finishResolution(m_session, {}, tr("服务器已离线或配对已失效。")); cancel();
    }
    if (removed) emit changed();
}
void LanMvClient::requestPage(const QSharedPointer<Operation>& operation) {
    QUrl url = operation->base; url.setPath(endpointPath(operation->base, QStringLiteral("/catalog/mvs"))); url.setFragment({});
    QUrlQuery query; query.addQueryItem("limit", "500"); query.addQueryItem("offset", QString::number(operation->entries.size())); url.setQuery(query);
    QNetworkRequest request(url);
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    PinnedRequestPolicy::applyHeaders(request, operation->context);
    auto* reply = m_network->get(request); m_replies.insert(operation->serverId, reply);
    PinnedRequestPolicy::attachTlsGuard(reply, operation->context, this, [operation](const QString&) { operation->tlsRejected = true; });
    connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64) { if (received > 8 * 1024 * 1024) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, operation] {
        if (m_replies.value(operation->serverId) != reply) { reply->deleteLater(); return; }
        m_replies.remove(operation->serverId);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool success = !operation->tlsRejected && reply->error() == QNetworkReply::NoError && status == 200;
        const auto body = reply->readAll(); reply->deleteLater();
        const auto current = m_connections ? m_connections->requestContext(operation->serverId) : LanRequestContext{};
        if (!current.isValid() || current.bearerToken != operation->context.bearerToken
            || current.certificateSha256 != operation->context.certificateSha256) return;
        QString revision, error; int total; QList<ServerMvVideo> page;
        if (!success || !decodePage(body, operation->base, operation->serverId, &revision, &total, &page, &error)
            || (!operation->revision.isEmpty() && (revision != operation->revision || total != operation->total))) {
            // No speculative fallback to a media URL; old servers simply have no online MVs.
            if (m_videos.remove(operation->serverId)) emit changed();
            return;
        }
        operation->revision = revision; operation->total = total;
        operation->entries.append(page);
        QSet<QString> ids;
        for (const auto& entry : operation->entries) ids.insert(entry.mvId);
        if (ids.size() != operation->entries.size() || operation->entries.size() > total) return;
        if (operation->entries.size() < total) { if (!page.isEmpty()) requestPage(operation); return; }
        const auto previous = m_videos.value(operation->serverId);
        const bool same = previous.size() == operation->entries.size()
            && std::equal(previous.cbegin(), previous.cend(), operation->entries.cbegin(), [](const auto& a, const auto& b) {
                return a.mvId == b.mvId && a.musicId == b.musicId && a.streamUrl == b.streamUrl
                    && a.versionTag == b.versionTag && a.title == b.title && a.fileSize == b.fileSize
                    && a.contentType == b.contentType && a.etag == b.etag && a.lastModified == b.lastModified;
            });
        if (!same) { m_videos.insert(operation->serverId, operation->entries); emit changed(); }
    });
}
void LanMvClient::resolve(const ServerMvVideo& video, QObject* context, Callback callback) {
    cancel();
    const auto credentials = m_connections ? m_connections->requestContext(video.serverId) : LanRequestContext{};
    const auto available = m_videos.value(video.serverId);
    const bool advertised = std::any_of(available.cbegin(), available.cend(), [&](const auto& entry) {
        return entry.mvId == video.mvId && entry.versionTag == video.versionTag && entry.streamUrl == video.streamUrl;
    });
    if (!context || !callback) return;
    if (!credentials.isValid() || !advertised) { callback({}, tr("这首歌没有可用的在线 MV，或服务器已离线。")); return; }
    const auto health = m_gateway->healthSnapshot();
    if (!health.initialized || (!health.available && !health.lastError.isEmpty())) {
        auto config = MediaCacheConfig::defaults();
        config.rootPath = QDir(QtMusicPaths::writableLocation(QStandardPaths::CacheLocation))
                              .filePath(QStringLiteral("mv-stream"));
        m_gateway->start(config);
    }
    m_context = context; m_callback = std::move(callback); m_activeServer = video.serverId;
    const quint64 session = ++m_session;
    m_destroyed = connect(context, &QObject::destroyed, this, [this, session] { if (session == m_session) cancel(); });
    PlayableMedia media; media.mediaId = QStringLiteral("mv:%1:%2").arg(video.serverId, video.mvId);
    media.sourceKind = MediaSourceKind::Http; media.playbackUrl = video.streamUrl; media.title = video.title;
    media.fileSize = video.fileSize; media.contentType = video.contentType; media.etag = video.etag;
    media.versionTag = QStringLiteral("etag:") + video.etag; media.lastModified = video.lastModified;
    media.qualityProfile = QStringLiteral("mv-original"); media.acceptsRanges = true; media.requestContext = credentials;
    m_resolveTimer.start(); m_gateway->requestPlaybackLease(session, media);
}
void LanMvClient::finishResolution(quint64 session, const QUrl& source, const QString& error) {
    if (session != m_session || !m_context || !m_callback) { if (session != m_session) m_gateway->releaseSession(session); return; }
    m_resolveTimer.stop();
    if (!error.isEmpty()) m_gateway->releaseSession(session);
    auto callback = std::move(m_callback); m_callback = {};
    callback(source, error);
}
void LanMvClient::cancel(QObject* context) {
    if (context && m_context != context) return;
    m_resolveTimer.stop(); disconnect(m_destroyed);
    m_callback = {}; m_context.clear(); m_activeServer.clear();
    m_gateway->releaseSession(m_session); m_gateway->cancelBefore(++m_session);
}

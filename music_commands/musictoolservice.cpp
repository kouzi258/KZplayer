#include "musictoolservice.h"
#include "musiccommandcatalog.h"
#include "lan_connection/pinnedrequestpolicy.h"
#include "library_core/librarycore.h"
#include "library_core/musicplaylistcommands.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QPointer>
#include <QRandomGenerator>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>

namespace
{
QString stateName(PlaybackStatus state)
{
    switch (state)
    {
    case PlaybackStatus::Empty:
        return "empty";
    case PlaybackStatus::Resolving:
        return "resolving";
    case PlaybackStatus::Recovering:
        return "recovering";
    case PlaybackStatus::Opening:
        return "opening";
    case PlaybackStatus::Buffering:
        return "buffering";
    case PlaybackStatus::Playing:
        return "playing";
    case PlaybackStatus::Paused:
        return "paused";
    case PlaybackStatus::Stopped:
        return "stopped";
    case PlaybackStatus::Ended:
        return "ended";
    case PlaybackStatus::Failed:
        return "failed";
    }
    return "unavailable";
}
QString modeName(PlaybackMode mode)
{
    switch (mode) {
    case PlaybackMode::Loop: return QStringLiteral("loop");
    case PlaybackMode::Random: return QStringLiteral("random");
    case PlaybackMode::RepeatOne: return QStringLiteral("repeat-one");
    }
    return {};
}
PlaybackQueueItem queueItem(const LibraryTrack &t)
{
    PlaybackQueueItem item;
    item.musicId = t.assetId;
    item.libraryEntryId = t.entryId;
    item.title = t.title;
    item.artist = t.artist;
    item.album = t.album;
    item.url = t.sourceUrl;
    item.requestContextId = t.requestContextId;
    item.durationMs = t.durationMs;
    item.quality = t.quality;
    return item;
}
bool playable(const LibraryTrack &t)
{
    return t.available && !t.sourceUrl.isEmpty() && t.sourceUrl.isValid() &&
           (!t.sourceUrl.isLocalFile() || QFileInfo::exists(t.sourceUrl.toLocalFile()));
}
} // namespace
MusicToolService::MusicToolService(MusicToolContext context, QObject *parent,
                                   QNetworkAccessManager *network)
    : MusicCommandExecutor(parent), m_context(std::move(context)),
      m_network(network ? network : new QNetworkAccessManager(this))
{
    m_identityKey = contextKey();
}
MusicToolIdentity MusicToolService::identity() const
{
    return m_context.identity ? m_context.identity() : MusicToolIdentity{};
}
QString MusicToolService::contextKey() const
{
    const auto auth = identity();
    return QString::fromUtf8(
        QJsonDocument(QJsonArray{auth.scope, auth.baseUrl.toString(), auth.request.serverId,
                                 QString::fromLatin1(auth.request.certificateSha256.toHex()),
                                 auth.request.isValid()})
            .toJson(QJsonDocument::Compact));
}
qint64 MusicToolService::controlRevision() const
{
    return m_context.playback ? qint64(m_context.playback().controlRevision) : 0;
}
void MusicToolService::refreshIdentity()
{
    const QString key = contextKey();
    if (key == m_identityKey)
        return;
    m_identityKey = key;
    ++m_identityGeneration;
    for (auto it = m_sessions.begin(); it != m_sessions.end(); ++it)
        it.value() = Session{};
    emit contextInvalidated();
}
void MusicToolService::releaseOwner(QObject *owner)
{
    m_sessions.remove(owner);
}
MusicToolService::Session &MusicToolService::session(QObject *owner)
{
    if (!m_sessions.contains(owner))
    {
        connect(owner, &QObject::destroyed, this, [this, owner] { m_sessions.remove(owner); });
        m_sessions.insert(owner, {});
    }
    auto &s = m_sessions[owner];
    if (s.context != contextKey())
    {
        s = {};
        s.context = contextKey();
    }
    return s;
}
QString MusicToolService::namedRef(QHash<QString, QString> &refs, const QString &value,
                                   const QString &prefix)
{
    for (auto it = refs.begin(); it != refs.end(); ++it)
        if (it.value() == value)
            return it.key();
    if (refs.size() >= 4096)
        return {};
    const QString ref = prefix + QUuid::createUuid().toString(QUuid::WithoutBraces);
    refs.insert(ref, value);
    return ref;
}
QString MusicToolService::trackRef(Session &s, const LibraryTrack &track)
{
    for (auto it = s.tracks.begin(); it != s.tracks.end(); ++it)
        if (it->assetId == track.assetId && it->requestContextId == track.requestContextId)
        {
            it.value() = track;
            return it.key();
        }
    if (s.tracks.size() >= 4096)
        return {};
    const QString ref = "trk_" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    s.tracks.insert(ref, track);
    return ref;
}
QJsonObject MusicToolService::trackData(Session &s, const LibraryTrack &track)
{
    return {{"trackRef", trackRef(s, track)},
            {"title", track.title.left(512)},
            {"artist", track.artist.left(512)},
            {"album", track.album.left(512)},
            {"durationMs", track.durationMs},
            {"source", track.requestContextId.isEmpty() ? "local" : "server"},
            {"playable", playable(track)}};
}
QJsonObject MusicToolService::statusData() const
{
    if (!m_context.playback)
        return {{"state", "unavailable"}};
    const auto s = m_context.playback();
    return {{"state", stateName(s.status)},
            {"title", s.currentItem.title.left(512)},
            {"artist", s.currentItem.artist.left(512)},
            {"positionMs", s.positionMs},
            {"durationMs", s.durationMs},
            {"volume", s.volume}, {"muted", s.muted}, {"mode", modeName(s.mode)},
            {"queueSize", s.queueSize}, {"currentIndex", s.currentIndex},
            {"playbackSessionId", QString::number(s.sessionId)},
            {"controlRevision", QString::number(s.controlRevision)}};
}
void MusicToolService::execute(QObject *owner, QObject *operation,
                               const MusicCommandRequest &request, Completion done)
{
    const auto validation = validateMusicCommand(request.command, request.arguments);
    if (!validation.isEmpty()) { done("failed", validation, {}); return; }
    const auto &refs = session(owner);
    if (refs.tracks.size() > 4000 || refs.tags.size() > 4000 || refs.playlists.size() > 4000)
    {
        done("failed", "SESSION_FULL", {});
        return;
    }
    const QString context = contextKey();
    auto *timer = new QTimer(operation);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, operation, [this, operation, done] {
        auto result = statusData();
        result.insert("submitted", operation->property("submitted").toBool());
        done("timed_out", "TIMEOUT", result);
    });
    timer->start(request.command == "tracks.select" ? qMax(m_context.timeoutMs, 60000)
                                                    : m_context.timeoutMs);
    Completion checked = [this, context, timer, done](QString outcome, QString code,
                                                      QJsonObject data) {
        timer->stop();
        if (context != contextKey())
            done("failed", "STALE_CONTEXT", {});
        else
            done(outcome, code, data);
    };
    if (request.command == "status")
    {
        checked("succeeded", "OK", statusData());
        return;
    }
    if (request.command == "server.status") {
        if (!m_context.serverStatus) { checked("failed", "PROVIDER_UNAVAILABLE", {}); return; }
        const auto snapshot = m_context.serverStatus();
        QJsonArray servers;
        for (const auto& value : snapshot.value("servers").toArray()) {
            if (servers.size() == 32) break;
            const auto server = value.toObject();
            servers.append(QJsonObject{{"displayName", server.value("displayName").toString().left(128)},
                {"state", server.value("state").toString().left(64)},
                {"trackCount", qMax(0, server.value("trackCount").toInt())},
                {"active", server.value("active").toBool()}});
        }
        checked("succeeded", "OK", {{"enabled", snapshot.value("enabled").toBool()},
            {"syncing", snapshot.value("syncing").toBool()}, {"servers", servers}});
        return;
    }
    if (request.command == "app.open") {
        if (!m_context.openPage) { checked("failed", "PROVIDER_UNAVAILABLE", {}); return; }
        const bool opened = m_context.openPage(request.arguments.value("page").toString());
        operation->setProperty("submitted", opened);
        checked(opened ? "succeeded" : "failed", opened ? "PAGE_OPENED" : "PAGE_UNAVAILABLE",
            {{"page", request.arguments.value("page")}, {"opened", opened}});
        return;
    }
    if (request.command == "seek") {
        seek(operation, request, checked);
        return;
    }
    if (request.command == "queue.list") {
        queueList(request, checked);
        return;
    }
    if (request.command == "favorite.set") {
        if (!m_context.playback || !m_context.favorite) {
            checked("failed", "PROVIDER_UNAVAILABLE", {}); return;
        }
        const auto before = m_context.playback();
        if (request.expectedControlRevision != qint64(before.controlRevision)) {
            checked("superseded", "STALE_CONTEXT", {}); return;
        }
        if (!before.hasCurrent || before.currentItem.musicId.isEmpty()) {
            checked("failed", "NO_CURRENT_TRACK", {}); return;
        }
        const bool liked = request.arguments.value("liked").toBool();
        if (!m_context.favorite(before.currentItem, liked)) {
            checked("failed", "FAVORITE_FAILED", {}); return;
        }
        checked("succeeded", "OK", {{"title", before.currentItem.title.left(512)}, {"liked", liked}});
        return;
    }
    if (request.command == "volume.adjust" && m_context.playback) {
        auto absolute = request;
        absolute.command = QStringLiteral("volume.set");
        const int volume = m_context.playback().volume + request.arguments.value("delta").toInt();
        absolute.arguments = {{"value", qBound(0, volume, 100)}};
        configure(operation, absolute, checked);
        return;
    }
    if (request.command == "volume.set" || request.command == "mute.set" || request.command == "mode.set") {
        configure(operation, request, checked);
        return;
    }
    if (request.command == "tracks.select")
    {
        selectTracks(owner, operation, request, checked);
        return;
    }
    if (request.command == "search" || request.command.startsWith("tags."))
    {
        search(owner, operation, request, checked);
        return;
    }
    if (request.command == "track.current") {
        if (!m_context.playback || request.expectedControlRevision != controlRevision()) {
            checked("superseded", "STALE_CONTEXT", {}); return;
        }
        const auto now = m_context.playback();
        if (!now.hasCurrent || now.currentItem.musicId.isEmpty()) {
            checked("failed", "NO_CURRENT_TRACK", {}); return;
        }
        const auto &item = now.currentItem;
        LibraryTrack track;
        track.assetId = item.musicId;
        track.entryId = item.libraryEntryId;
        track.title = item.title;
        track.artist = item.artist;
        track.album = item.album;
        track.sourceUrl = item.url;
        track.quality = item.quality;
        track.requestContextId = item.requestContextId;
        track.durationMs = item.durationMs;
        track.available = true;
        checked("succeeded", "OK", trackData(session(owner), track));
        return;
    }
    if (request.command == "track.get")
    {
        auto &s = session(owner);
        const auto ref = request.arguments.value("trackRef").toString();
        if (!s.tracks.contains(ref))
        {
            checked("failed", "UNKNOWN_REFERENCE", {});
            return;
        }
        checked("succeeded", "OK", trackData(s, s.tracks.value(ref)));
        return;
    }
    if (request.command.startsWith("playlist."))
    {
        playlist(owner, request, checked);
        return;
    }
    if (request.command == "play" || request.command == "queue.play" || request.command == "library.play"
        || request.command == "pause" || request.command == "resume"
        || request.command == "stop" || request.command == "next" || request.command == "previous")
        transport(owner, operation, request, checked);
    else checked("failed", "UNKNOWN_COMMAND", {});
}
void MusicToolService::queueList(const MusicCommandRequest &request, Completion done)
{
    if (!m_context.queue) { done("failed", "PROVIDER_UNAVAILABLE", {}); return; }
    const auto queue = m_context.queue();
    const int offset = request.arguments.value("offset").toInt();
    const int limit = request.arguments.value("limit").toInt(10);
    QJsonArray rows;
    for (int i = offset; i < queue.items.size() && i < offset + limit; ++i) {
        const auto &item = queue.items.at(i);
        rows.append(QJsonObject{{"number", i + 1}, {"current", queue.currentIndex == i},
            {"title", item.title.left(128)}, {"artist", item.artist.left(128)}});
    }
    done("succeeded", "OK", {{"total", queue.items.size()}, {"tracks", rows}});
}

void MusicToolService::seek(QObject *operation, const MusicCommandRequest &request, Completion done)
{
    if (!m_context.playback || !m_context.configurePlayback || !m_context.observePlayback) {
        done("failed", "PROVIDER_UNAVAILABLE", {}); return;
    }
    const auto before = m_context.playback();
    if (request.expectedControlRevision != qint64(before.controlRevision)) {
        done("superseded", "STALE_CONTEXT", {}); return;
    }
    if (!before.hasCurrent) { done("failed", "NO_CURRENT_TRACK", {}); return; }
    if (before.durationMs <= 0 || before.seeking ||
        (before.status != PlaybackStatus::Playing && before.status != PlaybackStatus::Paused)) {
        done("failed", "SEEK_UNAVAILABLE", {}); return;
    }
    const auto args = request.arguments;
    qint64 target = args.value("seconds").toInteger() * 1000;
    if (args.contains("percent"))
        target = qRound64(before.durationMs * (args.value("percent").toDouble() / 100.0));
    if (args.contains("deltaSeconds"))
        target = qMax<qint64>(0, before.positionMs + args.value("deltaSeconds").toInteger() * 1000);
    if (target > before.durationMs) { done("failed", "SEEK_OUT_OF_RANGE", {}); return; }
    auto normalized = request;
    normalized.arguments = {{"positionMs", target}};
    configure(operation, normalized, done);
}

void MusicToolService::configure(QObject *operation, const MusicCommandRequest &request, Completion done)
{
    if (!m_context.playback || !m_context.configurePlayback || !m_context.observePlayback) {
        done("failed", "PROVIDER_UNAVAILABLE", {}); return;
    }
    if (request.expectedControlRevision != controlRevision()) {
        done("superseded", "STALE_CONTEXT", {}); return;
    }
    const auto sessionId = m_context.playback().sessionId;
    m_context.configurePlayback(request.command, request.arguments);
    operation->setProperty("submitted", true);
    const auto submitted = m_context.playback();
    const auto check = [this, done, submitted, request, sessionId] {
        const auto now = m_context.playback();
        auto result = statusData();
        result.insert("submitted", true);
        if (now.controlRevision != submitted.controlRevision || now.sessionId != sessionId) {
            done("superseded", "SUPERSEDED", result); return;
        }
        if (request.command == "seek") {
            if (now.status == PlaybackStatus::Failed || !now.errorText.isEmpty())
                done("failed", "SEEK_UNAVAILABLE", result);
            else if (!now.seeking && qAbs(now.positionMs - request.arguments.value("positionMs").toInteger()) <= 500)
                done("succeeded", "OK", result);
            return;
        }
        const bool matches = request.command == "volume.set"
            ? now.volume == request.arguments.value("value").toInt()
            : request.command == "mute.set"
                ? now.muted == request.arguments.value("muted").toBool()
                : modeName(now.mode) == request.arguments.value("mode").toString();
        if (matches) done("succeeded", "OK", result);
    };
    m_context.observePlayback(operation, check);
    check();
}
void MusicToolService::readServer(QObject *operation, const QString &path, const QUrlQuery &query,
                                  std::function<void(QString, QJsonArray)> accept)
{
    const auto auth = identity();
    if (!auth.request.isValid() || auth.baseUrl.scheme() != "https")
    {
        accept("SERVER_UNAVAILABLE", {});
        return;
    }
    QUrl url = auth.baseUrl.resolved(QUrl(path));
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(m_context.timeoutMs);
    PinnedRequestPolicy::applyHeaders(request, auth.request);
    auto *reply = m_network->get(request);
    auto rejection = std::make_shared<QString>();
    auto bytes = std::make_shared<QByteArray>();
    PinnedRequestPolicy::attachTlsGuard(
        reply, auth.request, operation,
        [rejection](const QString &) { *rejection = "CERTIFICATE_MISMATCH"; });
    QPointer<QNetworkReply> guard(reply);
    connect(operation, &QObject::destroyed, reply, [guard] {
        if (guard)
        {
            guard->abort();
            guard->deleteLater();
        }
    });
    connect(reply, &QNetworkReply::readyRead, operation, [reply, bytes, rejection] {
        bytes->append(reply->readAll());
        if (bytes->size() > 2 * 1024 * 1024)
        {
            *rejection = "RESPONSE_TOO_LARGE";
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, operation, [reply, bytes, rejection, accept] {
        bytes->append(reply->readAll());
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool failed = reply->error() != QNetworkReply::NoError;
        reply->deleteLater();
        if (!rejection->isEmpty())
        {
            accept(*rejection, {});
            return;
        }
        if (bytes->size() > 2 * 1024 * 1024)
        {
            accept("RESPONSE_TOO_LARGE", {});
            return;
        }
        if (status == 401 || status == 403)
        {
            accept("AUTH_REQUIRED", {});
            return;
        }
        if (failed || status < 200 || status >= 300)
        {
            accept("SERVER_UNAVAILABLE", {});
            return;
        }
        QJsonParseError error;
        const auto doc = QJsonDocument::fromJson(*bytes, &error);
        const auto payload = doc.object().value("payload").toObject();
        if (error.error != QJsonParseError::NoError || !payload.value("list").isArray())
        {
            accept("INVALID_RESPONSE", {});
            return;
        }
        accept({}, payload.value("list").toArray());
    });
}
void MusicToolService::search(QObject *owner, QObject *operation, const MusicCommandRequest &r,
                              Completion done)
{
    const int limit = r.arguments.value("limit").toInt(20),
              offset = r.arguments.value("offset").toInt();
    const QString query = r.arguments.value("query").toString().trimmed();
    if (r.command == "search" && r.arguments.value("source") == "local")
    {
        if (!m_context.library || !m_context.library->isReady())
        {
            done("failed", "LIBRARY_UNAVAILABLE", {});
            return;
        }
        QString error;
        const auto tracks = m_context.library->tracks(LibraryView::Local, &error);
        if (!error.isEmpty())
        {
            done("failed", "DATABASE_ERROR", {});
            return;
        }
        QJsonArray results;
        int matched = 0;
        auto &s = session(owner);
        for (const auto &track : tracks)
        {
            if (!(track.title + ' ' + track.artist + ' ' + track.album)
                     .contains(query, Qt::CaseInsensitive))
                continue;
            if (matched++ < offset)
                continue;
            if (results.size() == limit)
                break;
            results.append(trackData(s, track));
        }
        done("succeeded", "OK",
             {{"tracks", results},
              {"hasMore", matched > offset + limit},
              {"nextOffset", offset + results.size()},
              {"source", "local"}});
        return;
    }
    QString path = "/media/search";
    QUrlQuery parameters;
    if (r.command == "tags.search")
        path = "/tags";
    else
    {
        parameters.addQueryItem("limit", QString::number(limit + 1));
        parameters.addQueryItem("offset", QString::number(offset));
        if (r.command == "tags.tracks")
        {
            const QString tag = session(owner).tags.value(r.arguments.value("tagRef").toString());
            if (tag.isEmpty())
            {
                done("failed", "UNKNOWN_REFERENCE", {});
                return;
            }
            path = "/tags/" + QString::fromLatin1(QUrl::toPercentEncoding(tag)) + "/music";
        }
        else
            parameters.addQueryItem("q", query);
    }
    const auto auth = identity();
    const QString key = contextKey();
    readServer(
        operation, path, parameters,
        [this, owner, r, done, auth, key, query, limit, offset](QString error, QJsonArray rows) {
            if (!error.isEmpty())
            {
                done("failed", error, {});
                return;
            }
            if (key != contextKey())
            {
                done("failed", "STALE_CONTEXT", {});
                return;
            }
            auto &s = session(owner);
            QJsonArray results;
            if (s.tracks.size() > 4000 || s.tags.size() > 4000)
            {
                done("failed", "SESSION_FULL", {});
                return;
            }
            if (r.command == "tags.search")
            {
                int matched = 0;
                for (const auto &row : rows)
                {
                    const auto item = row.toObject();
                    const QString title = item.value("title").toString();
                    if (!title.contains(query, Qt::CaseInsensitive))
                        continue;
                    if (matched++ < offset)
                        continue;
                    if (results.size() == limit)
                        break;
                    const QString tag = item.value("tag_key").toString();
                    if (tag.isEmpty() || tag.size() > 256)
                    {
                        done("failed", "INVALID_RESPONSE", {});
                        return;
                    }
                    results.append(QJsonObject{
                        {"tagRef", namedRef(s.tags, tag, "tag_")},
                        {"title", title.left(256)},
                        {"description", item.value("description").toString().left(1024)}});
                }
                done("succeeded", "OK",
                     {{"tags", results},
                      {"hasMore", matched > offset + limit},
                      {"nextOffset", offset + results.size()},
                      {"source", "server"}});
                return;
            }
            const auto cached = m_context.library ? m_context.library->tracks(LibraryView::Remote)
                                                  : QList<LibraryTrack>{};
            for (const auto &row : rows)
            {
                if (results.size() == limit)
                    break;
                const auto item = row.toObject();
                const QString id = item.value("music_id").toString();
                if (id.isEmpty() || id.size() > 256 || id == "." || id == "..")
                {
                    done("failed", "INVALID_RESPONSE", {});
                    return;
                }
                LibraryTrack track;
                track.assetId = "remote:" + auth.request.serverId + ":" + id;
                track.legacyId = id;
                for (const auto &candidate : cached)
                    if (candidate.requestContextId == auth.request.serverId &&
                        candidate.legacyId == id)
                    {
                        track = candidate;
                        break;
                    }
                track.title = item.value("title").toString().left(512);
                track.artist = item.value("artist").toString().left(512);
                track.album = item.value("album").toString().left(512);
                track.durationMs = item.value("duration_ms").toInteger();
                track.requestContextId = auth.request.serverId;
                track.sourceUrl = auth.baseUrl.resolved(
                    QUrl("/media/stream/" + QString::fromLatin1(QUrl::toPercentEncoding(id))));
                track.available = true;
                track.hasServerSource = true;
                results.append(trackData(s, track));
            }
            done("succeeded", "OK",
                 {{"tracks", results},
                  {"hasMore", rows.size() > limit},
                  {"nextOffset", offset + results.size()},
                  {"source", "server"}});
        });
}
void MusicToolService::selectTracks(QObject *owner, QObject *operation,
                                    const MusicCommandRequest &request, Completion done)
{
    const auto args = request.arguments;
    const auto kind = args.value("kind").toString();
    const auto same = [](const QString &a, const QString &b) {
        return a.trimmed()
                   .normalized(QString::NormalizationForm_C)
                   .compare(b.trimmed().normalized(QString::NormalizationForm_C),
                            Qt::CaseInsensitive) == 0;
    };
    const auto matches = [args, kind, same](const LibraryTrack &track) {
        if (kind == "tag")
            return true;
        if (!same(kind == "artist" ? track.artist : track.album, args.value("query").toString()))
            return false;
        return !args.contains("artist") || same(track.artist, args.value("artist").toString());
    };
    const auto publish = [this, owner, args, done](const QList<LibraryTrack> &tracks) {
        if (tracks.isEmpty())
        {
            done("failed", "EMPTY_SELECTION", {});
            return;
        }
        if (tracks.size() > 1000)
        {
            done("failed", "SELECTION_TOO_LARGE", {});
            return;
        }
        auto &s = session(owner);
        QString ref;
        for (auto it = s.selections.cbegin(); it != s.selections.cend(); ++it)
        {
            if (it->size() != tracks.size())
                continue;
            bool same = true;
            for (qsizetype i = 0; i < tracks.size(); ++i)
                if (it->at(i).assetId != tracks[i].assetId || it->at(i).title != tracks[i].title ||
                    it->at(i).artist != tracks[i].artist || it->at(i).album != tracks[i].album ||
                    it->at(i).sourceUrl != tracks[i].sourceUrl)
                {
                    same = false;
                    break;
                }
            if (same)
            {
                ref = it.key();
                break;
            }
        }
        if (ref.isEmpty())
        {
            while (s.selectionOrder.size() >= 8)
                s.selections.remove(s.selectionOrder.takeFirst());
            ref = QStringLiteral("selection_") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        s.selectionOrder.removeAll(ref);
        s.selections.insert(ref, tracks);
        s.selectionOrder.append(ref);
        QJsonArray preview;
        for (int i = 0; i < qMin(qsizetype(5), tracks.size()); ++i)
            preview.append(QJsonObject{{"title", tracks[i].title},
                                       {"artist", tracks[i].artist},
                                       {"album", tracks[i].album}});
        done("succeeded", "OK",
             {{"selectionRef", ref},
              {"count", tracks.size()},
              {"complete", true},
              {"criteria", args},
              {"preview", preview}});
    };
    if (args.value("source") == "local")
    {
        if (!m_context.library || !m_context.library->isReady())
        {
            done("failed", "LIBRARY_UNAVAILABLE", {});
            return;
        }
        QString error;
        const auto tracks = m_context.library->tracks(LibraryView::Local, &error);
        if (!error.isEmpty())
        {
            done("failed", "DATABASE_ERROR", {});
            return;
        }
        QList<LibraryTrack> selected;
        QSet<QString> assets;
        for (const auto &track : tracks)
            if (matches(track) && !assets.contains(track.assetId))
            {
                assets.insert(track.assetId);
                selected.append(track);
                if (selected.size() > 1000)
                    break;
            }
        publish(selected);
        return;
    }
    QString path = "/media/search";
    if (kind == "tag")
    {
        const auto tag = session(owner).tags.value(args.value("tagRef").toString());
        if (tag.isEmpty())
        {
            done("failed", "UNKNOWN_REFERENCE", {});
            return;
        }
        path = "/tags/" + QString::fromLatin1(QUrl::toPercentEncoding(tag)) + "/music";
    }
    const auto auth = identity();
    const auto key = contextKey();
    QHash<QString, LibraryTrack> cached;
    if (m_context.library)
        for (const auto &track : m_context.library->tracks(LibraryView::Remote))
            if (track.requestContextId == auth.request.serverId)
                cached.insert(track.legacyId, track);
    struct Selection
    {
        QList<LibraryTrack> tracks;
        QSet<QString> ids;
        int offset = 0;
    };
    const auto state = std::make_shared<Selection>();
    const auto step = std::make_shared<std::function<void()>>();
    const auto weak = std::weak_ptr<std::function<void()>>(step);
    *step = [this, operation, args, path, kind, auth, key, cached, matches, publish, done, state,
             weak] {
        if (contextKey() != key)
        {
            done("failed", "STALE_CONTEXT", {});
            return;
        }
        QUrlQuery query;
        query.addQueryItem("limit", "51");
        query.addQueryItem("offset", QString::number(state->offset));
        if (kind != "tag")
            query.addQueryItem("q", args.value("query").toString());
        readServer(
            operation, path, query,
            [this, operation, auth, key, cached, matches, publish, done, state,
             step = weak.lock()](QString error, QJsonArray rows) {
                if (!error.isEmpty())
                {
                    done("failed", error, {});
                    return;
                }
                if (contextKey() != key)
                {
                    done("failed", "STALE_CONTEXT", {});
                    return;
                }
                if (rows.size() > 51)
                {
                    done("failed", "INVALID_RESPONSE", {});
                    return;
                }
                for (int i = 0; i < qMin(qsizetype(50), rows.size()); ++i)
                {
                    const auto row = rows[i].toObject();
                    const auto id = row.value("music_id").toString();
                    if (id.isEmpty() || id.size() > 256 || id == "." || id == "..")
                    {
                        done("failed", "INVALID_RESPONSE", {});
                        return;
                    }
                    if (state->ids.contains(id))
                        continue;
                    state->ids.insert(id);
                    LibraryTrack track = cached.value(id);
                    if (track.assetId.isEmpty())
                        track.assetId = "remote:" + auth.request.serverId + ":" + id;
                    track.legacyId = id;
                    track.title = row.value("title").toString().left(512);
                    track.artist = row.value("artist").toString().left(512);
                    track.album = row.value("album").toString().left(512);
                    track.durationMs = row.value("duration_ms").toInteger();
                    track.requestContextId = auth.request.serverId;
                    track.sourceUrl = auth.baseUrl.resolved(
                        QUrl("/media/stream/" + QString::fromLatin1(QUrl::toPercentEncoding(id))));
                    track.hasServerSource = true;
                    track.available = true;
                    if (matches(track))
                        state->tracks.append(track);
                    if (state->tracks.size() > 1000)
                    {
                        done("failed", "SELECTION_TOO_LARGE", {});
                        return;
                    }
                }
                if (rows.size() <= 50)
                {
                    publish(state->tracks);
                    return;
                }
                state->offset += 50;
                // Bound even broad searches whose results mostly fail the exact field filter.
                if (state->offset >= 10000)
                {
                    done("failed", "SELECTION_TOO_LARGE", {});
                    return;
                }
                QTimer::singleShot(0, operation, [step] {
                    if (step)
                        (*step)();
                });
            });
    };
    (*step)();
}

void MusicToolService::playlist(QObject *owner, const MusicCommandRequest &r, Completion done)
{
    auto *library = m_context.library;
    if (!library || !library->isReady())
    {
        done("failed", "LIBRARY_UNAVAILABLE", {});
        return;
    }
    auto &s = session(owner);
    const auto auth = identity();
    QString error;
    MusicPlaylistCommands store(library->databasePath());
    const auto ids = store.visibleIds(auth.scope, auth.accountId, &error);
    if (!error.isEmpty())
    {
        done("failed", error, {});
        return;
    }
    const QString playlistId = s.playlists.value(r.arguments.value("playlistRef").toString());
    const int limit = r.arguments.value("limit").toInt(20),
              offset = r.arguments.value("offset").toInt();
    if (r.command == "playlist.list")
    {
        QJsonArray rows;
        QList<LibraryPlaylist> visible;
        const auto wanted = r.arguments.value("name").toString().trimmed();
        for (const auto &p : library->playlists(&error))
            if (ids.contains(p.playlistId)
                && (wanted.isEmpty() || !p.name.trimmed().compare(wanted, Qt::CaseInsensitive)))
                visible.append(p);
        for (int i = offset; i < qMin(visible.size(), qsizetype(offset + limit)); ++i)
        {
            const auto &p = visible[i];
            rows.append(QJsonObject{{"playlistRef", namedRef(s.playlists, p.playlistId, "pl_")},
                                    {"name", p.name.left(128)},
                                    {"description", p.description.left(1024)},
                                    {"revision", p.updatedAt}});
        }
        done(error.isEmpty() ? "succeeded" : "failed", error.isEmpty() ? "OK" : "DATABASE_ERROR",
             {{"playlists", rows},
              {"hasMore", visible.size() > offset + limit},
              {"nextOffset", offset + rows.size()}});
        return;
    }
    if (r.command != "playlist.create" && (playlistId.isEmpty() || !ids.contains(playlistId)))
    {
        done("failed", "UNKNOWN_REFERENCE", {});
        return;
    }
    if (r.command == "playlist.get")
    {
        const auto items = library->playlistItems(playlistId, &error);
        QJsonArray rows;
        for (int i = offset; i < qMin(items.size(), qsizetype(offset + limit)); ++i)
        {
            const auto &item = items[i];
            LibraryTrack track;
            track.assetId = item.assetId;
            track.entryId = item.entryId;
            track.title = item.title;
            track.artist = item.artist;
            track.album = item.album;
            track.sourceUrl = QUrl(item.sourceUrl);
            track.requestContextId = item.requestContextId;
            track.durationMs = item.durationMs;
            track.available = !track.sourceUrl.isEmpty();
            rows.append(trackData(s, track));
        }
        done(error.isEmpty() ? "succeeded" : "failed", error.isEmpty() ? "OK" : "DATABASE_ERROR",
             {{"tracks", rows},
              {"hasMore", items.size() > offset + limit},
              {"nextOffset", offset + rows.size()}});
        return;
    }
    if (library->isReadOnly())
    {
        done("failed", "READ_ONLY", {});
        return;
    }
    QJsonObject result;
    const bool selection = r.arguments.contains("selectionRef");
    QList<LibraryPlaylistItem> selectedItems;
    if (selection)
    {
        const auto selectionRef = r.arguments.value("selectionRef").toString();
        if (!s.selections.contains(selectionRef))
        {
            done("failed", "UNKNOWN_REFERENCE", {});
            return;
        }
        for (const auto &track : s.selections.value(selectionRef))
        {
            LibraryPlaylistItem item;
            item.assetId = track.assetId;
            item.entryId = track.entryId;
            item.title = track.title;
            item.artist = track.artist;
            item.album = track.album;
            item.sourceUrl = track.sourceUrl.toString();
            selectedItems.append(item);
        }
        if (selectedItems.isEmpty())
        {
            done("failed", "EMPTY_SELECTION", {});
            return;
        }
    }
    if (r.command == "playlist.create")
        result = store.create(
            auth.scope, auth.accountId, r.requestId, r.arguments.value("name").toString(),
            r.arguments.value("description").toString(QStringLiteral("")), &error, selectedItems);
    else if (r.command == "playlist.addselection")
        result =
            store.add(auth.scope, auth.accountId, r.requestId, playlistId, selectedItems, &error);
    else
    {
        QList<LibraryPlaylistItem> items;
        for (const auto &value : r.arguments.value("trackRefs").toArray())
        {
            if (!s.tracks.contains(value.toString()))
            {
                done("failed", "UNKNOWN_REFERENCE", {});
                return;
            }
            const auto t = s.tracks.value(value.toString());
            LibraryPlaylistItem item;
            item.assetId = t.assetId;
            item.entryId = t.entryId;
            item.title = t.title;
            item.artist = t.artist;
            item.album = t.album;
            item.sourceUrl = t.sourceUrl.toString();
            items.append(item);
        }
        result = store.add(auth.scope, auth.accountId, r.requestId, playlistId, items, &error);
        QJsonArray outcomes = result.value("items").toArray();
        const auto refs = r.arguments.value("trackRefs").toArray();
        for (int i = 0; i < outcomes.size(); ++i)
        {
            auto row = outcomes[i].toObject();
            row.insert("trackRef", refs[i]);
            outcomes[i] = row;
        }
        result.insert("items", outcomes);
    }
    if (!error.isEmpty())
    {
        done("failed", error, {});
        return;
    }
    result.insert("playlistRef",
                  namedRef(s.playlists, result.take("playlistId").toString(), "pl_"));
    bool partial = false;
    int added = 0, skipped = 0, failed = 0;
    QJsonArray failures;
    for (const auto &row : result.value("items").toArray())
    {
        const auto outcome = row.toObject().value("outcome").toString();
        if (outcome == "added")
            ++added;
        else if (outcome == "skipped")
            ++skipped;
        else if (outcome == "failed")
        {
            partial = true;
            ++failed;
            if (failures.size() < 10)
                failures.append(row);
        }
    }
    if (selection)
    {
        result.remove("items");
        result.insert("matched", selectedItems.size());
        result.insert("added", added);
        result.insert("skipped", skipped);
        result.insert("failed", failed);
        result.insert("failures", failures);
    }
    if (m_context.playlistsChanged)
        m_context.playlistsChanged();
    done(partial ? "partial" : "succeeded", partial ? "PARTIAL" : "OK", result);
}
void MusicToolService::transport(QObject *owner, QObject *operation, const MusicCommandRequest &r,
                                 Completion done)
{
    if (!m_context.playback || !m_context.control || !m_context.observePlayback)
    {
        done("failed", "PROVIDER_UNAVAILABLE", {});
        return;
    }
    if (r.expectedControlRevision != controlRevision())
    {
        done("superseded", "STALE_CONTEXT", {});
        return;
    }
    QVector<PlaybackQueueItem> queue;
    if (r.command == "library.play") {
        auto *library = m_context.library;
        if (!library || !library->isReady()) { done("failed", "LIBRARY_UNAVAILABLE", {}); return; }
        const auto view = r.arguments.value("view").toString();
        QString error;
        const auto tracks = library->tracks(view == "favorites" ? LibraryView::Favorites :
            view == "recent" ? LibraryView::Recent : LibraryView::Local, &error);
        if (!error.isEmpty()) { done("failed", "DATABASE_ERROR", {}); return; }
        int count = 0;
        for (const auto &song : tracks) {
            if (!song.available || song.sourceUrl.isEmpty() || !song.sourceUrl.isValid()) continue;
            if (view == "sample") {
                // Reservoir sampling keeps only one candidate, even for a large library.
                if (!QRandomGenerator::global()->bounded(++count)) queue = {queueItem(song)};
            } else {
                if (queue.size() >= 1000) { done("failed", "PLAYLIST_TOO_LARGE", {}); return; }
                queue.append(queueItem(song));
            }
        }
        if (queue.isEmpty()) { done("failed", "EMPTY_PLAYLIST", {}); return; }
    }
    else if (r.command == "play")
    {
        auto &s = session(owner);
        if (r.arguments.contains("selectionRef")) {
            const auto tracks = s.selections.value(r.arguments.value("selectionRef").toString());
            if (tracks.isEmpty()) { done("failed", "UNKNOWN_REFERENCE", {}); return; }
            for (const auto &track : tracks) {
                if (!playable(track)) { done("failed", "TRACK_UNAVAILABLE", {}); return; }
                queue.append(queueItem(track));
            }
        }
        else if (r.arguments.contains("trackRef"))
        {
            const QString ref = r.arguments.value("trackRef").toString();
            if (!s.tracks.contains(ref))
            {
                done("failed", "UNKNOWN_REFERENCE", {});
                return;
            }
            const auto track = s.tracks.value(ref);
            if (!playable(track))
            {
                done("failed", "TRACK_UNAVAILABLE", {});
                return;
            }
            queue.append(queueItem(track));
        }
        else
        {
            const QString id = s.playlists.value(r.arguments.value("playlistRef").toString());
            auto *library = m_context.library;
            const auto auth = identity();
            QString error;
            if (!library || id.isEmpty() ||
                !MusicPlaylistCommands(library->databasePath())
                     .visibleIds(auth.scope, auth.accountId, &error)
                     .contains(id))
            {
                done("failed", "UNKNOWN_REFERENCE", {});
                return;
            }
            const auto items = library->playlistItems(id, &error);
            if (items.size() > 1000)
            {
                done("failed", "PLAYLIST_TOO_LARGE", {});
                return;
            }
            for (const auto &item : items)
            {
                LibraryTrack track;
                track.assetId = item.assetId;
                track.entryId = item.entryId;
                track.title = item.title;
                track.artist = item.artist;
                track.album = item.album;
                track.sourceUrl = QUrl(item.sourceUrl);
                track.requestContextId = item.requestContextId;
                track.durationMs = item.durationMs;
                track.available = true;
                if (!playable(track))
                {
                    done("failed", "TRACK_UNAVAILABLE", {});
                    return;
                }
                queue.append(queueItem(track));
            }
            if (!error.isEmpty() || queue.isEmpty())
            {
                done("failed", "EMPTY_PLAYLIST", {});
                return;
            }
        }
    }
    else if (r.command == "queue.play") {
        if (!m_context.queue || !m_context.playIndex) {
            done("failed", "PROVIDER_UNAVAILABLE", {}); return;
        }
        if (r.arguments.value("number").toInt() > m_context.queue().items.size()) {
            done("failed", "QUEUE_OUT_OF_RANGE", {}); return;
        }
    }
    else if (!m_context.playback().hasCurrent)
    {
        done("failed", "NO_CURRENT_TRACK", {});
        return;
    }
    const int index = r.command == "queue.play" ? r.arguments.value("number").toInt() - 1 : -1;
    if (index >= 0) m_context.playIndex(index);
    else m_context.control(r.command == "library.play" ? QStringLiteral("play") : r.command, queue);
    operation->setProperty("submitted", true);
    const auto submitted = m_context.playback();
    const auto expected = submitted.controlRevision;
    const auto targetSession = submitted.sessionId;
    const auto target = r.command == "pause"  ? PlaybackStatus::Paused
                        : r.command == "stop" ? PlaybackStatus::Stopped
                                              : PlaybackStatus::Playing;
    const auto check = [this, done, expected, targetSession, target, index] {
        const auto now = m_context.playback();
        auto data = statusData();
        data.insert("submitted", true);
        if (now.controlRevision != expected || now.sessionId != targetSession)
        {
            done("superseded", "SUPERSEDED", data);
            return;
        }
        if (now.status == PlaybackStatus::Failed)
        {
            done("failed", "PLAYBACK_FAILED", data);
            return;
        }
        if (now.status == target && (index < 0 || (now.hasCurrent && index == now.currentIndex)))
            done("succeeded", target == PlaybackStatus::Playing ? "PLAYING" : "OK", data);
    };
    m_context.observePlayback(operation, check);
    check();
}

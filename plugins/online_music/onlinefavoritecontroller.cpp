#include "onlinefavoritecontroller.h"

#include "interface/IHostMediaActions.h"
#include "interface/IHttpClientManager.h"
#include "interface/IUserSessionService.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QStandardPaths>
#include <QUrl>

namespace
{
QJsonObject trackToJson(
    const HostMediaTrack& track)
{
    return QJsonObject{
        {QStringLiteral("music_id"), track.mediaId},
        {QStringLiteral("title"), track.title},
        {QStringLiteral("artist"), track.artist},
        {QStringLiteral("album"), track.album},
        {QStringLiteral("duration_ms"),
         QString::number(track.durationMs)},
        {QStringLiteral("stream_url"),
         track.streamUrl.toString(QUrl::FullyEncoded)},
        {QStringLiteral("download_url"),
         track.downloadUrl.toString(QUrl::FullyEncoded)},
        {QStringLiteral("cover_url"), track.coverUrl},
        {QStringLiteral("lyric_url"), track.lyricUrl},
        {QStringLiteral("quality"), track.quality},
        {QStringLiteral("file_size"), QString::number(track.fileSize)},
        {QStringLiteral("content_type"), track.contentType},
        {QStringLiteral("accepts_ranges"), track.acceptsRanges},
        {QStringLiteral("etag"), track.etag},
        {QStringLiteral("last_modified"), track.lastModified},
        {QStringLiteral("version_tag"), track.versionTag}};
}

HostMediaTrack trackFromJson(
    const QJsonObject& object)
{
    HostMediaTrack track;
    track.mediaId =
        object.value(QStringLiteral("music_id"))
            .toString();
    track.title =
        object.value(QStringLiteral("title"))
            .toString();
    track.artist =
        object.value(QStringLiteral("artist"))
            .toString();
    track.album =
        object.value(QStringLiteral("album"))
            .toString();
    track.durationMs =
        object.value(QStringLiteral("duration_ms"))
            .toVariant()
            .toLongLong();
    track.streamUrl = QUrl(
        object.value(QStringLiteral("stream_url"))
            .toString(
                object.value(QStringLiteral("music_url"))
                    .toString()));
    track.downloadUrl = QUrl(
        object.value(QStringLiteral("download_url"))
            .toString());
    track.coverUrl =
        object.value(QStringLiteral("cover_url"))
            .toString();
    track.lyricUrl =
        object.value(QStringLiteral("lyric_url"))
            .toString();
    track.quality =
        object.value(QStringLiteral("quality"))
            .toString();
    track.fileSize = object.value(QStringLiteral("file_size")).toVariant().toLongLong();
    track.contentType = object.value(QStringLiteral("content_type")).toString();
    track.acceptsRanges = object.value(QStringLiteral("accepts_ranges")).toBool();
    track.etag = object.value(QStringLiteral("etag")).toString();
    track.lastModified = object.value(QStringLiteral("last_modified")).toString();
    track.versionTag = object.value(QStringLiteral("version_tag")).toString();
    return track;
}
}

OnlineFavoriteController::OnlineFavoriteController(
    IHttpClientManager* http,
    IUserSessionService* session,
    IHostMediaActions* hostActions,
    QObject* parent)
    : QObject(parent)
    , m_http(http)
    , m_session(session)
    , m_hostActions(hostActions)
{
    loadPending();
}

QSet<QString>
OnlineFavoriteController::favoriteIds() const
{
    return m_favoriteIds;
}

void OnlineFavoriteController::loadRemote()
{
    const quint64 generation = ++m_generation;
    if (!m_http
        || !m_session
        || !m_session->isLoggedIn())
    {
        emit favoriteIdsChanged(m_favoriteIds);
        return;
    }

    QPointer<OnlineFavoriteController> guard(this);
    m_http->get(
        endpoint(QString()),
        QJsonObject{
            {QStringLiteral("limit"), 5000},
            {QStringLiteral("offset"), 0}},
        [guard, generation](QJsonObject response) {
        if (!guard
            || generation != guard->m_generation)
        {
            return;
        }
        if (!guard->m_http->lastResponseSuccess()
            || response.value(QStringLiteral("code"))
                       .toInt(0) != 0)
        {
            emit guard->synchronizationFailed(
                response.value(QStringLiteral("message"))
                    .toString(
                        guard->m_http->lastError()));
            return;
        }

        const QJsonArray list =
            response.value(QStringLiteral("payload"))
                .toObject()
                .value(QStringLiteral("list"))
                .toArray();
        QSet<QString> remoteIds;
        for (const QJsonValue& value : list)
        {
            HostMediaTrack track =
                trackFromJson(value.toObject());
            if (track.mediaId.isEmpty())
            {
                continue;
            }
            remoteIds.insert(track.mediaId);
            if (!guard->m_pending.contains(
                    track.mediaId))
            {
                guard->applyProjection(track, true);
            }
        }

        guard->m_favoriteIds = remoteIds;
        for (auto it = guard->m_pending.cbegin();
             it != guard->m_pending.cend();
             ++it)
        {
            if (it->liked)
            {
                guard->m_favoriteIds.insert(it.key());
            }
            else
            {
                guard->m_favoriteIds.remove(it.key());
            }
        }
        emit guard->favoriteIdsChanged(
            guard->m_favoriteIds);
        guard->retryPending();
    });
}

void OnlineFavoriteController::setFavorite(
    const HostMediaTrack& track,
    bool liked)
{
    if (track.mediaId.trimmed().isEmpty())
    {
        return;
    }
    PendingMutation mutation{track, liked};
    m_pending.insert(track.mediaId, mutation);
    if (liked)
    {
        m_favoriteIds.insert(track.mediaId);
    }
    else
    {
        m_favoriteIds.remove(track.mediaId);
    }
    applyProjection(track, liked);
    savePending();
    emit favoriteIdsChanged(m_favoriteIds);

    if (m_session && m_session->isLoggedIn())
    {
        submit(mutation);
    }
}

void OnlineFavoriteController::retryPending()
{
    if (!m_session || !m_session->isLoggedIn())
    {
        return;
    }
    const QList<PendingMutation> pending =
        m_pending.values();
    for (const PendingMutation& mutation : pending)
    {
        submit(mutation);
    }
}

void OnlineFavoriteController::invalidate()
{
    ++m_generation;
}

QString OnlineFavoriteController::endpoint(
    const QString& suffix) const
{
    QUrl base(m_http ? m_http->serverUrl() : QString());
    QString path = base.path();
    const int mediaSegment =
        path.lastIndexOf(QStringLiteral("/media"));
    if (mediaSegment >= 0
        && mediaSegment + 6 == path.size())
    {
        path.truncate(mediaSegment);
    }
    if (!path.endsWith(QLatin1Char('/')))
    {
        path.append(QLatin1Char('/'));
    }
    path.append(QStringLiteral("favorites"));
    if (!suffix.trimmed().isEmpty())
    {
        path.append(QLatin1Char('/'));
        path.append(suffix);
    }
    base.setPath(path);
    base.setQuery(QString());
    base.setFragment(QString());
    return base.toString();
}

QJsonObject OnlineFavoriteController::trackPayload(
    const PendingMutation& mutation) const
{
    QJsonObject payload =
        trackToJson(mutation.track);
    payload.insert(
        QStringLiteral("liked"),
        mutation.liked);
    payload.insert(
        QStringLiteral("scope"),
        QStringLiteral("favorite"));
    return payload;
}

void OnlineFavoriteController::submit(
    const PendingMutation& mutation)
{
    if (!m_http
        || !m_session
        || !m_session->isLoggedIn())
    {
        return;
    }

    const QString mediaId =
        mutation.track.mediaId;
    const quint64 generation = m_generation;
    QPointer<OnlineFavoriteController> guard(this);
    m_http->post(
        endpoint(QStringLiteral("mutate")),
        trackPayload(mutation),
        [guard, mediaId, mutation, generation](
            QJsonObject response) {
        if (!guard
            || generation != guard->m_generation)
        {
            return;
        }
        const auto current =
            guard->m_pending.constFind(mediaId);
        if (current == guard->m_pending.cend()
            || current->liked != mutation.liked)
        {
            return;
        }
        const bool success =
            guard->m_http->lastResponseSuccess()
            && response.value(QStringLiteral("code"))
                       .toInt(0) == 0;
        if (success)
        {
            guard->m_pending.remove(mediaId);
            guard->savePending();
            return;
        }

        if (guard->m_http->lastStatusCode() == 401)
        {
            guard->m_pending.remove(mediaId);
            const bool rolledBack = !mutation.liked;
            if (rolledBack)
            {
                guard->m_favoriteIds.insert(mediaId);
            }
            else
            {
                guard->m_favoriteIds.remove(mediaId);
            }
            guard->applyProjection(
                mutation.track,
                rolledBack);
            guard->savePending();
            emit guard->favoriteIdsChanged(
                guard->m_favoriteIds);
        }
        emit guard->synchronizationFailed(
            response.value(QStringLiteral("message"))
                .toString(
                    guard->m_http->lastError()));
    });
}

void OnlineFavoriteController::applyProjection(
    const HostMediaTrack& track,
    bool liked)
{
    if (m_hostActions)
    {
        m_hostActions->setFavoriteProjection(
            track,
            liked);
    }
}

void OnlineFavoriteController::loadPending()
{
    QFile file(pendingFilePath());
    if (!file.open(QIODevice::ReadOnly))
    {
        return;
    }
    const QJsonArray array =
        QJsonDocument::fromJson(file.readAll())
            .array();
    for (const QJsonValue& value : array)
    {
        const QJsonObject object =
            value.toObject();
        PendingMutation mutation;
        mutation.track = trackFromJson(object);
        mutation.liked =
            object.value(QStringLiteral("liked"))
                .toBool();
        if (!mutation.track.mediaId.isEmpty())
        {
            m_pending.insert(
                mutation.track.mediaId,
                mutation);
            if (mutation.liked)
            {
                m_favoriteIds.insert(
                    mutation.track.mediaId);
            }
        }
    }
}

void OnlineFavoriteController::savePending() const
{
    QJsonArray array;
    for (const PendingMutation& mutation :
         m_pending)
    {
        QJsonObject object =
            trackToJson(mutation.track);
        object.insert(
            QStringLiteral("liked"),
            mutation.liked);
        array.append(object);
    }

    const QString path = pendingFilePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (file.open(QIODevice::WriteOnly
                  | QIODevice::Truncate))
    {
        file.write(
            QJsonDocument(array)
                .toJson(QJsonDocument::Compact));
    }
}

QString
OnlineFavoriteController::pendingFilePath() const
{
    return QDir(
        QStandardPaths::writableLocation(
            QStandardPaths::AppDataLocation))
        .filePath(
            QStringLiteral(
                "online-favorite-pending.json"));
}

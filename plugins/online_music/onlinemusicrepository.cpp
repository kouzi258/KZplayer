#include "onlinemusicrepository.h"

#include "interface/IHttpClientManager.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QUrl>

OnlineMusicRepository::OnlineMusicRepository(
    IHttpClientManager* http,
    QObject* parent)
    : QObject(parent)
    , m_http(http)
{
}

quint64 OnlineMusicRepository::loadList(
    int limit,
    int offset)
{
    const quint64 generation = ++m_generation;
    if (!m_http)
    {
        emit requestFailed(
            generation,
            tr("网络接口不可用"));
        return generation;
    }

    QPointer<OnlineMusicRepository> guard(this);
    m_http->get(
        endpoint(QStringLiteral("list")),
        QJsonObject{
            {QStringLiteral("limit"), limit},
            {QStringLiteral("offset"), offset}},
        [guard, generation](QJsonObject response) {
        if (guard)
        {
            guard->handleResponse(
                generation,
                response);
        }
    });
    return generation;
}

quint64 OnlineMusicRepository::search(
    const QString& keyword,
    int limit,
    int offset)
{
    const quint64 generation = ++m_generation;
    if (!m_http)
    {
        emit requestFailed(
            generation,
            tr("网络接口不可用"));
        return generation;
    }

    const QString trimmed = keyword.trimmed();
    if (trimmed.isEmpty())
    {
        emit tracksReady(generation, {});
        return generation;
    }

    QPointer<OnlineMusicRepository> guard(this);
    m_http->get(
        endpoint(QStringLiteral("search")),
        QJsonObject{
            {QStringLiteral("keyword"), trimmed},
            {QStringLiteral("q"), trimmed},
            {QStringLiteral("limit"), limit},
            {QStringLiteral("offset"), offset}},
        [guard, generation](QJsonObject response) {
        if (guard)
        {
            guard->handleResponse(
                generation,
                response);
        }
    });
    return generation;
}

void OnlineMusicRepository::invalidate()
{
    ++m_generation;
}

QString OnlineMusicRepository::endpoint(
    const QString& suffix) const
{
    QUrl base(m_http ? m_http->serverUrl() : QString());
    QString path = base.path();
    if (!path.endsWith(QLatin1Char('/')))
    {
        path.append(QLatin1Char('/'));
    }
    path.append(suffix);
    base.setPath(path);
    base.setQuery(QString());
    base.setFragment(QString());
    return base.toString();
}

QList<HostMediaTrack>
OnlineMusicRepository::parseTracks(
    const QJsonObject& response) const
{
    QJsonArray array;
    const QJsonObject payload =
        response.value(QStringLiteral("payload"))
            .toObject();
    const QStringList keys = {
        QStringLiteral("list"),
        QStringLiteral("items"),
        QStringLiteral("results")};
    for (const QString& key : keys)
    {
        array = payload.value(key).toArray();
        if (!array.isEmpty())
        {
            break;
        }
        array = response.value(key).toArray();
        if (!array.isEmpty())
        {
            break;
        }
    }

    QList<HostMediaTrack> tracks;
    tracks.reserve(array.size());
    for (const QJsonValue& value : array)
    {
        const HostMediaTrack track =
            parseTrack(value.toObject());
        if (track.isPlayable())
        {
            tracks.append(track);
        }
    }
    return tracks;
}

HostMediaTrack OnlineMusicRepository::parseTrack(
    const QJsonObject& object) const
{
    HostMediaTrack track;
    track.mediaId =
        object.value(QStringLiteral("music_id"))
            .toVariant()
            .toString()
            .trimmed();
    if (track.mediaId.isEmpty())
    {
        track.mediaId =
            object.value(QStringLiteral("id"))
                .toVariant()
                .toString()
                .trimmed();
    }
    track.title =
        object.value(QStringLiteral("title"))
            .toString(
                object.value(QStringLiteral("name"))
                    .toString());
    track.artist =
        object.value(QStringLiteral("artist"))
            .toString(
                object.value(QStringLiteral("singer"))
                    .toString());
    track.album =
        object.value(QStringLiteral("album"))
            .toString();
    track.durationMs =
        object.value(QStringLiteral("duration_ms"))
            .toVariant()
            .toLongLong();
    if (track.durationMs <= 0)
    {
        const qint64 duration =
            object.value(QStringLiteral("duration"))
                .toVariant()
                .toLongLong();
        track.durationMs =
            duration > 0 && duration < 100000
                ? duration * 1000
                : duration;
    }

    const QString stream =
        object.value(QStringLiteral("stream_url"))
            .toString(
                object.value(QStringLiteral("music_url"))
                    .toString());
    track.streamUrl = absoluteMediaUrl(stream);
    track.downloadUrl = absoluteMediaUrl(
        object.value(QStringLiteral("download_url"))
            .toString());
    if (track.downloadUrl.isEmpty()
        && !track.mediaId.isEmpty())
    {
        track.downloadUrl = absoluteMediaUrl(
            QStringLiteral("download/%1")
                .arg(track.mediaId));
    }
    track.coverUrl = absoluteMediaUrl(
        object.value(QStringLiteral("cover_url"))
            .toString()).toString();
    track.lyricUrl = absoluteMediaUrl(
        object.value(QStringLiteral("lyric_url"))
            .toString()).toString();
    track.quality =
        object.value(QStringLiteral("quality"))
            .toString();
    track.fileSize = object.value(QStringLiteral("file_size")).toVariant().toLongLong();
    track.contentType = object.value(QStringLiteral("content_type")).toString();
    track.acceptsRanges = object.value(QStringLiteral("accepts_ranges")).toBool(
        object.value(QStringLiteral("range_supported")).toBool(false));
    track.etag = object.value(QStringLiteral("etag")).toString();
    track.lastModified = object.value(QStringLiteral("last_modified")).toString();
    track.versionTag = object.value(QStringLiteral("version_tag")).toString();
    if (track.versionTag.isEmpty() && !track.etag.isEmpty())
    {
        track.versionTag = QStringLiteral("etag:") + track.etag;
    }
    if (track.versionTag.isEmpty() && !track.lastModified.isEmpty() && track.fileSize > 0)
    {
        track.versionTag = QStringLiteral("modified:%1:%2")
            .arg(track.lastModified).arg(track.fileSize);
    }

    if (track.mediaId.isEmpty()
        && !track.streamUrl.isEmpty())
    {
        track.mediaId =
            QStringLiteral("online_%1")
                .arg(QString::fromLatin1(
                    QCryptographicHash::hash(
                        track.streamUrl
                            .toString(QUrl::FullyEncoded)
                            .toUtf8(),
                        QCryptographicHash::Sha1)
                        .toHex()));
    }
    return track;
}

QUrl OnlineMusicRepository::absoluteMediaUrl(
    const QString& value) const
{
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty())
    {
        return {};
    }
    QUrl url(trimmed);
    if (!url.isRelative()
        && !url.host().isEmpty())
    {
        return url;
    }

    QUrl base(m_http ? m_http->serverUrl() : QString());
    QString basePath = base.path();
    if (!basePath.endsWith(QLatin1Char('/')))
    {
        basePath.append(QLatin1Char('/'));
    }
    base.setPath(basePath);
    return base.resolved(url);
}

void OnlineMusicRepository::handleResponse(
    quint64 generation,
    const QJsonObject& response)
{
    if (generation != m_generation)
    {
        return;
    }
    if (!m_http
        || !m_http->lastResponseSuccess()
        || response.isEmpty())
    {
        emit requestFailed(
            generation,
            m_http
                ? m_http->lastError()
                : tr("网络接口不可用"));
        return;
    }
    if (response.value(QStringLiteral("code"))
            .toInt(0) != 0)
    {
        emit requestFailed(
            generation,
            response.value(QStringLiteral("message"))
                .toString(tr("服务器请求失败")));
        return;
    }
    emit tracksReady(
        generation,
        parseTracks(response));
}

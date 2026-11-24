#include "mediasourceresolver.h"

#include "interface/ILanConnectionService.h"
#include "lan_connection/ilanrepresentationclient.h"
#include "lan_connection/lanrepresentationclient.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QThreadPool>

namespace
{
QUrl normalizedPublicUrl(const QUrl& source)
{
    QUrl normalized = source;
    normalized.setQuery(QString());
    normalized.setFragment(QString());
    return normalized;
}

QString mediaIdForItem(const PlaybackQueueItem& item)
{
    if (!item.musicId.trimmed().isEmpty())
    {
        return item.musicId.trimmed();
    }

    return QStringLiteral("media_")
           + QString::fromLatin1(
               QCryptographicHash::hash(
                   normalizedPublicUrl(item.url)
                       .toString(QUrl::FullyEncoded)
                       .toUtf8(),
                   QCryptographicHash::Sha256)
                   .toHex());
}

PlayableMedia baseMedia(const PlaybackQueueItem& item)
{
    PlayableMedia media;
    media.mediaId = mediaIdForItem(item);
    media.playbackUrl = item.url;
    media.title = item.title;
    media.artist = item.artist;
    media.album = item.album;
    media.durationMs = item.durationMs;
    media.coverUrl = item.coverUrl;
    media.lyricUrl = item.lyricUrl;
    media.qualityProfile = item.quality;
    return media;
}

QString contentTypeForSuffix(const QString& suffix)
{
    const QString normalized = suffix.toLower();
    if (normalized == QStringLiteral("mp3"))
    {
        return QStringLiteral("audio/mpeg");
    }
    if (normalized == QStringLiteral("flac"))
    {
        return QStringLiteral("audio/flac");
    }
    if (normalized == QStringLiteral("wav"))
    {
        return QStringLiteral("audio/wav");
    }
    if (normalized == QStringLiteral("m4a"))
    {
        return QStringLiteral("audio/mp4");
    }
    if (normalized == QStringLiteral("ogg"))
    {
        return QStringLiteral("audio/ogg");
    }
    if (normalized == QStringLiteral("aac"))
    {
        return QStringLiteral("audio/aac");
    }
    return QStringLiteral("application/octet-stream");
}

struct ResolveResult
{
    PlayableMedia media;
    MediaResolveError error;
    bool succeeded = false;
};

ResolveResult resolveLocalItem(
    const PlaybackQueueItem& item)
{
    ResolveResult result;
    result.media = baseMedia(item);

    const QFileInfo info(item.url.toLocalFile());
    if (!info.exists() || !info.isFile())
    {
        result.error.code = MediaResolveErrorCode::FileNotFound;
        result.error.message =
            QStringLiteral("本地媒体文件不存在：%1")
                .arg(QDir::toNativeSeparators(
                    info.absoluteFilePath()));
        return result;
    }

    result.media.sourceKind = MediaSourceKind::Local;
    result.media.playbackUrl =
        QUrl::fromLocalFile(info.absoluteFilePath());
    result.media.fileSize = info.size();
    result.media.container = info.suffix().toLower();
    result.media.contentType =
        contentTypeForSuffix(result.media.container);
    result.media.lastModified =
        info.lastModified().toUTC().toString(Qt::RFC2822Date);
    result.media.versionTag =
        QStringLiteral("local:%1:%2")
            .arg(info.lastModified().toMSecsSinceEpoch())
            .arg(info.size());
    if (result.media.title.trimmed().isEmpty())
    {
        result.media.title = info.completeBaseName();
    }
    result.succeeded = result.media.isValid();
    return result;
}

QString httpVersionTag(
    const HttpMediaDescription& description,
    const QUrl& fallbackUrl)
{
    const QString etag = description.etag.trimmed();
    const bool strongEtag =
        etag.size() >= 2
        && etag.startsWith(QLatin1Char('"'))
        && etag.endsWith(QLatin1Char('"'))
        && !etag.startsWith(
            QStringLiteral("W/"),
            Qt::CaseInsensitive);
    if (strongEtag)
    {
        return QStringLiteral("etag:")
               + etag;
    }
    if (!description.lastModified.trimmed().isEmpty()
        && description.fileSize >= 0)
    {
        return QStringLiteral("modified:%1:%2")
            .arg(description.lastModified.trimmed())
            .arg(description.fileSize);
    }

    const QUrl publicUrl =
        normalizedPublicUrl(
            description.finalUrl.isValid()
                ? description.finalUrl
                : fallbackUrl);
    return QStringLiteral("url:")
           + QString::fromLatin1(
               QCryptographicHash::hash(
                   publicUrl.toString(QUrl::FullyEncoded)
                       .toUtf8(),
                   QCryptographicHash::Sha256)
                   .toHex());
}

MediaResolveErrorCode resolverCode(
    HttpProbeErrorCode code)
{
    switch (code)
    {
    case HttpProbeErrorCode::InvalidUrl:
        return MediaResolveErrorCode::InvalidSource;
    case HttpProbeErrorCode::AuthenticationRequired:
        return MediaResolveErrorCode::AuthenticationRequired;
    case HttpProbeErrorCode::TransportUnavailable:
        return MediaResolveErrorCode::NetworkUnavailable;
    case HttpProbeErrorCode::HttpClientFailure:
        return MediaResolveErrorCode::HttpClientFailure;
    case HttpProbeErrorCode::ServerFailure:
        return MediaResolveErrorCode::ServerFailure;
    case HttpProbeErrorCode::Cancelled:
        return MediaResolveErrorCode::Cancelled;
    case HttpProbeErrorCode::NetworkFailure:
    case HttpProbeErrorCode::RedirectFailure:
    default:
        return MediaResolveErrorCode::NetworkFailure;
    }
}
}

DefaultMediaSourceResolver::DefaultMediaSourceResolver(
    QObject* parent)
    : DefaultMediaSourceResolver(
          new QtHttpMediaProbe(),
          new LanRepresentationClient(),
          parent)
{
    m_httpProbe->setParent(this);
    m_representationClient->setParent(this);
}

DefaultMediaSourceResolver::DefaultMediaSourceResolver(
    IHttpMediaProbe* httpProbe,
    QObject* parent)
    : DefaultMediaSourceResolver(
          httpProbe,
          new LanRepresentationClient(),
          parent)
{
    m_representationClient->setParent(this);
}

DefaultMediaSourceResolver::DefaultMediaSourceResolver(
    IHttpMediaProbe* httpProbe,
    ILanRepresentationClient* representationClient,
    QObject* parent)
    : IMediaSourceResolver(parent)
    , m_httpProbe(httpProbe)
    , m_representationClient(representationClient)
{
    Q_ASSERT(m_httpProbe);
    Q_ASSERT(m_representationClient);
    qRegisterMetaType<HttpMediaDescription>();
    qRegisterMetaType<HttpProbeError>();

    connect(m_httpProbe,
            &IHttpMediaProbe::probeSucceeded,
            this,
            &DefaultMediaSourceResolver::
                onHttpProbeSucceeded);
    connect(m_httpProbe,
            &IHttpMediaProbe::probeFailed,
            this,
            &DefaultMediaSourceResolver::
                onHttpProbeFailed);
    connect(m_representationClient,
            &ILanRepresentationClient::selected,
            this,
            &DefaultMediaSourceResolver::onRepresentationSelected);
    connect(m_representationClient,
            &ILanRepresentationClient::failed,
            this,
            &DefaultMediaSourceResolver::onRepresentationFailed);
}

DefaultMediaSourceResolver::~DefaultMediaSourceResolver() =
    default;

void DefaultMediaSourceResolver::setLanConnectionService(
    ILanConnectionService* service)
{
    m_lanConnections = service;
}

void DefaultMediaSourceResolver::resolve(
    quint64 sessionId,
    const PlaybackQueueItem& item)
{
    if (!item.url.isValid() || item.url.isEmpty())
    {
        emit resolveFailed(
            sessionId,
            MediaResolveError{
                MediaResolveErrorCode::InvalidSource,
                QStringLiteral("媒体地址为空或无效。"),
                true});
        return;
    }

    if (item.url.isLocalFile())
    {
        const QPointer<DefaultMediaSourceResolver> guard(this);
        QThreadPool::globalInstance()->start(
            [guard, sessionId, item]() {
                const ResolveResult result =
                    resolveLocalItem(item);
                if (!guard)
                {
                    return;
                }

                QMetaObject::invokeMethod(
                    guard.data(),
                    [guard, sessionId, result]() {
                        if (!guard)
                        {
                            return;
                        }
                        if (result.succeeded)
                        {
                            emit guard->mediaResolved(
                                sessionId,
                                result.media);
                        }
                        else
                        {
                            emit guard->resolveFailed(
                                sessionId,
                                result.error);
                        }
                    },
                    Qt::QueuedConnection);
            });
        return;
    }

    const QString scheme = item.url.scheme().toLower();
    if (scheme != QStringLiteral("http")
        && scheme != QStringLiteral("https"))
    {
        emit resolveFailed(
            sessionId,
            MediaResolveError{
                MediaResolveErrorCode::UnsupportedSource,
                QStringLiteral("暂不支持该媒体协议：%1")
                    .arg(scheme),
                true});
        return;
    }

    LanRequestContext requestContext;
    if (!item.requestContextId.trimmed().isEmpty())
    {
        if (!m_lanConnections)
        {
            emit resolveFailed(
                sessionId,
                MediaResolveError{
                    MediaResolveErrorCode::AuthenticationRequired,
                    QStringLiteral("局域网连接服务不可用。"),
                    false});
            return;
        }
        requestContext = m_lanConnections->requestContext(
            item.requestContextId.trimmed());
        if (!requestContext.isValid())
        {
            emit resolveFailed(
                sessionId,
                MediaResolveError{
                    MediaResolveErrorCode::AuthenticationRequired,
                    QStringLiteral("局域网设备凭据已失效或服务器离线。"),
                    false});
            return;
        }
    }

    m_requestContexts.insert(sessionId, requestContext);
    const QString requested =
        item.requestedQualityProfile.trimmed().toLower();
    if (requestContext.isValid()
        && (requested == QStringLiteral("high")
            || requested == QStringLiteral("data-saver")
            || requested == QStringLiteral("auto")))
    {
        PlaybackQueueItem request = item;
        request.requestedQualityProfile = requested;
        m_representationItems.insert(sessionId, request);
        m_representationClient->prepare(
            sessionId,
            request,
            requestContext);
        return;
    }

    m_httpItems.insert(sessionId, item);
    m_httpProbe->probe(
        sessionId,
        HttpProbeRequest{item.url, requestContext});
}

void DefaultMediaSourceResolver::cancelBefore(
    quint64 sessionId)
{
    m_httpProbe->cancelBefore(sessionId);
    m_representationClient->cancelBefore(sessionId);
    QMutableHashIterator<
        quint64,
        PlaybackQueueItem> iterator(m_httpItems);
    while (iterator.hasNext())
    {
        iterator.next();
        if (iterator.key() < sessionId)
        {
            m_requestContexts.remove(iterator.key());
            iterator.remove();
        }
    }
    QMutableHashIterator<quint64, PlaybackQueueItem>
        representationIterator(m_representationItems);
    while (representationIterator.hasNext())
    {
        representationIterator.next();
        if (representationIterator.key() < sessionId)
        {
            m_requestContexts.remove(representationIterator.key());
            representationIterator.remove();
        }
    }
}

void DefaultMediaSourceResolver::onRepresentationSelected(
    quint64 sessionId,
    const QUrl& url,
    const QString& actualProfile,
    const QString& message)
{
    auto iterator = m_representationItems.find(sessionId);
    if (iterator == m_representationItems.end())
    {
        return;
    }
    PlaybackQueueItem item = iterator.value();
    m_representationItems.erase(iterator);
    const QString requested = item.requestedQualityProfile;
    item.url = url;
    item.quality = actualProfile;
    m_httpItems.insert(sessionId, item);
    if (!requested.isEmpty()
        && requested != QStringLiteral("auto")
        && requested.compare(actualProfile, Qt::CaseInsensitive) != 0)
    {
        emit qualityFallback(
            sessionId,
            requested,
            actualProfile,
            message.isEmpty()
                ? tr("所选音质尚未就绪，正在播放原始文件")
                : message);
    }
    m_httpProbe->probe(
        sessionId,
        HttpProbeRequest{
            item.url,
            m_requestContexts.value(sessionId)});
}

void DefaultMediaSourceResolver::onRepresentationFailed(
    quint64 sessionId,
    const QString& message)
{
    auto iterator = m_representationItems.find(sessionId);
    if (iterator == m_representationItems.end())
    {
        return;
    }
    const PlaybackQueueItem item = iterator.value();
    m_representationItems.erase(iterator);
    if (item.requestedQualityProfile == QStringLiteral("auto"))
    {
        m_requestContexts.remove(sessionId);
        emit resolveFailed(sessionId, MediaResolveError{
            MediaResolveErrorCode::ServerFailure, message, false});
        return;
    }
    m_httpItems.insert(sessionId, item);
    emit qualityFallback(
        sessionId,
        item.requestedQualityProfile,
        item.quality,
        message.isEmpty()
            ? tr("音质协商失败，正在播放原始文件")
            : message);
    m_httpProbe->probe(
        sessionId,
        HttpProbeRequest{
            item.url,
            m_requestContexts.value(sessionId)});
}

void DefaultMediaSourceResolver::onHttpProbeSucceeded(
    quint64 sessionId,
    const HttpMediaDescription& description)
{
    const auto iterator = m_httpItems.find(sessionId);
    if (iterator == m_httpItems.end())
    {
        return;
    }

    const PlaybackQueueItem item = iterator.value();
    m_httpItems.erase(iterator);
    const LanRequestContext requestContext =
        m_requestContexts.take(sessionId);
    PlayableMedia media = baseMedia(item);
    media.sourceKind = MediaSourceKind::Http;
    media.playbackUrl =
        description.finalUrl.isValid()
            ? description.finalUrl
            : item.url;
    media.container =
        QFileInfo(media.playbackUrl.path())
            .suffix()
            .toLower();
    media.contentType = description.contentType;
    media.fileSize = description.fileSize;
    media.acceptsRanges = description.acceptsRanges;
    media.etag = description.etag;
    media.lastModified = description.lastModified;
    media.versionTag =
        httpVersionTag(description, item.url);
    media.requestContext = requestContext;

    if (!media.isValid())
    {
        emit resolveFailed(
            sessionId,
            MediaResolveError{
                MediaResolveErrorCode::InvalidSource,
                QStringLiteral("无法生成可播放媒体描述。"),
                true});
        return;
    }

    emit mediaResolved(sessionId, media);
}

void DefaultMediaSourceResolver::onHttpProbeFailed(
    quint64 sessionId,
    const HttpProbeError& error)
{
    if (m_httpItems.remove(sessionId) == 0)
    {
        return;
    }
    m_requestContexts.remove(sessionId);
    if (error.code == HttpProbeErrorCode::Cancelled)
    {
        return;
    }

    emit resolveFailed(
        sessionId,
        MediaResolveError{
            resolverCode(error.code),
            error.message.isEmpty()
                ? QStringLiteral("网络媒体探测失败。")
                : error.message,
            error.recoverable});
}

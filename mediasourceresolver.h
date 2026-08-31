#ifndef MEDIASOURCERESOLVER_H
#define MEDIASOURCERESOLVER_H

#include "httpmediaprobe.h"
#include "playablemedia.h"
#include "playbackqueue.h"

#include <QHash>
#include <QMetaType>
#include <QObject>
#include <QString>

class ILanConnectionService;
class ILanRepresentationClient;

enum class MediaResolveErrorCode
{
    InvalidSource,
    FileNotFound,
    UnsupportedSource,
    NetworkFailure,
    NetworkUnavailable,
    HttpClientFailure,
    AuthenticationRequired,
    ServerFailure,
    Cancelled
};

struct MediaResolveError
{
    MediaResolveErrorCode code = MediaResolveErrorCode::InvalidSource;
    QString message;
    bool recoverable = true;
};

Q_DECLARE_METATYPE(MediaResolveError)

class IMediaSourceResolver : public QObject
{
    Q_OBJECT

public:
    explicit IMediaSourceResolver(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    ~IMediaSourceResolver() override = default;

    virtual void resolve(quint64 sessionId,
                         const PlaybackQueueItem& item) = 0;
    virtual void cancelBefore(quint64 sessionId) = 0;

signals:
    void mediaResolved(quint64 sessionId,
                       const PlayableMedia& media);
    void resolveFailed(quint64 sessionId,
                       const MediaResolveError& error);
};

class DefaultMediaSourceResolver final : public IMediaSourceResolver
{
    Q_OBJECT

public:
    explicit DefaultMediaSourceResolver(
        QObject* parent = nullptr);
    DefaultMediaSourceResolver(
        IHttpMediaProbe* httpProbe,
        QObject* parent = nullptr);
    DefaultMediaSourceResolver(
        IHttpMediaProbe* httpProbe,
        ILanRepresentationClient* representationClient,
        QObject* parent = nullptr);
    ~DefaultMediaSourceResolver() override;

    void setLanConnectionService(
        ILanConnectionService* service);

    void resolve(quint64 sessionId,
                 const PlaybackQueueItem& item) override;
    void cancelBefore(quint64 sessionId) override;

signals:
    void qualityFallback(quint64 sessionId,
                         const QString& requestedProfile,
                         const QString& actualProfile,
                         const QString& message);

private slots:
    void onHttpProbeSucceeded(
        quint64 sessionId,
        const HttpMediaDescription& description);
    void onHttpProbeFailed(
        quint64 sessionId,
        const HttpProbeError& error);
    void onRepresentationSelected(
        quint64 sessionId,
        const QUrl& url,
        const QString& actualProfile,
        const QString& message);
    void onRepresentationFailed(
        quint64 sessionId,
        const QString& message);

private:
    IHttpMediaProbe* m_httpProbe;
    ILanRepresentationClient* m_representationClient;
    ILanConnectionService* m_lanConnections = nullptr;
    QHash<quint64, PlaybackQueueItem> m_httpItems;
    QHash<quint64, PlaybackQueueItem> m_representationItems;
    QHash<quint64, LanRequestContext> m_requestContexts;
};

#endif // MEDIASOURCERESOLVER_H

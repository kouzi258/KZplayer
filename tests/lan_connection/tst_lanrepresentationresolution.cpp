#include "interface/ILanConnectionService.h"
#include "lan_connection/ilanrepresentationclient.h"
#include "mediasourceresolver.h"

#include <QSignalSpy>
#include <QtTest>

class FakeProbe final : public IHttpMediaProbe
{
    Q_OBJECT
public:
    HttpProbeRequest lastRequest;
    void probe(quint64 sessionId, const HttpProbeRequest& request) override
    {
        lastRequest = request;
        emit probeSucceeded(sessionId,
                            HttpMediaDescription{
                                request.url,
                                QStringLiteral("audio/mp4"),
                                42,
                                true,
                                QStringLiteral("\"aac-v1\""),
                                {},
                                false});
    }
    void cancelBefore(quint64) override {}
};

class FakeRepresentationClient final : public ILanRepresentationClient
{
    Q_OBJECT
public:
    void prepare(quint64 sessionId,
                 const PlaybackQueueItem&,
                 const LanRequestContext&) override
    {
        emit selected(sessionId,
                      QUrl(QStringLiteral("https://music.test/media/representations/song/high/content")),
                      QStringLiteral("high"),
                      {});
    }
    void cancelBefore(quint64) override {}
};

class FakeLanConnections final : public QObject,
                                 public ILanConnectionService
{
    Q_OBJECT
    Q_INTERFACES(ILanConnectionService)
public:
    QList<LanServerCandidate> candidates() const override { return {}; }
    LanConnectionState state(const QString&) const override { return LanConnectionState::Online; }
    void startDiscovery() override {}
    void addManualAddress(const QString&) override {}
    void connectToServer(const QString&) override {}
    void pair(const QString&, const QString&, bool) override {}
    void forget(const QString&) override {}
    LanRequestContext requestContext(const QString& serverId) const override
    {
        return {serverId, QByteArrayLiteral("token"), QByteArray(32, 'a')};
    }
    QByteArray observedFingerprint(const QString&) const override { return QByteArray(32, 'a'); }
    QString statusMessage(const QString&) const override { return {}; }
    void observe(QObject*, std::function<void()>) override {}
};

class LanRepresentationResolutionTest final : public QObject
{
    Q_OBJECT
private slots:
    void requestedQualityBecomesActualCacheIdentity()
    {
        FakeProbe probe;
        FakeRepresentationClient representations;
        FakeLanConnections connections;
        DefaultMediaSourceResolver resolver(&probe, &representations);
        resolver.setLanConnectionService(&connections);
        QSignalSpy resolved(&resolver, &DefaultMediaSourceResolver::mediaResolved);

        PlaybackQueueItem item;
        item.musicId = QStringLiteral("song");
        item.url = QUrl(QStringLiteral("https://music.test/media/stream/song"));
        item.quality = QStringLiteral("flac");
        item.requestedQualityProfile = QStringLiteral("high");
        item.requestContextId = QStringLiteral("server");
        resolver.resolve(7, item);

        QCOMPARE(resolved.size(), 1);
        const PlayableMedia media = resolved.first().at(1).value<PlayableMedia>();
        QCOMPARE(media.qualityProfile, QStringLiteral("high"));
        QCOMPARE(media.playbackUrl, QUrl(QStringLiteral(
            "https://music.test/media/representations/song/high/content")));
        QCOMPARE(media.versionTag, QStringLiteral("etag:\"aac-v1\""));
    }
};

QTEST_MAIN(LanRepresentationResolutionTest)
#include "tst_lanrepresentationresolution.moc"

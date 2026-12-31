#include "audio_analysis/musicvisualizationbridge.h"
#include "audio_analysis/audioanalysisbus.h"
#include "interface/PluginEvents.h"
#include "plugineventbus.h"
#include <QSignalSpy>
#include <QTest>

class VisualizationReceiver : public QObject
{
    Q_OBJECT
public:
    QVariantMap last;
    int calls = 0;
public slots:
    void receive(const QString&, const QVariantMap& payload) { last = payload; ++calls; }
};

namespace
{
PlaybackSnapshot playbackSnapshot(quint64 sessionId,
                                  bool playing,
                                  const QString& title = {})
{
    PlaybackSnapshot snapshot;
    snapshot.sessionId = sessionId;
    snapshot.status = playing
        ? PlaybackStatus::Playing
        : PlaybackStatus::Paused;
    snapshot.currentItem.title = title;
    return snapshot;
}
}

class MusicVisualizationBridgeTest : public QObject
{
    Q_OBJECT
private slots:
    void subscriptionsOwnNamesAcrossPluginUnloads()
    {
        BasicEventBus events;
        VisualizationReceiver first, second;
        QString storage = QStringLiteral("audio");
        QChar* raw = storage.data();
        char slot[] = "1receive(QString,QVariantMap)";
        events.subscribe(QString::fromRawData(raw, storage.size()), {&first, slot});
        events.subscribe(QStringLiteral("audio"), {&second, slot});
        events.unsubscribe(QStringLiteral("audio"), &first);
        // Simulate the original provider's DLL storage no longer being valid.
        raw[0] = QLatin1Char('X');
        slot[1] = 'X';
        QCOMPARE(events.subscriberCount(QStringLiteral("audio")), 1);
        QVERIFY(events.publish(QStringLiteral("audio")));
        QCOMPARE(second.calls, 1);
        QCOMPARE(first.calls, 0);
    }

    void asynchronousDeliveryOwnsPluginData()
    {
        BasicEventBus events;
        VisualizationReceiver receiver;
        events.subscribe(QStringLiteral("audio"), {&receiver, SLOT(receive(QString,QVariantMap))});
        QChar key[] = {QLatin1Char('k')};
        char bytes[] = "pcm";
        const QVariantMap payload{{QString::fromRawData(key, 1), QByteArray::fromRawData(bytes, 3)}};
        QVERIFY(events.publish(QStringLiteral("audio"), payload, IBaseEventBus::PublishMode::Async));
        QCOMPARE(receiver.calls, 0);
        key[0] = QLatin1Char('X');
        bytes[0] = 'X';
        QCoreApplication::sendPostedEvents(&receiver, QEvent::MetaCall);
        QCOMPARE(receiver.calls, 1);
        QCOMPARE(receiver.last.value("k").toByteArray(), QByteArray("pcm"));
    }

    void subscribesOnDemandAndReplaysSnapshot()
    {
        BasicEventBus events;
        AudioAnalysis::AudioAnalysisBus analysis;
        AudioAnalysis::MusicVisualizationBridge bridge(&events, &analysis);
        bridge.updatePlayback(playbackSnapshot(
            42, true, QStringLiteral("Test track")));
        QCOMPARE(analysis.consumerCount(), 0);
        VisualizationReceiver receiver;
        events.subscribe(PluginEvents::MusicPlaybackSnapshot, {&receiver, SLOT(receive(QString,QVariantMap))});
        QTRY_COMPARE(receiver.last.value(QStringLiteral("sessionId")).toInt(), 42);
        const int initialCalls = receiver.calls;
        QTest::qWait(600);
        QCOMPARE(receiver.calls, initialCalls);
        events.subscribe(PluginEvents::MusicAudioFrame, {&receiver, SLOT(receive(QString,QVariantMap))});
        QTRY_COMPARE(analysis.consumerCount(), 1);
        events.unsubscribeAll(&receiver);
        QTRY_COMPARE(analysis.consumerCount(), 0);
    }

    void rejectsStaleFramesAndUnsupportedCommands()
    {
        BasicEventBus events;
        AudioAnalysis::AudioAnalysisBus analysis;
        AudioAnalysis::MusicVisualizationBridge bridge(&events, &analysis);
        VisualizationReceiver receiver;
        events.subscribe(PluginEvents::MusicAudioFrame, {&receiver, SLOT(receive(QString,QVariantMap))});
        QTRY_COMPARE(analysis.consumerCount(), 1);
        bridge.updatePlayback(playbackSnapshot(8, true));
        AudioAnalysis::Frame frame;
        frame.sessionId = 7; frame.rms = 0.4F;
        frame.peak = 0.8F; frame.playbackTimestampMs=220033;
        frame.spectralMagnitudes.fill(.123F);
        for (size_t i = 0; i < frame.visualBands.size(); ++i) frame.visualBands[i] = float(i)/32;
        frame.bands = {0.1F, 0.2F, 0.3F, 0.4F, 0.5F, 0.6F, 0.7F, 0.8F};
        analysis.publishFrame(frame);
        QCOMPARE(receiver.calls, 0);
        frame.sessionId = 8;
        analysis.publishFrame(frame);
        QCOMPARE(receiver.calls, 1);
        QCOMPARE(receiver.last.value(QStringLiteral("rms")).toFloat(), 0.4F);
        QCOMPARE(receiver.last.value(QStringLiteral("peak")).toFloat(), 0.8F);
        const auto bands = receiver.last.value(QStringLiteral("bands")).toList();
        QCOMPARE(bands.size(), AudioAnalysis::SpectrumBandCount);
        for (int i = 0; i < bands.size(); ++i) QCOMPARE(bands[i].toFloat(), frame.bands[size_t(i)]);
        const auto visualBands = receiver.last.value(QStringLiteral("visualBands")).toList();
        QCOMPARE(visualBands.size(), AudioAnalysis::VisualSpectrumBandCount);
        for (int i = 0; i < visualBands.size(); ++i) QCOMPARE(visualBands[i].toFloat(), frame.visualBands[size_t(i)]);
        const auto magnitudes = receiver.last.value(QStringLiteral("spectralMagnitudes")).toList();
        QCOMPARE(magnitudes.size(),AudioAnalysis::VisualSpectrumBandCount);
        for (const QVariant& v:magnitudes) QCOMPARE(v.toFloat(),.123F);
        QCOMPARE(receiver.last.value(QStringLiteral("timestampMs")).toLongLong(),qint64(220033));
        bridge.updatePlayback(playbackSnapshot(8, false));
        analysis.publishFrame(frame);
        QCOMPARE(receiver.calls, 1);
        QSignalSpy commands(&bridge, &AudioAnalysis::MusicVisualizationBridge::commandRequested);
        events.publish(PluginEvents::MusicPlaybackCommand, {{QStringLiteral("command"), QStringLiteral("delete")}});
        QCOMPARE(commands.count(), 0);
        for (const QString& command : {QStringLiteral("toggle"), QStringLiteral("next"), QStringLiteral("previous")})
            events.publish(PluginEvents::MusicPlaybackCommand, {{QStringLiteral("command"), command}});
        QCOMPARE(commands.count(), 3);
    }

    void destructionReleasesAnalysisAndEventSubscription()
    {
        BasicEventBus events;
        AudioAnalysis::AudioAnalysisBus analysis;
        VisualizationReceiver receiver;
        events.subscribe(PluginEvents::MusicAudioFrame, {&receiver, SLOT(receive(QString,QVariantMap))});
        auto* bridge = new AudioAnalysis::MusicVisualizationBridge(&events, &analysis);
        QTRY_COMPARE(analysis.consumerCount(), 1);
        delete bridge;
        QCOMPARE(analysis.consumerCount(), 0);
        QCOMPARE(events.subscriberCount(PluginEvents::MusicPlaybackCommand), 0);
    }

    void toleratesHostEventBusBeingDestroyedFirst()
    {
        auto* events = new BasicEventBus;
        AudioAnalysis::AudioAnalysisBus analysis;
        AudioAnalysis::MusicVisualizationBridge bridge(events, &analysis);
        delete events;
        bridge.updatePlayback(playbackSnapshot(0, false));
        QTest::qWait(300);
        QCOMPARE(analysis.consumerCount(), 0);
    }

    void publishesSeekProgressToPlugins()
    {
        BasicEventBus events;
        AudioAnalysis::AudioAnalysisBus analysis;
        AudioAnalysis::MusicVisualizationBridge bridge(&events, &analysis);
        VisualizationReceiver receiver;
        events.subscribe(PluginEvents::MusicPlaybackSnapshot,
                         {&receiver, SLOT(receive(QString,QVariantMap))});

        PlaybackSnapshot snapshot;
        snapshot.sessionId = 19;
        snapshot.status = PlaybackStatus::Playing;
        snapshot.positionMs = 42000;
        snapshot.durationMs = 180000;
        snapshot.seeking = true;
        snapshot.currentItem.title = QStringLiteral("Seek test");
        bridge.updatePlayback(snapshot);

        QCOMPARE(receiver.last.value(QStringLiteral("positionMs")).toLongLong(), qint64(42000));
        QCOMPARE(receiver.last.value(QStringLiteral("durationMs")).toLongLong(), qint64(180000));
        QVERIFY(receiver.last.value(QStringLiteral("seeking")).toBool());
    }
};

QTEST_GUILESS_MAIN(MusicVisualizationBridgeTest)
#include "tst_musicvisualizationbridge.moc"

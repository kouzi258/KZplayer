#include "audio_analysis/audioanalysisbus.h"
#include "audio_analysis/audioanalysisworker.h"
#include "audio_analysis/pcmframequeue.h"
#include "audio_analysis/audioanalysisruntime.h"
#include "audio_analysis/vlcanalysistap.h"
#include "vlcplaybackbackend.h"
#include "audio_analysis/musicvisualizationbridge.h"
#include "interface/PluginEvents.h"
#include "plugineventbus.h"

#include "plugins/visualizer/visualizeronsetdetector.h"
#include <QElapsedTimer>
#include <QTextStream>
#include <QDataStream>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

namespace
{
class FakeAnalysisTap final : public AudioAnalysis::VlcAnalysisTap
{
public:
    FakeAnalysisTap()
        : VlcAnalysisTap(nullptr)
    {
    }

    bool open(quint64 sessionId,
              const QUrl&,
              qint64 positionMs) override
    {
        m_open = true;
        m_sessionId = sessionId;
        m_positionMs = positionMs;
        calls.append(QStringLiteral("open"));
        return true;
    }

    bool play() override
    {
        calls.append(QStringLiteral("play"));
        return true;
    }

    void pause() override
    {
        calls.append(QStringLiteral("pause"));
    }

    void seek(qint64 positionMs) override
    {
        m_positionMs = positionMs;
        calls.append(QStringLiteral("seek"));
    }

    void close() override
    {
        m_open = false;
        calls.append(QStringLiteral("close"));
    }

    bool isOpen() const override { return m_open; }
    quint64 sessionId() const override { return m_sessionId; }
    qint64 positionMs() const override { return m_positionMs; }

    QStringList calls;

private:
    bool m_open = false;
    quint64 m_sessionId = 0;
    qint64 m_positionMs = 0;
};

bool writeTestWave(const QString& path, quint32 seconds = 6)
{
    constexpr quint32 sampleRate = 48000;
    constexpr quint16 channels = 2;
    constexpr quint16 bitsPerSample = 16;
    const quint32 frameCount = sampleRate * seconds;
    const quint32 dataSize =
        frameCount * channels * (bitsPerSample / 8);

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
    {
        return false;
    }
    // Build in memory instead of doing two tiny disk writes per sample.
    QByteArray wave;
    QDataStream stream(&wave, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("RIFF", 4);
    stream << quint32(36 + dataSize);
    stream.writeRawData("WAVEfmt ", 8);
    stream << quint32(16) << quint16(1) << channels
           << sampleRate
           << quint32(sampleRate * channels * bitsPerSample / 8)
           << quint16(channels * bitsPerSample / 8)
           << bitsPerSample;
    stream.writeRawData("data", 4);
    stream << dataSize;
    for (quint32 frame = 0; frame < frameCount; ++frame)
    {
        const double phase = 2.0 * 3.141592653589793
                             * 220.0 * frame / sampleRate;
        const qint16 sample = static_cast<qint16>(
            std::sin(phase) * 12000.0);
        stream << sample << sample;
    }
    return stream.status() == QDataStream::Ok && file.write(wave) == wave.size();
}
}

class AnalysisEventReceiver : public QObject
{
    Q_OBJECT
public:
    QVariantMap playback;
    QVariantMap audio;
    int frames = 0;
public slots:
    void receive(const QString& event, const QVariantMap& payload)
    {
        if (event == PluginEvents::MusicPlaybackSnapshot) playback = payload;
        else { audio = payload; ++frames; }
    }
};

class AudioAnalysisRuntimeTest : public QObject
{
    Q_OBJECT

private slots:
    void realPlaybackStateSurvivesBuffering_data()
    {
        QTest::addColumn<QString>("operation");
        QTest::newRow("start") << QStringLiteral("start");
        QTest::newRow("seek-forward") << QStringLiteral("forward");
        QTest::newRow("seek-backward") << QStringLiteral("backward");
        QTest::newRow("next-track") << QStringLiteral("next");
    }

    void realPlaybackStateSurvivesBuffering()
    {
        QFETCH(QString, operation);
        QTemporaryDir directory;
        const QString path = directory.filePath(QStringLiteral("transport.wav"));
        QVERIFY(writeTestWave(path));
        VlcPlaybackBackend backend;
        backend.setMuted(true);
        PlaybackBackendState state = PlaybackBackendState::Idle;
        qint64 position = -1;
        int buffered = -1;
        connect(&backend, &IPlaybackBackend::stateChanged, this,
            [&state](quint64, PlaybackBackendState value) { state = value; });
        connect(&backend, &IPlaybackBackend::positionChanged, this,
            [&position](quint64, qint64 value) { position = value; });
        connect(&backend, &IPlaybackBackend::bufferingChanged, this,
            [&buffered](quint64, int value) { buffered = value; });
        PlayableMedia media;
        media.mediaId = QStringLiteral("transport-one");
        media.playbackUrl = QUrl::fromLocalFile(path);
        QVERIFY(backend.open(101, media));
        backend.play();
        QTRY_VERIFY_WITH_TIMEOUT(position >= 600, 4000);
        if (operation == QStringLiteral("forward")) {
            backend.seek(3000);
            QTRY_VERIFY_WITH_TIMEOUT(position >= 3500, 4000);
        } else if (operation == QStringLiteral("backward")) {
            backend.seek(0);
            position = -1;
            QTRY_VERIFY_WITH_TIMEOUT(position >= 500, 4000);
        } else if (operation == QStringLiteral("next")) {
            media.mediaId = QStringLiteral("transport-two");
            QVERIFY(backend.open(102, media));
            position = -1;
            backend.play();
            QTRY_VERIFY_WITH_TIMEOUT(position >= 600, 4000);
        }
        qInfo() << "operation" << operation << "position" << position
                << "buffered" << buffered << "state" << int(state);
        QCOMPARE(buffered, 100);
        QCOMPARE(state, PlaybackBackendState::Playing);
        backend.stop();
    }

    void realTransportKeepsPluginAudioFlowing()
    {
        QTemporaryDir directory;
        const QString path = directory.filePath(QStringLiteral("plugin-analysis.wav"));
        QVERIFY(writeTestWave(path, 12));
        BasicEventBus events;
        AudioAnalysis::AudioAnalysisRuntime runtime;
        AudioAnalysis::MusicVisualizationBridge bridge(&events, runtime.bus());
        VlcPlaybackBackend backend;
        backend.setMuted(true);
        AnalysisEventReceiver receiver;
        events.subscribe(PluginEvents::MusicPlaybackSnapshot, {&receiver, SLOT(receive(QString,QVariantMap))});
        events.subscribe(PluginEvents::MusicAudioFrame, {&receiver, SLOT(receive(QString,QVariantMap))});
        PlaybackSnapshot snapshot;
        snapshot.sessionId = 51;
        const auto publish = [&] { runtime.updatePlayback(snapshot); bridge.updatePlayback(snapshot); };
        connect(&backend, &IPlaybackBackend::stateChanged, this,
            [&](quint64 session, PlaybackBackendState state) {
                snapshot.sessionId = session;
                switch (state) {
                case PlaybackBackendState::Playing: snapshot.status = PlaybackStatus::Playing; break;
                case PlaybackBackendState::Buffering: snapshot.status = PlaybackStatus::Buffering; break;
                case PlaybackBackendState::Opening: snapshot.status = PlaybackStatus::Opening; break;
                case PlaybackBackendState::Paused: snapshot.status = PlaybackStatus::Paused; break;
                default: snapshot.status = PlaybackStatus::Stopped; break;
                }
                publish();
            });
        connect(&backend, &IPlaybackBackend::positionChanged, this,
            [&](quint64, qint64 position) {
                if (!snapshot.seeking) { snapshot.positionMs = position; publish(); }
            });
        PlayableMedia media;
        media.mediaId = QStringLiteral("plugin-one");
        media.playbackUrl = QUrl::fromLocalFile(path);
        QVERIFY(backend.open(51, media));
        runtime.setMedia(51, media);
        backend.play();
        QTRY_VERIFY_WITH_TIMEOUT(receiver.frames >= 5, 5000);
        QVERIFY(receiver.playback.value(QStringLiteral("playing")).toBool());

        for (qint64 position : {qint64(5000), qint64(1000)}) {
            snapshot.seeking = true; snapshot.positionMs = position; publish();
            backend.seek(position);
            snapshot.seeking = false; publish();
            const int before = receiver.frames;
            QTRY_VERIFY_WITH_TIMEOUT(receiver.frames >= before + 5, 5000);
            QVERIFY(receiver.playback.value(QStringLiteral("playing")).toBool());
            QCOMPARE(receiver.audio.value(QStringLiteral("sessionId")).toULongLong(), quint64(51));
            const int settled = receiver.frames;
            QTest::qWait(500);
            QVERIFY(receiver.frames > settled);
        }
        runtime.invalidateSession(51);
        snapshot.sessionId = 52; snapshot.positionMs = 0;
        media.mediaId = QStringLiteral("plugin-two");
        QVERIFY(backend.open(52, media));
        runtime.setMedia(52, media);
        backend.play();
        const int beforeNext = receiver.frames;
        QTRY_VERIFY_WITH_TIMEOUT(receiver.frames >= beforeNext + 5, 5000);
        QCOMPARE(receiver.audio.value(QStringLiteral("sessionId")).toULongLong(), quint64(52));
        QVERIFY(receiver.playback.value(QStringLiteral("playing")).toBool());

        backend.pause();
        QTRY_VERIFY(!receiver.playback.value(QStringLiteral("playing")).toBool());
        const int paused = receiver.frames;
        backend.seek(2000);
        QTest::qWait(400);
        QCOMPARE(snapshot.status, PlaybackStatus::Paused);
        QVERIFY(!receiver.playback.value(QStringLiteral("playing")).toBool());
        QCOMPARE(receiver.frames, paused);
        backend.stop();
        runtime.shutdown();
    }

    void stalledAnalysisRecoversWithoutPlaybackToggle()
    {
        auto* tap = new FakeAnalysisTap;
        AudioAnalysis::AudioAnalysisRuntime runtime(tap, nullptr);

        PlayableMedia media;
        media.mediaId = QStringLiteral("stalled-track");
        media.playbackUrl = QUrl::fromLocalFile(
            QStringLiteral("C:/music/stalled-track.mp3"));
        PlaybackSnapshot snapshot;
        snapshot.sessionId = 6;
        snapshot.status = PlaybackStatus::Playing;
        runtime.setMedia(snapshot.sessionId, media);
        runtime.bus()->registerConsumer(this);
        runtime.updatePlayback(snapshot);
        tap->calls.clear();

        QTRY_VERIFY_WITH_TIMEOUT(
            tap->calls.contains(QStringLiteral("close")),
            3000);
        QVERIFY(tap->calls.contains(QStringLiteral("open")));
        QVERIFY(tap->calls.contains(QStringLiteral("play")));

        runtime.bus()->unregisterConsumer(this);
        runtime.shutdown();
    }

    void committedSeekRestartsPlayingAnalysis()
    {
        auto* tap = new FakeAnalysisTap;
        AudioAnalysis::AudioAnalysisRuntime runtime(tap, nullptr);

        PlayableMedia media;
        media.mediaId = QStringLiteral("seek-track");
        media.playbackUrl = QUrl::fromLocalFile(
            QStringLiteral("C:/music/seek-track.mp3"));
        runtime.setMedia(7, media);
        runtime.bus()->registerConsumer(this);
        tap->calls.clear();

        PlaybackSnapshot snapshot;
        snapshot.sessionId = 7;
        snapshot.status = PlaybackStatus::Playing;
        snapshot.positionMs = 1000;
        runtime.updatePlayback(snapshot);
        QCOMPARE(tap->calls,
                 QStringList({QStringLiteral("open"),
                              QStringLiteral("play")}));

        tap->calls.clear();
        snapshot.seeking = true;
        snapshot.positionMs = 42000;
        runtime.updatePlayback(snapshot);
        QVERIFY(tap->calls.isEmpty());

        snapshot.seeking = false;
        runtime.updatePlayback(snapshot);
        const QStringList seekCalls = tap->calls;
        runtime.bus()->unregisterConsumer(this);
        runtime.shutdown();
        QCOMPARE(seekCalls,
                 QStringList({QStringLiteral("pause"),
                              QStringLiteral("close"),
                              QStringLiteral("open"),
                              QStringLiteral("play")}));
    }

    void realVlcContinuesFramesAfterSeekAndTrackChange()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(
            QStringLiteral("analysis.wav"));
        QVERIFY(writeTestWave(path));

        AudioAnalysis::AudioAnalysisRuntime runtime;
        runtime.bus()->registerConsumer(this);
        QSignalSpy frames(runtime.bus(),
                          &AudioAnalysis::AudioAnalysisBus::frameReady);

        PlayableMedia media;
        media.mediaId = QStringLiteral("track-one");
        media.playbackUrl = QUrl::fromLocalFile(path);
        PlaybackSnapshot snapshot;
        snapshot.sessionId = 31;
        snapshot.status = PlaybackStatus::Playing;
        snapshot.durationMs = 6000;
        runtime.setMedia(snapshot.sessionId, media);
        runtime.updatePlayback(snapshot);
        QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 2, 3000);

        const int beforeSeek = frames.count();
        snapshot.seeking = true;
        snapshot.positionMs = 3000;
        runtime.updatePlayback(snapshot);
        snapshot.seeking = false;
        runtime.updatePlayback(snapshot);
        QTRY_VERIFY_WITH_TIMEOUT(frames.count() > beforeSeek, 3000);

        runtime.invalidateSession(snapshot.sessionId);
        frames.clear();
        snapshot.sessionId = 32;
        snapshot.positionMs = 0;
        media.mediaId = QStringLiteral("track-two");
        runtime.setMedia(snapshot.sessionId, media);
        runtime.updatePlayback(snapshot);
        QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 2, 3000);
        for (const QList<QVariant>& arguments : frames)
        {
            QCOMPARE(qvariant_cast<AudioAnalysis::Frame>(arguments.at(0)).sessionId,
                     quint64(32));
        }

        runtime.bus()->unregisterConsumer(this);
        runtime.shutdown();
    }

    void longFlacBlocksKeepTheirLateDrumAttacks()
    {
        AudioAnalysis::PcmFrameQueue queue;
        AudioAnalysis::AudioAnalysisWorker worker(&queue);
        QSignalSpy frames(&worker,&AudioAnalysis::AudioAnalysisWorker::frameAnalyzed);
        worker.start(91);
        AudioAnalysis::PcmFrame pcm;
        pcm.sessionId=91; pcm.presentationTimestampMs=1000;
        pcm.sampleRate=48000; pcm.channels=2; pcm.sampleCount=8916;
        for (int i=3000; i<4200; ++i) {
            const qint16 value=qint16(.5*32767*std::sin(6.283185307*90*i/48000));
            pcm.samples[size_t(i*2)]=pcm.samples[size_t(i*2+1)]=value;
        }
        QVERIFY(queue.tryPush(pcm));
        for (int i=0;i<3;++i) QVERIFY(QMetaObject::invokeMethod(&worker,"processNewestFrame",Qt::DirectConnection));
        QCOMPARE(frames.size(),3);
        for (int i=0;i<3;++i) {
            const auto frame=qvariant_cast<AudioAnalysis::Frame>(frames[i][0]);
            QCOMPARE(frame.playbackTimestampMs,qint64(1000+i*33));
            if (i==0) QCOMPARE(frame.rms,0.0F);
            if (i==2) QVERIFY(frame.rms>.25F);
        }
        QVERIFY(QMetaObject::invokeMethod(&worker,"processNewestFrame",Qt::DirectConnection));
        QCOMPARE(frames.size(),3);
        worker.reset(92);
        QVERIFY(QMetaObject::invokeMethod(&worker,"processNewestFrame",Qt::DirectConnection));
        QCOMPARE(frames.size(),3);
        worker.stop();
    }

    void realRockOnsetAuditWhenProvided()
    {
        const QString input=qEnvironmentVariable("QTMUSIC_ROCK_AUDIT_FILE");
        const QString output=qEnvironmentVariable("QTMUSIC_ROCK_AUDIT_CSV");
        if (input.isEmpty() || output.isEmpty()) QSKIP("Optional live VLC rock audit.");
        QFile csv(output); QVERIFY(csv.open(QFile::WriteOnly)); QTextStream out(&csv);
        out << "timestamp,rms,hit";
        for (int i=0;i<32;++i) out << ",a" << i;
        out << '\n';
        AudioAnalysis::AudioAnalysisRuntime runtime;
        runtime.bus()->registerConsumer(this);
        VisualizerOnsetDetector detector;
        qint64 previous=-1;
        int frames=0, hits=0;
        const qint64 start=qEnvironmentVariableIntValue("QTMUSIC_ROCK_AUDIT_START_MS");
        connect(runtime.bus(),&AudioAnalysis::AudioAnalysisBus::frameReady,this,
            [&](const AudioAnalysis::Frame& frame) {
                if (frame.playbackTimestampMs<start) return;
                const qreal dt=previous>=0?(frame.playbackTimestampMs-previous)/1000.0:0;
                if (dt<0 || dt>1.5) detector.reset();
                previous=frame.playbackTimestampMs;
                std::array<qreal,32> magnitudes;
                std::copy(frame.spectralMagnitudes.begin(),frame.spectralMagnitudes.end(),magnitudes.begin());
                const qreal hit=detector.process(magnitudes,frame.rms,frame.peak,
                                                frame.beatStrength*frame.beatConfidence,dt);
                out << frame.playbackTimestampMs << ',' << frame.rms << ',' << hit;
                for (qreal value:magnitudes) out << ',' << value;
                out << '\n';
                ++frames; if (hit>0) ++hits;
            });
        PlayableMedia media;
        media.mediaId=QStringLiteral("rock-audit"); media.playbackUrl=QUrl::fromLocalFile(input);
        PlaybackSnapshot snapshot;
        snapshot.sessionId=81; snapshot.status=PlaybackStatus::Playing;
        snapshot.durationMs=300000; snapshot.positionMs=start;
        runtime.setMedia(snapshot.sessionId,media); runtime.updatePlayback(snapshot);
        QElapsedTimer clock; clock.start();
        while (clock.elapsed()<12000) {
            snapshot.positionMs=start+clock.elapsed(); runtime.updatePlayback(snapshot);
            QTest::qWait(33);
        }
        runtime.bus()->unregisterConsumer(this); runtime.shutdown();
        qInfo() << "Live VLC frames:" << frames << "hits:" << hits;
        QVERIFY(frames>50); QVERIFY(hits>3);
    }

    void realVlcContinuesCompressedMediaWhenProvided()
    {
        const QString firstPath = qEnvironmentVariable(
            "QTMUSIC_TEST_AUDIO_FIRST");
        const QString secondPath = qEnvironmentVariable(
            "QTMUSIC_TEST_AUDIO_SECOND");
        if (firstPath.isEmpty() || secondPath.isEmpty())
        {
            QSKIP("Set QTMUSIC_TEST_AUDIO_FIRST/SECOND for compressed-media coverage.");
        }

        AudioAnalysis::AudioAnalysisRuntime runtime;
        runtime.bus()->registerConsumer(this);
        QSignalSpy frames(runtime.bus(),
                          &AudioAnalysis::AudioAnalysisBus::frameReady);

        PlayableMedia media;
        media.mediaId = QStringLiteral("compressed-one");
        media.playbackUrl = QUrl::fromLocalFile(firstPath);
        PlaybackSnapshot snapshot;
        snapshot.sessionId = 41;
        snapshot.status = PlaybackStatus::Playing;
        snapshot.durationMs = 240000;
        runtime.setMedia(snapshot.sessionId, media);
        runtime.updatePlayback(snapshot);
        QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 2, 5000);

        const int beforeSeek = frames.count();
        snapshot.seeking = true;
        snapshot.positionMs = 30000;
        runtime.updatePlayback(snapshot);
        snapshot.seeking = false;
        runtime.updatePlayback(snapshot);
        QTRY_VERIFY_WITH_TIMEOUT(frames.count() > beforeSeek, 5000);

        runtime.invalidateSession(snapshot.sessionId);
        frames.clear();
        snapshot.sessionId = 42;
        snapshot.positionMs = 0;
        media.mediaId = QStringLiteral("compressed-two");
        media.playbackUrl = QUrl::fromLocalFile(secondPath);
        runtime.setMedia(snapshot.sessionId, media);
        runtime.updatePlayback(snapshot);
        QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 2, 5000);

        runtime.bus()->unregisterConsumer(this);
        runtime.shutdown();
    }
};

QTEST_GUILESS_MAIN(AudioAnalysisRuntimeTest)
#include "tst_audioanalysisruntime.moc"

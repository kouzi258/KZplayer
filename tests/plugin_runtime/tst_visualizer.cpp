#include "plugins/visualizer/visualizerplugin.h"
#include "plugins/visualizer/visualizerwidget.h"
#include "interface/PluginEvents.h"
#include "pluginconfigmanager.h"
#include "plugineventbus.h"
#include "themehelper.h"
#include "pluginwidgethost.h"
#include "immersiveplaybackpage.h"
#include "musicslider.h"
#include "vinylrecordwidget.h"
#include <QStackedWidget>
#include <QPushButton>
#include <QSignalSpy>
#include "audio_analysis/audioframeanalyzer.h"
#include <QCheckBox>
#include <QComboBox>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPluginLoader>
#include <QSlider>
#include <QScrollArea>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>
#include <cmath>
#include <limits>
#include <cstring>
#include <algorithm>

#include "music_commands/musiccommandruntime.h"
#include "music_assistant/assistantchatruntime.h"
class VisualizerHost final : public IBasePlugin
{
public:
    BasicEventBus events;
    BasicConfigManager config;
    QTemporaryDir directory;
    VisualizerHost() { config.load(directory.filePath(QStringLiteral("plugin.ini"))); }
    QString name() const override { return {}; }
    QString version() const override { return {}; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override { return nullptr; }
    IBaseEventBus* eventManager() const override { return const_cast<BasicEventBus*>(&events); }
    IConfigManager* configManager() const override { return const_cast<BasicConfigManager*>(&config); }
    IDatabaseManager* databaseManager() const override { return nullptr; }
    ILogManager* logManager() const override { return nullptr; }
    IHttpClientManager* httpClientManager() const override { return nullptr; }
    IThemeManager* themeManager() const override { return nullptr; }
    bool initialize() override { return true; }
    bool startPlugin() override { return true; }
    bool stopPlugin() override { return true; }
    void cleanup() override {}
};

static QVariantMap audioFrame(quint64 session = 7)
{
    return {{QStringLiteral("sessionId"), QVariant::fromValue(session)},
            {QStringLiteral("bands"), QVariantList{0.35, 0.76, 0.52, 0.89, 0.65, 0.42, 0.28, 0.14}},
            {QStringLiteral("rms"), 0.46}, {QStringLiteral("peak"), 0.82},
            {QStringLiteral("beat"), 0.7}, {QStringLiteral("confidence"), 0.8}};
}
static void playback(VisualizerHost& host, bool playing, quint64 session = 7)
{
    host.events.publish(PluginEvents::MusicPlaybackSnapshot,
        {{QStringLiteral("playing"), playing}, {QStringLiteral("sessionId"), QVariant::fromValue(session)},
         {QStringLiteral("title"), QStringLiteral("夜行 · Midnight Walk")}});
}
static double luminance(const QColor& color)
{
    const auto channel = [](double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); };
    return .2126 * channel(color.redF()) + .7152 * channel(color.greenF()) + .0722 * channel(color.blueF());
}

// Losslessly compressed analyser measurements. Keep just one fixture in memory.
class FeatureRows final : public QBuffer
{
public:
    bool load(const QString& path)
    {
        QFile source(path);
        if (!source.open(QFile::ReadOnly)) return false;
        setData(qUncompress(source.readAll()));
        return open(QIODevice::ReadOnly) && !readLine().isEmpty() && !atEnd();
    }
    bool next(qreal& time, QVariantMap& frame)
    {
        const auto fields=readLine().trimmed().split(',');
        if (fields.size()!=34) return false;
        bool ok=false;
        time=fields[0].toDouble(&ok);
        if (!ok) return false;
        frame=audioFrame();
        frame[QStringLiteral("timestampMs")]=qRound64(time*1000);
        frame[QStringLiteral("rms")]=fields[1].toDouble(&ok);
        if (!ok) return false;
        // Hold the display constant so the detector has to use the linear data.
        QVariantList raw;
        raw.reserve(32);
        for (int i=2;i<34;++i) {
            raw.append(fields[i].toDouble(&ok));
            if (!ok) return false;
        }
        frame[QStringLiteral("spectralMagnitudes")]=raw;
        return true;
    }
};

class VisualizerTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
#ifdef Q_OS_WIN
        const int id = QFontDatabase::addApplicationFont(
            QDir(qEnvironmentVariable("WINDIR")).filePath(QStringLiteral("Fonts/msyh.ttc")));
        if (id >= 0) QApplication::setFont(QFont(QFontDatabase::applicationFontFamilies(id).first(), 10));
#endif
    }
    void configOwnsPluginStringsAfterUnload()
    {
        BasicConfigManager config;
        QString key = QStringLiteral("Visualizer/v1/preset");
        QString name = QStringLiteral("Lake");
        QChar* keyChars = key.data();
        QChar* nameChars = name.data();
        const auto rawName = QString::fromRawData(nameChars, name.size());
        config.set(QString::fromRawData(keyChars, key.size()), QVariantList{rawName});
        keyChars[0] = nameChars[0] = QLatin1Char('X');
        QCOMPARE(config.get(QStringLiteral("Visualizer/v1/preset")).toList(),
                 QVariantList{QStringLiteral("Lake")});
    }
    void subscriptionFollowsVisibilityPlaybackAndLifecycle()
    {
        VisualizerHost host;
        VisualizerPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicPlaybackSnapshot), 0);
        QVERIFY(plugin.startPlugin());
        QVERIFY(plugin.startPlugin());
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicPlaybackSnapshot), 1);
        playback(host, true);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        QWidget* page = plugin.widget();
        page->resize(820, 620); page->show();
        QTRY_COMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 1);
        auto* canvas = page->findChild<VisualizerWidget*>();
        QVERIFY(canvas);
        host.events.publish(PluginEvents::MusicAudioFrame, audioFrame());
        QVERIFY(canvas->hasFreshFrame());
        QVERIFY(canvas->isAnimating());
        page->hide();
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        QVERIFY(!canvas->isAnimating());
        QVERIFY(!canvas->hasFreshFrame());
        page->show();
        QTRY_COMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 1);
        playback(host, false);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        playback(host, true);
        QVERIFY(plugin.beginQuiesce(QDeadlineTimer(1000)));
        QCOMPARE(plugin.pendingOperationCount(), 0);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicPlaybackSnapshot), 0);
        QVERIFY(!page->isEnabled());
        QVERIFY(plugin.resumeAfterRollback());
        QVERIFY(plugin.resumeAfterRollback());
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicPlaybackSnapshot), 1);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 1);
        QVERIFY(plugin.stopPlugin());
        QVERIFY(!canvas->isAnimating());
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicPlaybackSnapshot), 0);
        QVERIFY(plugin.startPlugin());
        playback(host, true);
        QPointer<QWidget> weakPage = page;
        plugin.cleanup();
        QVERIFY(weakPage.isNull());
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicPlaybackSnapshot), 0);
        plugin.cleanup();
    }
    void staleMissingAndMalformedDataNeverFabricatesMotion()
    {
        VisualizerWidget canvas;
        canvas.resize(640, 360); canvas.show();
        canvas.setPlayback(7, true);
        canvas.setFrame(audioFrame(6));
        QVERIFY(!canvas.hasFreshFrame());
        QVariantMap bad = audioFrame();
        bad.remove(QStringLiteral("bands"));
        canvas.setFrame(bad);
        QVERIFY(!canvas.hasFreshFrame());
        bad[QStringLiteral("bands")] = QVariantList{1, 2};
        canvas.setFrame(bad);
        QVERIFY(!canvas.isAnimating());
        bad[QStringLiteral("bands")] = QVariantList{std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::infinity(), -1, 2, .3, .4, .5, .6};
        canvas.setFrame(bad);
        QVERIFY(canvas.hasFreshFrame());
        QCOMPARE(canvas.levels()[0], 0.0);
        QCOMPARE(canvas.levels()[1], 0.0);
        QCOMPARE(canvas.levels()[2], 0.0);
        QCOMPARE(canvas.levels()[3], 1.0);
        QTRY_VERIFY_WITH_TIMEOUT(!canvas.isAnimating(), 2200);
        QVERIFY(!canvas.hasFreshFrame());
        QCOMPARE(canvas.levels()[3], 0.0);
        canvas.setFrame(audioFrame());
        canvas.setPlayback(8, true);
        QVERIFY(!canvas.hasFreshFrame());
        canvas.setFrame(audioFrame(7));
        QVERIFY(!canvas.hasFreshFrame());
        canvas.setFrame(audioFrame(8));
        canvas.setPlayback(8, false);
        QVERIFY(!canvas.isAnimating());
    }
    void bufferingCompletionAndNewSessionsResumeFrames()
    {
        VisualizerHost host;
        VisualizerPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        plugin.widget()->show();
        auto* canvas = plugin.widget()->findChild<VisualizerWidget*>();
        QVERIFY(canvas);
        // Same-session seek, then successive new tracks; no user play toggle.
        for (quint64 session : {quint64(7), quint64(7), quint64(8), quint64(9)}) {
            playback(host, false, session); // temporary Buffering/Opening
            QVERIFY(!canvas->hasFreshFrame());
            QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
            playback(host, true, session); // host recognized buffering complete
            QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 1);
            host.events.publish(PluginEvents::MusicAudioFrame, audioFrame(session));
            QVERIFY(canvas->hasFreshFrame());
            QVERIFY(canvas->isAnimating());
        }
    }
    void speechChangesTheExistingControls()
    {
        VisualizerHost host;
        VisualizerPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        MusicCommandRuntime runtime({});
        runtime.setPluginTools("qt_music.visualizer", &plugin);
        AssistantModelConfig config;
        config.keyReader = [] { return QString(); };
        AssistantChatRuntime chat(&runtime, ":memory:", true, {}, nullptr, config);
        QVERIFY(chat.sendMessage("把可视化切到星环脉冲，然后动感强度调到一百二十，再关掉可视化动效"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 1200);
        QCOMPARE(plugin.widget()->findChild<QComboBox*>()->currentIndex(), 1);
        QCOMPARE(plugin.widget()->findChild<QSlider*>()->value(), 120);
        QVERIFY(!plugin.widget()->findChild<QCheckBox*>()->isChecked());
        QVERIFY(!chat.sendMessage("把动感强度调到151"));
        runtime.setPluginTools("qt_music.visualizer", nullptr);
        QVERIFY(!chat.sendMessage("打开可视化动效"));
    }
    void preferencesSurviveRestartWithoutIntroLabels()
    {
        VisualizerHost host;
        {
            VisualizerPlugin plugin;
            plugin.setCore(&host);
            QVERIFY(plugin.startPlugin());
            auto* modes = plugin.widget()->findChild<QComboBox*>();
            auto* smooth = plugin.widget()->findChild<QCheckBox*>();
            modes->setCurrentIndex(2); smooth->setChecked(false);
            plugin.widget()->findChild<QSlider*>()->setValue(140);
            host.events.publish(PluginEvents::MusicPlaybackSnapshot,
                {{QStringLiteral("title"), QStringLiteral("<b>Track</b>")}});
            auto* title = plugin.widget()->findChild<QLabel*>(QStringLiteral("visualizerTrackTitle"));
            QVERIFY(!title);
            QVERIFY(!plugin.widget()->findChild<QLabel*>(QStringLiteral("visualizerStatus")));
        }
        QVERIFY(host.config.reload());
        VisualizerPlugin restarted;
        restarted.setCore(&host);
        QVERIFY(restarted.startPlugin());
        QCOMPARE(restarted.widget()->findChild<QComboBox*>()->currentIndex(), 2);
        QVERIFY(!restarted.widget()->findChild<QCheckBox*>()->isChecked());
        QCOMPARE(restarted.widget()->findChild<QSlider*>()->value(), 140);
    }
    void realPluginLoadsAndUnloads()
    {
        VisualizerHost host;
        QPluginLoader loader;
        loader.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        loader.setFileName(QString::fromUtf8(QTMUSIC_VISUALIZER_PLUGIN_PATH));
        QObject* object = loader.instance();
        QVERIFY2(object, qPrintable(loader.errorString()));
        auto* plugin = qobject_cast<IBasePlugin*>(object);
        auto* ui = qobject_cast<IPluginWidget*>(object);
        auto* lifecycle = qobject_cast<IPluginLifecycleParticipant*>(object);
        QVERIFY(plugin && ui && lifecycle);
        plugin->setCore(&host);
        QVERIFY(plugin->initialize()); QVERIFY(plugin->startPlugin());
        QPointer<QWidget> page = ui->widget();
        page->show(); playback(host, true);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 1);
        QVERIFY(lifecycle->beginQuiesce(QDeadlineTimer(1000)));
        QVERIFY(plugin->stopPlugin()); plugin->cleanup();
        QVERIFY(page.isNull());
        QVERIFY2(loader.unload(), qPrintable(loader.errorString()));
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
    }
    void hostCanDestroyMountedPageBeforePluginCleanup()
    {
        VisualizerHost host;
        VisualizerPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        plugin.widget()->show(); playback(host, true);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 1);
        delete plugin.widget();
        QVERIFY(!plugin.widget());
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        host.events.publish(PluginEvents::MusicAudioFrame, audioFrame());
        playback(host, true, 8);
        plugin.cleanup();
    }
    void detailedSpectrumKeepsFrequencyAndLoudnessDifferences()
    {
        AudioAnalysis::AudioFrameAnalyzer analyzer;
        const auto tone = [&](double hz, double amplitude) {
            AudioAnalysis::PcmFrame pcm;
            pcm.sessionId = 7; pcm.sampleRate = 48000; pcm.channels = 1; pcm.sampleCount = 1024;
            for (int i=0; i<pcm.sampleCount; ++i)
                pcm.samples[size_t(i)] = qint16(std::sin(6.283185307179586*hz*i/48000)*amplitude*32767);
            return analyzer.analyze(pcm);
        };
        const auto bass = tone(220, .2), treble = tone(4000, .2), loud = tone(220, .8);
        const auto peakIndex = [](const auto& frame) {
            return std::max_element(frame.visualBands.begin(),frame.visualBands.end())-frame.visualBands.begin();
        };
        QVERIFY(peakIndex(bass) < peakIndex(treble));
        const size_t peak = size_t(peakIndex(bass));
        QVERIFY(loud.visualBands[peak] > bass.visualBands[peak]);
        for (float value : loud.visualBands) QVERIFY(std::isfinite(value) && value >= 0 && value < 1);
        for (float value : tone(220,0).visualBands) QCOMPARE(value,0.0F);
    }
    void rippleGateRejectsSustainCrescendosAndConfidenceJitter()
    {
        VisualizerOnsetDetector gate;
        std::array<qreal,32> spectrum;
        spectrum.fill(.8);
        // Neither opening a loud passage nor a changing beat score invents a hit.
        for (int i=0; i<90; ++i)
            QCOMPARE(gate.process(spectrum,.65,.85,(i%2)*.9,1.0/30),0.0);
        gate.reset();
        for (int i=0; i<90; ++i) {
            spectrum.fill(.02+i*.009);
            QCOMPARE(gate.process(spectrum,.02+i*.004,.04+i*.007,0,1.0/30),0.0);
        }
        spectrum.fill(.9);
        gate.reset();
        QCOMPARE(gate.process(spectrum,.7,.9,.9,1.0/30),0.0);
        spectrum.fill(.1);
        QCOMPARE(gate.process(spectrum,.2,.3,0,1.0/30),0.0);
        spectrum.fill(.8);
        QCOMPARE(gate.process(spectrum,.6,.9,.8,1.0/30),0.0);
    }
    void rhythmRejectsOffbeatInstrumentsAndStopsWithoutDrums()
    {
        VisualizerOnsetDetector gate;
        QList<int> hits;
        for (int i=0; i<240; ++i) {
            std::array<qreal,32> spectrum; spectrum.fill(.01);
            if (i>=15 && i<150 && i%15==0)
                for (int k=0;k<4;++k) spectrum[size_t(k)]=.2;
            // Loud offbeat guitar/hi-hat: must not add circles or double tempo.
            if (i%15==7) for (int k=10;k<32;++k) spectrum[size_t(k)]=.5;
            if (gate.process(spectrum,.25,.8,.9,1.0/30)>0) hits.append(i);
        }
        QCOMPARE(hits,QList<int>({61,75,90,105,120,135}));
        gate.reset();
        std::array<qreal,32> silent{};
        QCOMPARE(gate.process(silent,0,0,0,1.0/30),0.0);
    }
    void rhythmAcquiresDifferentTemposAndResets()
    {
        for (const int spacing : {10,12,18,24}) {
            VisualizerOnsetDetector gate;
            QList<int> hits;
            for (int i=0;i<spacing*10;++i) {
                std::array<qreal,32> spectrum; spectrum.fill(.01);
                if (i>=spacing && i%spacing==0)
                    for (int k=0;k<4;++k) spectrum[size_t(k)]=.2;
                if (gate.process(spectrum,.2,.4,0,1.0/30)>0) hits.append(i);
            }
            QVERIFY(hits.size()>=5);
            for (int i=2;i<hits.size();++i) QCOMPARE(hits[i]-hits[i-1],spacing);
            gate.reset();
            std::array<qreal,32> spectrum; spectrum.fill(.01);
            gate.process(spectrum,.2,.4,0,1.0/30);
            spectrum.fill(.3); gate.process(spectrum,.2,.4,0,1.0/30);
            spectrum.fill(.01);
            QCOMPARE(gate.process(spectrum,.2,.4,0,1.0/30),0.0);
        }
    }
    void strongerAccentsProduceStrongerRipples()
    {
        const auto hit = [](qreal amplitude) {
            VisualizerOnsetDetector gate;
            qreal strength=0;
            for (int i=0;i<=76;++i) {
                std::array<qreal,32> spectrum; spectrum.fill(.01);
                if (i>0 && i%15==0)
                    for (int k=0;k<4;++k) spectrum[size_t(k)]+=(i==75?amplitude:.03);
                const qreal hit=gate.process(spectrum,.12,.2,0,1.0/30);
                if (i>=75 && hit>0) strength=hit;
            }
            return strength;
        };
        QVERIFY(hit(.03)>0);
        QVERIFY(hit(.5)>hit(.03));
    }
    void pcmDrumAttacksTriggerAtTheirOnsets()
    {
        AudioAnalysis::AudioFrameAnalyzer analyzer;
        VisualizerOnsetDetector gate;
        QList<int> hits;
        for (int index=0; index<72; ++index) {
            AudioAnalysis::PcmFrame pcm;
            pcm.sessionId=7; pcm.sampleRate=48000; pcm.channels=1; pcm.sampleCount=1024;
            const int phase=index%15;
            const bool drum=index>=15 && phase<5;
            for (int i=0; i<1024; ++i) {
                const double t=(index*1600.0+i)/48000;
                const double bed=.035*std::sin(6.283185307179586*2100*t);
                const double envelope=drum?.40*std::exp(-(phase*1600.0+i)/2100):0;
                const double value=bed+envelope*std::sin(6.283185307179586*90*t);
                pcm.samples[size_t(i)]=qint16(value*32767);
            }
            const auto frame=analyzer.analyze(pcm);
            std::array<qreal,32> spectrum;
            std::copy(frame.spectralMagnitudes.begin(),frame.spectralMagnitudes.end(),spectrum.begin());
            if (gate.process(spectrum,frame.rms,frame.peak,
                             frame.beatStrength*frame.beatConfidence,1.0/30)>0) hits.append(index);
        }
        QCOMPARE(hits,QList<int>({61}));
    }

    void motionCanBeReducedAndClearsOnSessionChange()
    {
        VisualizerWidget canvas;
        canvas.resize(720,400); canvas.show(); canvas.setMode(2); canvas.setPlayback(7,true);
        canvas.setFrame(audioFrame());
        QTest::qWait(80);
        const QImage first = canvas.grab().toImage();
        QTest::qWait(100);
        QVERIFY(first != canvas.grab().toImage());
        canvas.setSmooth(false); canvas.setFrame(audioFrame());
        const QImage reduced = canvas.grab().toImage();
        QTest::qWait(80);
        QCOMPARE(canvas.grab().toImage(), reduced);
        canvas.setPlayback(8,true);
        QVERIFY(!canvas.isAnimating());
        QVERIFY(!canvas.hasFreshFrame());
    }
    void orbitSpokesStayOutsideRing_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<double>("intensity");
        for (const QSize size : {QSize(280,280), QSize(720,400), QSize(1280,720)})
            for (double intensity : {.5, 1.1, 1.5})
                QTest::newRow(qPrintable(QStringLiteral("%1x%2-%3").arg(size.width()).arg(size.height()).arg(intensity)))
                    << size << intensity;
    }
    void orbitSpokesStayOutsideRing()
    {
        QFETCH(QSize, size);
        QFETCH(double, intensity);
        VisualizerWidget canvas;
        // Green identifies spokes; the contour is red. Its faint ambient glow
        // remains below the threshold, so this catches lines piercing the core.
        QPalette palette;
        palette.setColor(QPalette::Base, Qt::black);
        palette.setColor(QPalette::Highlight, Qt::red);
        palette.setColor(QPalette::LinkVisited, Qt::green);
        palette.setColor(QPalette::PlaceholderText, Qt::black);
        canvas.setPalette(palette);
        canvas.resize(size); canvas.show(); canvas.setMode(1);
        canvas.setSmooth(false); canvas.setIntensity(intensity); canvas.setPlayback(7,true);
        auto frame = audioFrame();
        QVariantList fullSpectrum;
        for (int i=0; i<32; ++i) fullSpectrum.append(1.0);
        frame[QStringLiteral("visualBands")] = fullSpectrum;
        frame[QStringLiteral("rms")] = .26;
        canvas.setFrame(frame);
        QImage image(size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::black); canvas.render(&image);
        const QRectF plot = QRectF(canvas.rect()).adjusted(25,39,-25,-43);
        const qreal radius = qMin(plot.width(),plot.height())*.255;
        const qreal core = radius*(1+.26*2.8*.10);
        const qreal boundary = core+radius*.18*intensity;
        int intrusions = 0, exteriorSpokes = 0;
        for (int y=0; y<size.height(); ++y) for (int x=0; x<size.width(); ++x) {
            if (image.pixelColor(x,y).green() <= 45) continue;
            const qreal distance = std::hypot(x+.5-plot.center().x(), y+.5-plot.center().y());
            if (distance > core+2 && distance < boundary-2) ++intrusions;
            if (distance > boundary+6 && distance < boundary+radius*.3) ++exteriorSpokes;
        }
        QVERIFY(exteriorSpokes > 10);
        QCOMPARE(intrusions, 0);
    }
    void particleSpokesStayOutsideRing_data() { orbitSpokesStayOutsideRing_data(); }
    void particleSpokesStayOutsideRing()
    {
        QFETCH(QSize, size);
        QFETCH(double, intensity);
        VisualizerWidget canvas;
        QPalette colors;
        for (QPalette::ColorRole role : {QPalette::Base, QPalette::Highlight, QPalette::LinkVisited,
                                         QPalette::PlaceholderText, QPalette::Mid})
            colors.setColor(role, Qt::black);
        canvas.setPalette(colors);
        canvas.resize(size); canvas.show(); canvas.setMode(2);
        canvas.setSmooth(false); canvas.setIntensity(intensity); canvas.setPlayback(7,true);
        auto frame = audioFrame();
        QVariantList spectrum;
        for (int i=0; i<32; ++i) spectrum.append(1.0);
        frame[QStringLiteral("visualBands")] = spectrum;
        frame[QStringLiteral("rms")] = .26;
        canvas.setFrame(frame);
        const QImage image = canvas.grab().toImage();
        const QRectF plot = QRectF(canvas.rect()).adjusted(17,17,-17,-17);
        const qreal extent = qMin(plot.width(),plot.height())*.5;
        const qreal radius = extent*(.53+.26*2.8*.035);
        const qreal boundary = radius*(1+.12*intensity);
        int intrusions=0, spokes=0;
        for (int y=0; y<size.height(); ++y) for (int x=0; x<size.width(); ++x) {
            if (image.pixelColor(x,y).red() <= 140) continue;
            const qreal distance = std::hypot(x+.5-plot.center().x(), y+.5-plot.center().y());
            if (distance > radius && distance < boundary-3) ++intrusions;
            if (distance > boundary+6 && distance < extent) ++spokes;
        }
        QCOMPARE(intrusions,0);
        QVERIFY(spokes > 20);
    }

    void embeddedPageFollowsToggleSessionsAndUnload()
    {
        VisualizerHost core;
        QStackedWidget mainPages;
        mainPages.addWidget(new QWidget);
        ImmersivePlaybackPage immersive;
        PluginWidgetHost uiHost(&mainPages);
        const QString id = QStringLiteral("qt_music.visualizer");
        uiHost.registerPageTarget(id, immersive.visualizationStack());
        connect(&uiHost, &PluginWidgetHost::pluginPageAvailabilityChanged,
                &immersive, [&](const QString&, bool available) { immersive.setVisualizerAvailable(available); });
        connect(&immersive, &ImmersivePlaybackPage::visualizationRequested,
                &uiHost, [&] { uiHost.show(id); });
        VisualizerPlugin plugin;
        plugin.setCore(&core); QVERIFY(plugin.startPlugin());
        QVERIFY(uiHost.commitGeneration(id, 1, &plugin, PluginNavigationPlacement::MyMusic));
        QCOMPARE(mainPages.count(), 1); // Embedded routing overrides old metadata too.
        QCOMPARE(immersive.visualizationStack()->currentIndex(), 0);
        immersive.resize(1600,1000); immersive.showPage(); playback(core,true);
        auto* toggle = immersive.findChild<QPushButton*>(QStringLiteral("immersiveVisualizerToggle"));
        auto* canvas = plugin.widget()->findChild<VisualizerWidget*>();
        QVERIFY(toggle->isVisible());
        QCOMPARE(core.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        toggle->click(); QCoreApplication::processEvents();
        QCOMPARE(immersive.visualizationStack()->currentWidget(), plugin.widget());
        for (const QSize size : {QSize(1600,1000), QSize(1280,800), QSize(820,640)}) {
            immersive.resize(size); QCoreApplication::processEvents();
            QVERIFY(canvas->isVisible());
            QVERIFY(canvas->height() >= 280);
            auto* transport = immersive.findChild<QWidget*>(QStringLiteral("immersiveTransportBar"));
            QVERIFY(transport->isVisible());
            QVERIFY(immersive.rect().contains(QRect(transport->mapTo(&immersive, QPoint()), transport->size())));
        }
        for (quint64 session : {quint64(7), quint64(7), quint64(8)}) {
            playback(core,false,session); playback(core,true,session);
            core.events.publish(PluginEvents::MusicAudioFrame,audioFrame(session));
            QVERIFY(canvas->hasFreshFrame());
        }
        toggle->click();
        QVERIFY(!canvas->isAnimating());
        QCOMPARE(core.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        toggle->click();
        QCOMPARE(core.events.subscriberCount(PluginEvents::MusicAudioFrame), 1);
        QVERIFY(plugin.beginQuiesce(QDeadlineTimer(1000)));
        QVERIFY(uiHost.prepareForQuiesce(id,1));
        QVERIFY(uiHost.restoreGeneration(id,1));
        QVERIFY(plugin.resumeAfterRollback());
        playback(core,true,8);
        core.events.publish(PluginEvents::MusicAudioFrame,audioFrame(8));
        QVERIFY(canvas->hasFreshFrame());
        immersive.hidePage();
        QVERIFY(!canvas->isAnimating());
        QCOMPARE(core.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        immersive.showPage();
        QCOMPARE(core.events.subscriberCount(PluginEvents::MusicAudioFrame), 1);
        QVERIFY(uiHost.unmount(id));
        QVERIFY(!toggle->isVisible()); QVERIFY(!toggle->isChecked());
        QCOMPARE(immersive.visualizationStack()->currentIndex(), 0);
        QVERIFY(!plugin.widget());
        QCOMPARE(core.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
    }

    void embeddedCanvasFitsWithoutScrolling_data()
    {
        QTest::addColumn<QString>("themeId");
        QTest::addColumn<QSize>("size");
        for (const auto& theme : {"studio_light", "stage_dark", "cyberpunk"})
            for (const QSize size : {QSize(1280,800), QSize(960,640), QSize(820,560)})
                QTest::newRow(qPrintable(QStringLiteral("%1-%2x%3").arg(theme).arg(size.width()).arg(size.height())))
                    << QString::fromLatin1(theme) << size;
    }

    void embeddedCanvasFitsWithoutScrolling()
    {
        QFETCH(QString, themeId);
        QFETCH(QSize, size);
        QtMusicTheme::applyTheme(*qApp, QtMusicTheme::themeById(themeId));
        VisualizerHost core;
        QStackedWidget mainPages;
        mainPages.addWidget(new QWidget);
        ImmersivePlaybackPage immersive;
        PluginWidgetHost uiHost(&mainPages);
        const QString id = QStringLiteral("qt_music.visualizer");
        uiHost.registerPageTarget(id, immersive.visualizationStack());
        connect(&immersive, &ImmersivePlaybackPage::visualizationRequested,
                &uiHost, [&] { uiHost.show(id); });
        VisualizerPlugin plugin;
        plugin.setCore(&core);
        QVERIFY(plugin.startPlugin());
        QVERIFY(uiHost.commitGeneration(id, 1, &plugin, PluginNavigationPlacement::MyMusic));
        immersive.setVisualizerAvailable(true);
        immersive.resize(size);
        immersive.showPage();
        immersive.showVisualization();
        const QString output = qEnvironmentVariable("QTMUSIC_IMMERSIVE_REVIEW_DIR");
        auto* canvas = plugin.widget()->findChild<VisualizerWidget*>();
        QVERIFY(canvas);
        auto* settings = plugin.widget()->findChild<QPushButton*>(QStringLiteral("visualizerSettingsToggle"));
        QVERIFY(settings);
        for (int state = 0; state < 3; ++state) {
            settings->setChecked(state == 1);
            if (state == 2) {
                PlaybackSnapshot snapshot;
                snapshot.hasCurrent = true;
                snapshot.status = PlaybackStatus::Playing;
                snapshot.sessionId = 7;
                snapshot.currentItem.title = QStringLiteral("夜行 · Midnight Walk — 一段很长很长的歌名，用来确认播放信息不会挤占控制按钮");
                snapshot.currentItem.artist = QStringLiteral("音乐馆 / Acoustic Session");
                snapshot.durationMs = 245000;
                snapshot.positionMs = 83000;
                immersive.renderPlayback(snapshot);
                playback(core, true);
                core.events.publish(PluginEvents::MusicAudioFrame, audioFrame());
            }
            QTest::qWait(300);
            if (!output.isEmpty()) {
                QDir().mkpath(output);
                const QString suffix = state == 0 ? "" : state == 1 ? "-settings" : "-playing";
                QVERIFY(immersive.grab().save(QDir(output).filePath(QString::fromLatin1(QTest::currentDataTag()) + suffix + ".png")));
            }
            // Check every clipping ancestor, not merely the canvas's requested size.
            for (QWidget* ancestor = canvas->parentWidget(); ancestor; ancestor = ancestor->parentWidget())
                QVERIFY2(ancestor->rect().contains(QRect(canvas->mapTo(ancestor, QPoint()), canvas->size())),
                         qPrintable(QStringLiteral("Canvas clipped by %1 (%2)").arg(ancestor->objectName(), ancestor->metaObject()->className())));
            for (auto* scroll : plugin.widget()->findChildren<QScrollArea*>())
                QCOMPARE(scroll->verticalScrollBar()->maximum(), 0);
            if (auto* scroll = qobject_cast<QScrollArea*>(plugin.widget()))
                QCOMPARE(scroll->verticalScrollBar()->maximum(), 0);
            for (const char* name : {"immersiveBackButton", "immersiveTransportBar", "immersiveTrackMeta"}) {
                auto* region = immersive.findChild<QWidget*>(QString::fromLatin1(name));
                QVERIFY(region && region->isVisible());
                QVERIFY(immersive.rect().contains(QRect(region->mapTo(&immersive, QPoint()), region->size())));
            }
            auto* meta = immersive.findChild<QWidget*>(QStringLiteral("immersiveTrackMeta"));
            auto* transport = immersive.findChild<QWidget*>(QStringLiteral("immersiveTransportBar"));
            QVERIFY(!QRect(meta->mapTo(&immersive,QPoint()),meta->size()).intersects(
                     QRect(transport->mapTo(&immersive,QPoint()),transport->size())));
        }
        immersive.findChild<QPushButton*>(QStringLiteral("immersiveVisualizerToggle"))->click();
        QTest::qWait(300);
        if (!output.isEmpty())
            QVERIFY(immersive.grab().save(QDir(output).filePath(QString::fromLatin1(QTest::currentDataTag()) + "-lyrics.png")));
        QWidget* record = nullptr;
        for (auto* child : immersive.findChildren<QWidget*>())
            if (dynamic_cast<VinylRecordWidget*>(child)) { record = child; break; }
        QVERIFY(record && record->isVisible());
        for (QWidget* ancestor = record->parentWidget(); ancestor; ancestor = ancestor->parentWidget())
            QVERIFY2(ancestor->rect().contains(QRect(record->mapTo(ancestor, QPoint()), record->size())),
                     "Switching back to lyrics must also keep the record inside the player.");
        QVERIFY(uiHost.unmount(id));
    }

    void strongRippleHasAVisibleExpandingEdge()
    {
        VisualizerWidget canvas; canvas.resize(720,480); canvas.setMode(2);
        QPalette colors;
        colors.setColor(QPalette::Base,Qt::black); colors.setColor(QPalette::Highlight,Qt::black);
        colors.setColor(QPalette::LinkVisited,Qt::black); canvas.setPalette(colors);
        canvas.show(); canvas.setPlayback(7,true);
        auto frame=audioFrame();
        frame[QStringLiteral("rms")]=.28;
        frame[QStringLiteral("bands")]=QVariantList{.01,.01,.01,.01,.01,.01,.01,.01};
        QVariantList bed,attack;
        for (int i=0;i<32;++i) { bed.append(.01); attack.append(i<10?.15:.01); }
        frame[QStringLiteral("spectralMagnitudes")]=bed;
        for (int i=0;i<60;++i) {
            frame[QStringLiteral("timestampMs")]=i*33;
            frame[QStringLiteral("spectralMagnitudes")]=(i>0 && i%15==0)?attack:bed;
            canvas.setFrame(frame);
        }
        QTest::qWait(40);
        const auto brightPixels = [&](const QImage& image) {
            int count=0;
            for (int y=0;y<image.height();++y) for (int x=0;x<image.width();++x) {
                const qreal radius=std::hypot(x-360.0,y-240.0);
                if (radius>160 && radius<215 && image.pixelColor(x,y).red()>120) ++count;
            }
            return count;
        };
        const int before=brightPixels(canvas.grab().toImage());
        frame[QStringLiteral("timestampMs")]=1980;
        frame[QStringLiteral("spectralMagnitudes")]=attack; canvas.setFrame(frame);
        frame[QStringLiteral("timestampMs")]=2013;
        frame[QStringLiteral("spectralMagnitudes")]=bed; canvas.setFrame(frame);
        // Render timers can be delayed on busy desktops. Wait for the actual
        // expanding edge instead of assuming exactly 100 ms of animation ran.
        QTRY_VERIFY_WITH_TIMEOUT(brightPixels(canvas.grab().toImage())>before+100,600);
    }

    void realRockFeaturesProduceVisibleAccents_data()
    {
        QTest::addColumn<QString>("song");
        for (const QString& song : {QStringLiteral("shanhai"),QStringLiteral("dafengchui"),QStringLiteral("lanni")})
            QTest::newRow(qPrintable(song)) << song;
    }
    void realRockFeaturesProduceVisibleAccents()
    {
        QFETCH(QString,song);
        FeatureRows input;
        QVERIFY(input.load(QFINDTESTDATA(qPrintable(QStringLiteral("data/%1-rock-accents.csv.z").arg(song)))));
        VisualizerWidget canvas; canvas.setMode(2); canvas.resize(720,480); canvas.show();
        canvas.setPlayback(7,true);
        QSignalSpy hits(&canvas,&VisualizerWidget::rippleTriggered);
        qreal start=-1, lastHit=-1; int accents=0, strong=0;
        while (!input.atEnd()) {
            QVariantMap frame; qreal time;
            QVERIFY(input.next(time,frame));
            if (start<0) start=time;
            const int before=hits.count(); canvas.setFrame(frame);
            if (time>=start+2 && hits.count()>before) {
                ++accents;
                if (hits.last()[0].toDouble()>=.65) ++strong;
                if (lastHit>=0) QVERIFY(time-lastHit>=.19);
                lastHit=time;
            }
        }
        QVERIFY2(accents>=8,qPrintable(QStringLiteral("Only %1 accents for %2").arg(accents).arg(song)));
        QVERIFY(accents<=40); QVERIFY(strong>=6);
        canvas.setPlayback(7,false);
        const int before=hits.count(); canvas.setFrame(audioFrame());
        QCOMPARE(hits.count(),before); QVERIFY(!canvas.isAnimating());
    }

    void dancinRipplesAlignWithIndependentPcmKickReference()
    {
        QFile reference(QFINDTESTDATA("data/dancin-kick-reference.csv"));
        QVERIFY(reference.open(QFile::ReadOnly)); reference.readLine();
        QList<qreal> expected;
        while (!reference.atEnd()) expected.append(reference.readLine().split(',')[0].toDouble());
        FeatureRows input;
        QVERIFY(input.load(QFINDTESTDATA("data/dancin-beats.csv.z")));
        VisualizerWidget canvas; canvas.resize(720,480); canvas.show(); canvas.setPlayback(7,true);
        QSignalSpy ripples(&canvas,&VisualizerWidget::rippleTriggered);
        QList<qreal> actual;
        while (!input.atEnd()) {
            QVariantMap frame; qreal time;
            QVERIFY(input.next(time,frame));
            const int count=ripples.count(); canvas.setFrame(frame);
            if (time>=64 && count!=ripples.count()) {
                actual.append(time);
                QVERIFY(ripples.last()[0].toDouble()>=.65);
            }
        }
        // One-to-one match, not just a hit-count target; catches extra offbeats,
        // missed kicks and a stable but incorrectly phased visual metronome.
        QCOMPARE(actual.size(),expected.size());
        for (int i=0;i<expected.size();++i)
            QVERIFY2(std::abs(actual[i]-expected[i])<.08,
                qPrintable(QStringLiteral("Kick %1: %2, ripple %3").arg(i).arg(expected[i]).arg(actual[i])));
    }

    void auditRealMusicWhenProvided()
    {
        const QString input=qEnvironmentVariable("QTMUSIC_VISUALIZER_AUDIT_PCM");
        const QString output=qEnvironmentVariable("QTMUSIC_VISUALIZER_AUDIT_CSV");
        if (input.isEmpty() || output.isEmpty()) QSKIP("Optional real-song onset audit.");
        QFile pcmFile(input); QVERIFY(pcmFile.open(QFile::ReadOnly));
        QVERIFY(pcmFile.size()<128*1024*1024);
        const QByteArray bytes=pcmFile.readAll();
        QFile csv(output); QVERIFY(csv.open(QFile::WriteOnly));
        QTextStream out(&csv);
        out << "time,rms,peak,beat,confidence,hit";
        for (int b=0;b<32;++b) out << ",v" << b;
        for (int b=0;b<32;++b) out << ",a" << b;
        out << '\n';
        AudioAnalysis::AudioFrameAnalyzer analyzer;
        VisualizerOnsetDetector gate;
        int hits=0;
        for (qsizetype offset=0; offset+8192*2<=bytes.size(); offset+=6400) {
            AudioAnalysis::PcmFrame pcm;
            pcm.sessionId=7; pcm.sampleRate=48000; pcm.channels=2; pcm.sampleCount=8192;
            std::memcpy(pcm.samples.data(),bytes.constData()+offset,8192*2);
            const auto frame=analyzer.analyze(pcm);
            std::array<qreal,32> spectrum;
            std::copy(frame.spectralMagnitudes.begin(),frame.spectralMagnitudes.end(),spectrum.begin());
            const qreal hit=gate.process(spectrum,frame.rms,frame.peak,
                frame.beatStrength*frame.beatConfidence,1.0/30);
            if (hit>0) ++hits;
            out << offset/192000.0 << ',' << frame.rms << ',' << frame.peak << ','
                << frame.beatStrength << ',' << frame.beatConfidence << ',' << hit;
            for (float v:frame.visualBands) out << ',' << v;
            for (qreal v:spectrum) out << ',' << v;
            out << '\n';
        }
        qInfo() << "Audit hits:" << hits << "duration:" << bytes.size()/192000.0;
    }

    void renderMotionPreview()
    {
        const QString output = qEnvironmentVariable("QTMUSIC_VISUALIZER_MOTION_DIR");
        const QString input = qEnvironmentVariable("QTMUSIC_VISUALIZER_PCM");
        if (output.isEmpty() || input.isEmpty()) QSKIP("Optional real-PCM motion preview export.");
        QFile pcmFile(input); QVERIFY(pcmFile.open(QFile::ReadOnly));
        QVERIFY(pcmFile.size() <= 8*1024*1024);
        const QByteArray pcmBytes = pcmFile.readAll();
        const int frames = qMin(240, int(pcmBytes.size()/6400)-1);
        QVERIFY(frames >= 60);
        VisualizerHost host; VisualizerPlugin plugin;
        plugin.setCore(&host); QVERIFY(plugin.startPlugin());
        ImmersivePlaybackPage immersive;
        immersive.resize(960, 675);
        QStackedWidget mainPages;
        PluginWidgetHost uiHost(&mainPages);
        const QString id = QStringLiteral("qt_music.visualizer");
        uiHost.registerPageTarget(id, immersive.visualizationStack());
        connect(&immersive, &ImmersivePlaybackPage::visualizationRequested, &uiHost, [&] { uiHost.show(id); });
        QVERIFY(uiHost.mount(id, &plugin, PluginNavigationPlacement::Hidden));
        immersive.setVisualizerAvailable(true);
        immersive.showPage();
        immersive.findChild<QPushButton*>(QStringLiteral("immersiveVisualizerToggle"))->click();
        PlaybackSnapshot snapshot;
        snapshot.hasCurrent = true; snapshot.status = PlaybackStatus::Playing;
        snapshot.sessionId = 7;
        snapshot.durationMs = qEnvironmentVariableIntValue("QTMUSIC_VISUALIZER_PREVIEW_DURATION_MS");
        if (snapshot.durationMs<=0) snapshot.durationMs=251053;
        const int previewStart=qEnvironmentVariableIntValue("QTMUSIC_VISUALIZER_PREVIEW_START_MS");
        snapshot.currentItem.title = qEnvironmentVariable("QTMUSIC_VISUALIZER_PREVIEW_TITLE",QStringLiteral("粒子音浪"));
        snapshot.currentItem.artist = qEnvironmentVariable("QTMUSIC_VISUALIZER_PREVIEW_ARTIST",QStringLiteral("真实音频分析 · 效果预览"));
        immersive.renderPlayback(snapshot);
        ImmersiveLyricsSnapshot lyrics;
        lyrics.hasLyrics = true; lyrics.currentLine = qEnvironmentVariable("QTMUSIC_VISUALIZER_PREVIEW_CAPTION",QStringLiteral("让每一拍，化作眼前的星光"));
        immersive.renderLyrics(lyrics);
        QWidget* page = plugin.widget();
        QtMusicTheme::applyTheme(*qApp, QtMusicTheme::themeById(QStringLiteral("stage_dark")));
        auto* modes = page->findChild<QComboBox*>();
        auto* canvas = page->findChild<VisualizerWidget*>();
        for (int mode=2;mode<3;++mode) {
            const QString directory = QDir(output).filePath(QString::number(mode));
            QVERIFY(QDir().mkpath(directory));
            modes->setCurrentIndex(mode); canvas->setPlayback(0,false); playback(host,true);
            AudioAnalysis::AudioFrameAnalyzer analyzer;
            QList<QImage> shots; shots.reserve(frames);
            QElapsedTimer clock; clock.start();
            for (int i=0;i<frames;++i) {
                AudioAnalysis::PcmFrame pcm;
                pcm.sessionId=7; pcm.sampleRate=48000; pcm.channels=2; pcm.sampleCount=2048;
                std::memcpy(pcm.samples.data(),pcmBytes.constData()+i*6400,2048*sizeof(qint16));
                const auto analyzed = analyzer.analyze(pcm);
                QVariantMap frame = audioFrame();
                QVariantList coarse, detailed, magnitudes;
                for (float value:analyzed.bands) coarse.append(value);
                for (float value:analyzed.visualBands) detailed.append(value);
                for (float value:analyzed.spectralMagnitudes) magnitudes.append(value);
                frame[QStringLiteral("bands")]=coarse; frame[QStringLiteral("visualBands")]=detailed;
                frame[QStringLiteral("spectralMagnitudes")]=magnitudes;
                frame[QStringLiteral("timestampMs")]=i*1000/30;
                frame[QStringLiteral("rms")]=analyzed.rms; frame[QStringLiteral("peak")]=analyzed.peak;
                frame[QStringLiteral("beat")]=analyzed.beatStrength; frame[QStringLiteral("confidence")]=analyzed.beatConfidence;
                host.events.publish(PluginEvents::MusicAudioFrame,frame);
                snapshot.positionMs=previewStart+i*1000/30; immersive.renderPlayback(snapshot);
                QTest::qWait(qMax(1,int((i+1)*1000/30-clock.elapsed())));
                shots.append(immersive.grab().toImage());
            }
            qInfo() << "Preview playback elapsed ms:" << clock.elapsed() << "frames:" << frames;
            for (int i=0;i<shots.size();++i) {
                QVERIFY(shots[i].save(QDir(directory).filePath(QStringLiteral("%1.jpg").arg(i,4,10,QLatin1Char('0'))),"JPG",92));
                if (i==60) QVERIFY(shots[i].save(QDir(output).filePath(QStringLiteral("poster-%1.png").arg(mode))));
            }
        }
    }
    void themesLoadRenderAndKeepReadableText()
    {
        VisualizerHost host;
        VisualizerPlugin plugin;
        plugin.setCore(&host); QVERIFY(plugin.startPlugin());
        QWidget* page = plugin.widget();
        page->resize(880, 650); page->show();
        playback(host, true);
        page->findChild<QCheckBox*>()->setChecked(false);
        const QString previewDir = qEnvironmentVariable("QTMUSIC_VISUALIZER_PREVIEW_DIR");
        if (!previewDir.isEmpty()) QVERIFY(QDir().mkpath(previewDir));
        for (const QString& id : {QStringLiteral("midnight_forest"), QStringLiteral("warm_paper"),
                                  QStringLiteral("cyberpunk"), QStringLiteral("tavern_adventure")}) {
            QFile resource(QStringLiteral(":/styles/themes/%1.json").arg(id));
            QVERIFY(resource.open(QFile::ReadOnly));
            QCOMPARE(QJsonDocument::fromJson(resource.readAll()).object().value(QStringLiteral("id")).toString(), id);
            QVERIFY(QtMusicTheme::availableThemeIds().contains(id));
            const auto theme = QtMusicTheme::themeById(id);
            QCOMPARE(theme.id, id);
            for (const QColor& text : {theme.textColor, theme.textSecondaryColor}) {
                for (const QColor& surface : {theme.backgroundColor, theme.panelColor, theme.elevatedColor}) {
                    const double a = luminance(text), b = luminance(surface);
                    QVERIFY2((qMax(a, b) + .05) / (qMin(a, b) + .05) >= 4.5, qPrintable(id));
                }
            }
            QtMusicTheme::applyTheme(*qApp, theme);
            auto* canvas = page->findChild<VisualizerWidget*>();
            QCOMPARE(canvas->palette().color(QPalette::Highlight), theme.accentColor);
            for (int mode = 0; mode < 3; ++mode) {
                page->findChild<QComboBox*>()->setCurrentIndex(mode);
                host.events.publish(PluginEvents::MusicAudioFrame, audioFrame());
                QCoreApplication::processEvents();
                const QPixmap screenshot = page->grab();
                QVERIFY(!screenshot.isNull());
                if (!previewDir.isEmpty()) QVERIFY(screenshot.save(QDir(previewDir).filePath(QStringLiteral("%1-%2.png").arg(id).arg(mode))));
            }
        }
    }
};
QTEST_MAIN(VisualizerTest)
#include "tst_visualizer.moc"

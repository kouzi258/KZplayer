#include "startup/startupsplash.h"
#include "library_core/librarycore.h"
#include "user_data/userdatabootstrap.h"
#include "themeruntime.h"
#ifdef QTMUSIC_STARTUP_TEST_VLC
#include "vlcruntime.h"
#endif

#include <QApplication>
#include <QDir>
#include <QFontDatabase>
#include <QLabel>
#include <QIcon>
#include <QProgressBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimer>

#include <stdexcept>

class StartupSplashTest final : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        if (!qEnvironmentVariable("QTMUSIC_STARTUP_SCREENSHOT_DIR").isEmpty())
            QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/msyh.ttc"));
        QtMusicTheme::applyTheme(*qApp, QtMusicTheme::defaultTheme());
    }

    void smallAndLargeIconsKeepTransparentCorners()
    {
        const QIcon icon(QStringLiteral(":/images/QtMusic.ico"));
        for (int size : {16, 20, 24, 32, 40, 48, 64, 96, 128, 256}) {
            QVERIFY(icon.availableSizes().contains(QSize(size,size)));
            const QImage image = icon.pixmap(QSize(size,size),1.).toImage();
            QCOMPARE(image.size(),QSize(size,size));
            QCOMPARE(image.pixelColor(0,0).alpha(),0);
            QCOMPARE(image.pixelColor(size/2,size/2).alpha(),255);
        }
    }

    void keepsRecordAndGuiResponsiveDuringInitialization()
    {
        StartupSplash splash;
        splash.setBusyStage(QStringLiteral("正在准备播放组件"),
            QStringLiteral("首次启动需要初始化解码组件，请稍候。"));
        splash.show();
        auto* timer = splash.findChild<QTimer*>(QStringLiteral("startupAnimation"));
        QVERIFY(timer);
        QSignalSpy frames(timer, &QTimer::timeout);
        int heartbeats = 0;
        QTimer heartbeat;
        heartbeat.setInterval(10);
        connect(&heartbeat, &QTimer::timeout, &splash, [&]() { ++heartbeats; });
        heartbeat.start();
        const QString output = qEnvironmentVariable("QTMUSIC_STARTUP_SCREENSHOT_DIR");
        if (!output.isEmpty())
        {
            QVERIFY(QDir().mkpath(output));
            QTimer::singleShot(120, &splash, [&splash, output]() {
                splash.grab().save(QDir(output).filePath(QStringLiteral("startup-busy.png")));
            });
        }
        bool ranOnWorker = false;
        const QString error = splash.runBackgroundTask([&]() {
            ranOnWorker = QThread::currentThread() != qApp->thread();
            QThread::msleep(280);
        });
        QVERIFY(error.isEmpty());
        QVERIFY(ranOnWorker);
        QVERIFY(heartbeats >= 3);
        if (timer->isActive()) QVERIFY(frames.count() >= 2);
        const auto oldMotion = qApp->property("qtMusicReducedMotion");
        qApp->setProperty("qtMusicReducedMotion",true);
        QVERIFY(!timer->isActive());
        qApp->setProperty("qtMusicReducedMotion",oldMotion);
        auto* progress = splash.findChild<QProgressBar*>(QStringLiteral("startupProgress"));
        QCOMPARE(progress->minimum(), 0);
        QCOMPARE(progress->maximum(), 0);
        splash.setStage(68, QStringLiteral("正在准备音乐服务"));
        QCOMPARE(progress->maximum(), 100);
        QCOMPARE(progress->value(), 68);
        splash.setStage(50, QStringLiteral("保持已完成的进度"));
        QCOMPARE(progress->value(), 68);
        if (!output.isEmpty())
            QVERIFY(splash.grab().save(QDir(output).filePath(QStringLiteral("startup-progress.png"))));
    }

#ifdef QTMUSIC_STARTUP_TEST_VLC
    void prewarmsRealPlaybackEngineAndReusesTheInstance()
    {
        if (qEnvironmentVariableIsSet("QtMusic_DISABLE_VLC")
            || qEnvironmentVariableIsSet("QT_MUSIC_DISABLE_VLC"))
            QSKIP("Playback engine disabled by the caller");
        const QString pluginPath = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("plugins"));
        if (qEnvironmentVariableIsEmpty("VLC_PLUGIN_PATH") && QDir(pluginPath).exists())
            qputenv("VLC_PLUGIN_PATH", pluginPath.toUtf8());
        StartupSplash splash;
        splash.setBusyStage(QStringLiteral("正在准备播放组件"));
        splash.show();
        libvlc_instance_t* instance = nullptr;
        bool ranOnWorker = false;
        QVERIFY(splash.runBackgroundTask([&]() {
            ranOnWorker = QThread::currentThread() != qApp->thread();
            instance = qtMusicVlcInstance();
        }).isEmpty());
        QVERIFY(ranOnWorker);
        QVERIFY(instance);
        QCOMPARE(qtMusicVlcInstance(), instance);
    }
#endif

    void joinsFailedTaskAndAllowsTheNextStage()
    {
        StartupSplash splash;
        const QString error = splash.runBackgroundTask([]() {
            throw std::runtime_error("controlled startup failure");
        });
        QCOMPARE(error, QStringLiteral("controlled startup failure"));
        QVERIFY(splash.runBackgroundTask([]() {}).isEmpty());
        splash.show();
        QWidget mainWindow;
        splash.complete(&mainWindow);
        QVERIFY(mainWindow.isVisible());
        QTRY_VERIFY(!splash.isVisible());
        QVERIFY(!splash.findChild<QTimer*>(QStringLiteral("startupAnimation"))->isActive());
        QCOMPARE(splash.findChild<QProgressBar*>()->value(), 100);
    }

    void opensUserDataAndLibraryOnWorkerThenUsesThemOnGuiThread()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        StartupSplash splash;
        UserDataBootstrap bootstrap;
        UserDataBootstrapOptions options;
        options.applicationDirectory = directory.path();
        options.workingDirectory = directory.path();
        options.standardDataRoot = directory.filePath(QStringLiteral("standard"));
        options.arguments = {QStringLiteral("--portable")};
        UserDataBootstrapResult result;
        QVERIFY(splash.runBackgroundTask([&]() { result = bootstrap.prepare(options); }).isEmpty());
        QVERIFY2(result.mayStart(), qPrintable(result.message));
        UserDataBootstrap competing;
        QCOMPARE(competing.prepare(options).status, UserDataBootstrapStatus::InUse);

        LibraryCore library;
        LibraryOpenOptions libraryOptions;
        libraryOptions.databasePath = QDir(result.paths.databaseDirectory).filePath(QStringLiteral("library.db"));
        LibraryOpenResult opened;
        QVERIFY(splash.runBackgroundTask([&]() { opened = library.open(libraryOptions); }).isEmpty());
        QVERIFY2(opened.isReady(), qPrintable(opened.message));
        QVERIFY(library.isReady());
        QString error;
        QVERIFY(library.tracks(LibraryView::Local, &error).isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
};

QTEST_MAIN(StartupSplashTest)
#include "tst_startupsplash.moc"

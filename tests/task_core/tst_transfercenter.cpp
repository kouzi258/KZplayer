#include "downloadpage.h"
#include "themeruntime.h"
#include "audio_output/audiooutputsettingsstore.h"
#include "runtimeconfig.h"
#include "user_data/applicationpaths.h"
#include <QDialog>
#include <QProcess>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QListWidget>
#include <QFontDatabase>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QtTest>

class TransferCenterTest final : public QObject
{
    Q_OBJECT
private slots:
    void portableSettings()
    {
        const auto dir = qEnvironmentVariable("QTMUSIC_PORTABLE_FIXTURE");
        if (dir.isEmpty()) {
            // Use a disposable copy, never a flag in the shared build directory.
            QTemporaryDir fixture;
            QVERIFY(fixture.isValid());
            const auto package = fixture.filePath("test package");
            QVERIFY(QDir().mkpath(package));
            QSettings host(fixture.filePath("config.ini"), QSettings::IniFormat);
            host.setValue("MediaCache/RootPath", fixture.filePath("other-cache"));
            host.sync();
            QFile flag(QDir(package).filePath("portable.flag"));
            QVERIFY(flag.open(QIODevice::WriteOnly));
            flag.close();
            const auto exe = QCoreApplication::applicationFilePath();
            const auto copy = QDir(package).filePath(QFileInfo(exe).fileName());
            QVERIFY(QFile::copy(exe, copy));
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("QTMUSIC_PORTABLE_FIXTURE", package);
            env.insert("PATH", QCoreApplication::applicationDirPath() + QDir::listSeparator() + env.value("PATH"));
            QProcess probe;
            probe.setProcessEnvironment(env);
            probe.setWorkingDirectory(fixture.path());
            probe.setProcessChannelMode(QProcess::MergedChannels);
            probe.start(copy, {"portableSettings", "-o", "result.txt,txt"});
            QVERIFY2(probe.waitForFinished(20000), qPrintable(probe.errorString()));
            QFile report(fixture.filePath("result.txt"));
            QVERIFY2(report.open(QIODevice::ReadOnly), probe.readAll().constData());
            QVERIFY2(probe.exitStatus() == QProcess::NormalExit && !probe.exitCode(), report.readAll().constData());
            host.sync();
            QVERIFY(!host.contains("Lan/PreferredQualityProfile"));
            return;
        }

        const QDir package(dir);
        QCOMPARE(package.absolutePath(), QCoreApplication::applicationDirPath());
        QVERIFY(package.exists("portable.flag"));
        const QDir data(package.filePath("data"));
        QCOMPARE(QtMusicPaths::packageCandidates("app_plugins"), QStringList{package.filePath("app_plugins")});
        const QStringList music{package.filePath("musics"), package.filePath("MUSIC")};
        QCOMPARE(QtMusicPaths::musicDirectories(dir, true), music);
        QVERIFY(!package.exists("musics"));
        QtMusicRuntime::loadRuntimeConfig();
        QCOMPARE(QtMusicRuntime::mediaCacheConfig().rootPath, data.filePath("cache/media"));
        QCOMPARE(QtMusicPaths::writableLocation(QStandardPaths::CacheLocation), data.filePath("cache"));
        QCOMPARE(AudioOutputSettingsStore().settingsPath(), data.filePath("config/preferences.ini"));
        QCOMPARE(QtMusicTheme::themeOverrideDirectory(), data.filePath("styles/themes"));
        QVERIFY(QtMusicRuntime::setLanPreferredQualityProfile("high"));
        QVERIFY(package.exists("config.ini"));
        QSettings local(package.filePath("config.ini"), QSettings::IniFormat);
        local.setValue("MediaCache/RootPath", package.filePath("custom"));
        local.sync();
        QtMusicRuntime::loadRuntimeConfig();
        QCOMPARE(QtMusicRuntime::mediaCacheConfig().rootPath, package.filePath("custom"));

        const auto file = data.filePath("config/transfer.ini");
        QSettings limits(file, QSettings::IniFormat);
        limits.setValue("transfer/downloadKiB", 111);
        limits.sync();
        DownloadPage page;
        QSignalSpy changes(&page, &DownloadPage::limitsChanged);
        page.applySettings();
        QCOMPARE(changes.takeFirst().at(2).toInt(), 111);
        for (auto* button : page.findChildren<QPushButton*>()) {
            if (button->text() != QStringLiteral("设置")) continue;
            QTimer::singleShot(0, &page, [&page] {
                auto* dialog = page.findChild<QDialog*>();
                if (!dialog) return;
                const auto spins = dialog->findChildren<QSpinBox*>();
                for (auto* spin : spins)
                    if (spin->value() == 111) spin->setValue(222);
                dialog->accept();
            });
            button->click();
            break;
        }
        limits.sync();
        QCOMPARE(limits.value("transfer/downloadKiB").toInt(), 222);
    }

    void mixedQueue()
    {
#ifdef Q_OS_WIN
        QFontDatabase::addApplicationFont(QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/msyh.ttc"));
        QFontDatabase::addApplicationFont(QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/msyhbd.ttc"));
#endif
        ThemeRuntime::instance().apply(*qApp,QtMusicTheme::defaultTheme());
        DownloadPage page;
        page.resize(860,610);
        page.setDownloadDirectory("D:/Music");
        page.show();
        auto* list = page.findChild<QListWidget*>("transferList");
        QVERIFY(list);
        QSignalSpy changes(&page,&DownloadPage::actionRequested);
        page.updateRow({"a", "晚风  ·  湖畔乐队", "D:/Music/晚风.flac", "running", {}, false, 0, 32000000, 0});
        page.updateRow({"b", "Morning Light.mp3", "D:/Music/Morning Light.mp3", "uploading", {}, true, 0, 9400000, 0});
        page.updateRow({"c", "雨后  ·  林间", "D:/Music/雨后.wav", "paused", {}, false, 20000000, 40000000, .5});
        page.updateRow({"d", "远山.flac", "D:/Music/远山.flac", "failed", "已达到今日上传限额", true, 0, 28100000, 0});
        page.updateRow({"e", "蓝调时刻  ·  North", "D:/Music/蓝调时刻.flac", "succeeded", {}, false, 19000000, 19000000, 1});
        QTRY_VERIFY(list->isVisible());
        QTest::qWait(410);
        page.updateRow({"a", "晚风  ·  湖畔乐队", "D:/Music/晚风.flac", "running", {}, false, 21000000, 32000000, .65625});
        page.updateRow({"b", "Morning Light.mp3", "D:/Music/Morning Light.mp3", "uploading", {}, true, 2400000, 9400000, .255});
        QCOMPARE(list->count(),5);
        const auto folder = qEnvironmentVariable("QTMUSIC_TRANSFER_PREVIEW");
        if (!folder.isEmpty())
        {
            QTest::qWait(180);
            QVERIFY(page.grab().save(folder+"/transfers.png"));
            ThemeRuntime::instance().apply(*qApp,QtMusicTheme::themeById("stage_dark"));
            page.resize(690,480);
            QCoreApplication::processEvents();
            QVERIFY(page.grab().save(folder+"/transfers-dark.png"));
        }
        const auto rect = list->visualItemRect(list->item(0));
        QTest::mouseClick(list->viewport(),Qt::LeftButton,{},QPoint(rect.right()-95,rect.center().y()));
        QCOMPARE(changes.size(),1);
        QCOMPARE(changes.at(0).at(2).toString(),QString("pause"));
        auto* search = page.findChild<QLineEdit*>();
        QVERIFY(search);
        search->setText("远山");
        QVERIFY(list->item(0)->isHidden());
        QVERIFY(!list->item(3)->isHidden());
        auto* menu = page.findChild<QMenu*>();
        QVERIFY(menu);
        menu->actions().at(2)->trigger();
        QCOMPARE(changes.size(),2);
        QCOMPARE(changes.at(1).at(0).toString(),QString("d"));
        QCOMPARE(changes.at(1).at(2).toString(),QString("retry"));
        page.resetUploads();
        QCOMPARE(list->count(),3);
        page.removeRow("a");
        QCOMPARE(list->count(),2);
    }
};

QTEST_MAIN(TransferCenterTest)
#include "tst_transfercenter.moc"

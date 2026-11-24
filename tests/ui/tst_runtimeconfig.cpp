#include "runtimeconfig.h"
#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

class RuntimeConfigTest : public QObject
{
    Q_OBJECT
private slots:
    void failedSaveKeepsEffectiveQuality()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto previousDir = QDir::currentPath();
        const bool wasSet = qEnvironmentVariableIsSet("QtMusic_LAN_PREFERRED_QUALITY");
        const auto previous = qgetenv("QtMusic_LAN_PREFERRED_QUALITY");
        const auto restore = qScopeGuard([&] {
            QDir::setCurrent(previousDir);
            if (wasSet) qputenv("QtMusic_LAN_PREFERRED_QUALITY", previous);
            else qunsetenv("QtMusic_LAN_PREFERRED_QUALITY");
        });
        QVERIFY(QDir::setCurrent(temporary.path()));
        const auto path = temporary.filePath("config.ini");
        { QSettings settings(path, QSettings::IniFormat); settings.setValue("Lan/PreferredQualityProfile", "auto"); settings.sync(); }
        qputenv("QtMusic_LAN_PREFERRED_QUALITY", "auto");
        QtMusicRuntime::loadRuntimeConfig();
        QVERIFY(QtMusicRuntime::setLanPreferredQualityProfile("high"));
        QCOMPARE(QtMusicRuntime::lanPreferredQualityProfile(), QString("high"));
        { QSettings saved(path, QSettings::IniFormat); QCOMPARE(saved.value("Lan/PreferredQualityProfile").toString(), QString("high")); }
        // A directory at the file path reliably prevents writing, also on Windows.
        QVERIFY(QFile::remove(path));
        QVERIFY(QDir().mkdir(path));
        QVERIFY(!QtMusicRuntime::setLanPreferredQualityProfile("data-saver"));
        QCOMPARE(QtMusicRuntime::lanPreferredQualityProfile(), QString("high"));
    }
};
QTEST_GUILESS_MAIN(RuntimeConfigTest)
#include "tst_runtimeconfig.moc"

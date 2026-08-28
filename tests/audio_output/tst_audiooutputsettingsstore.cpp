#include "audio_output/audiooutputsettingsstore.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

class AudioOutputSettingsStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void defaultsToNoSelectionAndManualFallback();
    void roundTripsConcreteSelection();
    void distinguishesSystemDefaultFromNoSelection();
    void rejectsInvalidSelection();
};

void AudioOutputSettingsStoreTest::defaultsToNoSelectionAndManualFallback()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    AudioOutputSettingsStore store(
        directory.filePath(QStringLiteral("preferences.ini")));

    const AudioOutputPreference preference = store.load();
    QVERIFY(!preference.confirmedSelection.isValid());
    QVERIFY(!preference.autoFallback);
}

void AudioOutputSettingsStoreTest::roundTripsConcreteSelection()
{
    QTemporaryDir directory;
    const QString path =
        directory.filePath(QStringLiteral("preferences.ini"));
    AudioOutputSettingsStore store(path);
    const AudioOutputKey expected{
        QStringLiteral("mmdevice"),
        QStringLiteral("speaker-id"),
        false
    };

    QVERIFY(store.saveConfirmedSelection(
        expected,
        QStringLiteral("Speakers")));
    QVERIFY(store.saveAutomaticFallback(true));

    const AudioOutputPreference preference = store.load();
    QCOMPARE(preference.confirmedSelection, expected);
    QCOMPARE(preference.lastDisplayName, QStringLiteral("Speakers"));
    QVERIFY(preference.autoFallback);
}

void AudioOutputSettingsStoreTest::distinguishesSystemDefaultFromNoSelection()
{
    QTemporaryDir directory;
    AudioOutputSettingsStore store(
        directory.filePath(QStringLiteral("preferences.ini")));

    QVERIFY(store.saveConfirmedSelection(
        AudioOutputKey::systemDefaultKey(),
        QStringLiteral("系统默认输出")));
    const AudioOutputPreference preference = store.load();
    QVERIFY(preference.confirmedSelection.isValid());
    QVERIFY(preference.confirmedSelection.systemDefault);
}

void AudioOutputSettingsStoreTest::rejectsInvalidSelection()
{
    QTemporaryDir directory;
    AudioOutputSettingsStore store(
        directory.filePath(QStringLiteral("preferences.ini")));
    QString errorText;

    QVERIFY(!store.saveConfirmedSelection({}, {}, &errorText));
    QVERIFY(!errorText.isEmpty());
}

QTEST_MAIN(AudioOutputSettingsStoreTest)
#include "tst_audiooutputsettingsstore.moc"

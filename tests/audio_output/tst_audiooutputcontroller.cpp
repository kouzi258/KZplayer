#include "audio_output/audiooutputcontroller.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class FakeAudioOutputBackend final : public IAudioOutputBackend
{
    Q_OBJECT

public:
    explicit FakeAudioOutputBackend(QObject* parent = nullptr)
        : IAudioOutputBackend(parent)
    {
    }

    QVector<AudioOutputDevice> enumerateDevices(
        QString* errorString) override
    {
        if (errorString)
        {
            *errorString = enumerationError;
        }
        return devices;
    }

    bool hasActivePlayer() const override
    {
        return activePlayer;
    }

    AudioOutputKey actualOutput() const override
    {
        return actual;
    }

    void setPreferredOutput(const AudioOutputKey& key) override
    {
        preferred = key;
    }

    AudioOutputApplyResult applyToActivePlayer(
        const AudioOutputKey& key,
        QString* errorString) override
    {
        lastApplied = key;
        if (errorString)
        {
            *errorString = applyError;
        }
        return applyResult;
    }

    void confirm(const AudioOutputKey& key)
    {
        actual = key;
        emit actualOutputChanged(key);
    }

    QVector<AudioOutputDevice> devices;
    AudioOutputKey actual;
    AudioOutputKey preferred;
    AudioOutputKey lastApplied;
    QString enumerationError;
    QString applyError;
    AudioOutputApplyResult applyResult =
        AudioOutputApplyResult::Pending;
    bool activePlayer = false;
};

class FakeAudioOutputSessionSwitcher final
    : public IAudioOutputSessionSwitcher
{
    Q_OBJECT

public:
    explicit FakeAudioOutputSessionSwitcher(QObject* parent = nullptr)
        : IAudioOutputSessionSwitcher(parent)
    {
    }

    void switchOutput(quint64 transactionId,
                      const AudioOutputKey& target,
                      const AudioOutputKey& previous) override
    {
        lastTransactionId = transactionId;
        lastTarget = target;
        lastPrevious = previous;
    }

    void pauseForUnavailableOutput() override
    {
        ++pauseCount;
    }

    quint64 lastTransactionId = 0;
    AudioOutputKey lastTarget;
    AudioOutputKey lastPrevious;
    int pauseCount = 0;
};

class AudioOutputControllerTest : public QObject
{
    Q_OBJECT

private slots:
    void refreshAddsSystemDefaultAndDeduplicates();
    void sameModuleWaitsForBackendConfirmation();
    void crossModuleWaitsForPlaybackTransaction();
    void failedCrossModuleRestoresPreviousPreference();
    void removedDevicePausesByDefault();
    void removedDeviceFallsBackAfterOptIn();
};

namespace
{
AudioOutputDevice device(const QString& module,
                         const QString& id,
                         const QString& name)
{
    return AudioOutputDevice{
        AudioOutputKey{module, id, false},
        name,
        module,
        true
    };
}

std::unique_ptr<AudioOutputSettingsStore> temporaryStore(
    const QTemporaryDir& directory)
{
    return std::make_unique<AudioOutputSettingsStore>(
        directory.filePath(QStringLiteral("preferences.ini")));
}
}

void AudioOutputControllerTest::refreshAddsSystemDefaultAndDeduplicates()
{
    QTemporaryDir directory;
    FakeAudioOutputBackend backend;
    FakeAudioOutputSessionSwitcher switcher;
    backend.devices = {
        device(QStringLiteral("mmdevice"),
               QStringLiteral("speaker"),
               QStringLiteral("Speakers")),
        device(QStringLiteral("mmdevice"),
               QStringLiteral("speaker"),
               QStringLiteral("Duplicate"))
    };
    AudioOutputController controller(
        &backend,
        &switcher,
        temporaryStore(directory));

    controller.initialize();
    QCoreApplication::processEvents();

    const AudioOutputSnapshot snapshot =
        controller.audioOutputSnapshot();
    QCOMPARE(snapshot.devices.size(), 2);
    QVERIFY(snapshot.devices.constFirst().key.systemDefault);
    QCOMPARE(snapshot.state, AudioOutputState::Ready);
}

void AudioOutputControllerTest::sameModuleWaitsForBackendConfirmation()
{
    QTemporaryDir directory;
    FakeAudioOutputBackend backend;
    FakeAudioOutputSessionSwitcher switcher;
    const AudioOutputDevice speakers = device(
        QStringLiteral("mmdevice"),
        QStringLiteral("speaker"),
        QStringLiteral("Speakers"));
    const AudioOutputDevice headset = device(
        QStringLiteral("mmdevice"),
        QStringLiteral("headset"),
        QStringLiteral("Headset"));
    backend.devices = {speakers, headset};
    backend.activePlayer = true;
    backend.actual = speakers.key;
    AudioOutputController controller(
        &backend,
        &switcher,
        temporaryStore(directory));
    controller.initialize();
    QCoreApplication::processEvents();

    controller.selectAudioOutput(headset.key);
    QCOMPARE(controller.audioOutputSnapshot().state,
             AudioOutputState::Applying);
    QCOMPARE(backend.lastApplied, headset.key);

    backend.confirm(headset.key);
    QCOMPARE(controller.audioOutputSnapshot().state,
             AudioOutputState::Ready);
    QCOMPARE(controller.audioOutputSnapshot().applied,
             headset.key);
}

void AudioOutputControllerTest::crossModuleWaitsForPlaybackTransaction()
{
    QTemporaryDir directory;
    FakeAudioOutputBackend backend;
    FakeAudioOutputSessionSwitcher switcher;
    const AudioOutputDevice speakers = device(
        QStringLiteral("mmdevice"),
        QStringLiteral("speaker"),
        QStringLiteral("Speakers"));
    const AudioOutputDevice castDevice = device(
        QStringLiteral("cast"),
        QStringLiteral("living-room"),
        QStringLiteral("Living Room"));
    backend.devices = {speakers, castDevice};
    backend.activePlayer = true;
    backend.actual = speakers.key;
    AudioOutputController controller(
        &backend,
        &switcher,
        temporaryStore(directory));
    controller.initialize();
    QCoreApplication::processEvents();

    controller.selectAudioOutput(castDevice.key);
    const quint64 transactionId = switcher.lastTransactionId;
    QVERIFY(transactionId != 0);

    backend.confirm(castDevice.key);
    QCOMPARE(controller.audioOutputSnapshot().state,
             AudioOutputState::Applying);

    emit switcher.switchCompleted(transactionId,
                                  castDevice.key,
                                  true,
                                  {});
    QCOMPARE(controller.audioOutputSnapshot().state,
             AudioOutputState::Ready);
    QCOMPARE(controller.audioOutputSnapshot().applied,
             castDevice.key);
}

void AudioOutputControllerTest::failedCrossModuleRestoresPreviousPreference()
{
    QTemporaryDir directory;
    FakeAudioOutputBackend backend;
    FakeAudioOutputSessionSwitcher switcher;
    const AudioOutputDevice speakers = device(
        QStringLiteral("mmdevice"),
        QStringLiteral("speaker"),
        QStringLiteral("Speakers"));
    const AudioOutputDevice castDevice = device(
        QStringLiteral("cast"),
        QStringLiteral("living-room"),
        QStringLiteral("Living Room"));
    backend.devices = {speakers, castDevice};
    backend.activePlayer = true;
    backend.actual = speakers.key;
    AudioOutputController controller(
        &backend,
        &switcher,
        temporaryStore(directory));
    controller.initialize();
    QCoreApplication::processEvents();

    controller.selectAudioOutput(castDevice.key);
    const quint64 transactionId = switcher.lastTransactionId;
    backend.confirm(castDevice.key);
    emit backend.playerCreated();
    emit switcher.switchCompleted(
        transactionId,
        castDevice.key,
        false,
        QStringLiteral("reopen failed"));

    QCOMPARE(controller.audioOutputSnapshot().state,
             AudioOutputState::Failed);
    QCOMPARE(controller.audioOutputSnapshot().desired,
             speakers.key);
    QCOMPARE(backend.preferred, speakers.key);
}

void AudioOutputControllerTest::removedDevicePausesByDefault()
{
    QTemporaryDir directory;
    FakeAudioOutputBackend backend;
    FakeAudioOutputSessionSwitcher switcher;
    const AudioOutputDevice speakers = device(
        QStringLiteral("mmdevice"),
        QStringLiteral("speaker"),
        QStringLiteral("Speakers"));
    backend.devices = {speakers};
    backend.actual = speakers.key;
    AudioOutputController controller(
        &backend,
        &switcher,
        temporaryStore(directory));
    controller.initialize();
    QCoreApplication::processEvents();

    backend.devices.clear();
    controller.refreshAudioOutputs();
    QCoreApplication::processEvents();

    QCOMPARE(switcher.pauseCount, 1);
    QCOMPARE(controller.audioOutputSnapshot().state,
             AudioOutputState::Unavailable);
}

void AudioOutputControllerTest::removedDeviceFallsBackAfterOptIn()
{
    QTemporaryDir directory;
    FakeAudioOutputBackend backend;
    FakeAudioOutputSessionSwitcher switcher;
    const AudioOutputDevice speakers = device(
        QStringLiteral("mmdevice"),
        QStringLiteral("speaker"),
        QStringLiteral("Speakers"));
    backend.devices = {speakers};
    backend.actual = speakers.key;
    backend.activePlayer = true;
    AudioOutputController controller(
        &backend,
        &switcher,
        temporaryStore(directory));
    controller.initialize();
    QCoreApplication::processEvents();
    controller.setAutomaticFallback(true);

    backend.devices.clear();
    controller.refreshAudioOutputs();
    QCoreApplication::processEvents();

    QCOMPARE(switcher.pauseCount, 0);
    QVERIFY(switcher.lastTarget.systemDefault);
    QVERIFY(switcher.lastTransactionId != 0);
}

QTEST_MAIN(AudioOutputControllerTest)
#include "tst_audiooutputcontroller.moc"

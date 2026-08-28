#ifndef AUDIOOUTPUTCONTROLLER_H
#define AUDIOOUTPUTCONTROLLER_H

#include "audiooutputsettingsstore.h"
#include "iaudiooutputbackend.h"
#include "iaudiooutputsessionswitcher.h"
#include "interface/IAudioOutputService.h"

#include <memory>

class QTimer;

class AudioOutputController final : public QObject,
                                    public IAudioOutputService
{
    Q_OBJECT
    Q_INTERFACES(IAudioOutputService)

public:
    AudioOutputController(
        IAudioOutputBackend* backend,
        IAudioOutputSessionSwitcher* sessionSwitcher,
        std::unique_ptr<AudioOutputSettingsStore> settingsStore,
        QObject* parent = nullptr);
    ~AudioOutputController() override;

    void initialize();
    void shutdown();

    AudioOutputSnapshot audioOutputSnapshot() const override;
    void refreshAudioOutputs() override;
    void selectAudioOutput(const AudioOutputKey& key) override;
    void setAutomaticFallback(bool enabled) override;
    QMetaObject::Connection observeAudioOutput(
        QObject* context,
        std::function<void(const AudioOutputSnapshot&)> observer) override;

signals:
    void audioOutputSnapshotChanged(
        const AudioOutputSnapshot& snapshot);
    void audioOutputAttentionRequired(const QString& message);

private slots:
    void performRefresh();
    void onActualOutputChanged(const AudioOutputKey& key);
    void onPlayerCreated();
    void onSwitchCompleted(quint64 transactionId,
                           const AudioOutputKey& applied,
                           bool success,
                           const QString& errorText);
    void onConfirmationTimeout();

private:
    bool containsDevice(const AudioOutputKey& key) const;
    bool sameModule(const AudioOutputKey& left,
                    const AudioOutputKey& right) const;
    QString displayNameFor(const AudioOutputKey& key) const;
    void beginSelection(const AudioOutputKey& key);
    void applyDesiredToActivePlayer();
    void confirmSelection(const AudioOutputKey& key);
    void failSelection(const QString& errorText);
    void handleUnavailableSelectedDevice();
    void publishSnapshot();

    IAudioOutputBackend* m_backend;
    IAudioOutputSessionSwitcher* m_sessionSwitcher;
    std::unique_ptr<AudioOutputSettingsStore> m_settingsStore;
    QTimer* m_confirmationTimer;
    AudioOutputSnapshot m_snapshot;
    AudioOutputKey m_pendingTarget;
    AudioOutputKey m_previousConfirmed;
    quint64 m_pendingTransactionId = 0;
    quint64 m_nextTransactionId = 1;
    bool m_initialized = false;
    bool m_shutdown = false;
    bool m_refreshQueued = false;
};

#endif // AUDIOOUTPUTCONTROLLER_H

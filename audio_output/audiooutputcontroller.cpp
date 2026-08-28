#include "audiooutputcontroller.h"

#include <QSet>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace
{
constexpr int DeviceConfirmationTimeoutMs = 2500;

AudioOutputDevice systemDefaultDevice()
{
    AudioOutputDevice device;
    device.key = AudioOutputKey::systemDefaultKey();
    device.displayName = QStringLiteral("系统默认输出");
    device.moduleDisplayName = QStringLiteral("系统");
    return device;
}
}

AudioOutputController::AudioOutputController(
    IAudioOutputBackend* backend,
    IAudioOutputSessionSwitcher* sessionSwitcher,
    std::unique_ptr<AudioOutputSettingsStore> settingsStore,
    QObject* parent)
    : QObject(parent)
    , m_backend(backend)
    , m_sessionSwitcher(sessionSwitcher)
    , m_settingsStore(std::move(settingsStore))
    , m_confirmationTimer(new QTimer(this))
{
    Q_ASSERT(m_backend);
    Q_ASSERT(m_sessionSwitcher);
    Q_ASSERT(m_settingsStore);

    qRegisterMetaType<AudioOutputKey>();
    qRegisterMetaType<AudioOutputSnapshot>();

    m_confirmationTimer->setSingleShot(true);
    m_confirmationTimer->setInterval(DeviceConfirmationTimeoutMs);

    connect(m_backend,
            &IAudioOutputBackend::actualOutputChanged,
            this,
            &AudioOutputController::onActualOutputChanged);
    connect(m_backend,
            &IAudioOutputBackend::playerCreated,
            this,
            &AudioOutputController::onPlayerCreated);
    connect(m_sessionSwitcher,
            &IAudioOutputSessionSwitcher::switchCompleted,
            this,
            &AudioOutputController::onSwitchCompleted);
    connect(m_confirmationTimer,
            &QTimer::timeout,
            this,
            &AudioOutputController::onConfirmationTimeout);
}

AudioOutputController::~AudioOutputController()
{
    shutdown();
}

void AudioOutputController::initialize()
{
    if (m_initialized || m_shutdown)
    {
        return;
    }
    m_initialized = true;

    QString errorText;
    const AudioOutputPreference preference =
        m_settingsStore->load(&errorText);
    m_snapshot.autoFallback = preference.autoFallback;
    m_snapshot.desired = preference.confirmedSelection;
    if (m_snapshot.desired.isValid())
    {
        m_backend->setPreferredOutput(m_snapshot.desired);
    }
    if (!errorText.isEmpty())
    {
        m_snapshot.catalogStale = true;
        m_snapshot.errorText = errorText;
    }
    refreshAudioOutputs();
}

void AudioOutputController::shutdown()
{
    if (m_shutdown)
    {
        return;
    }
    m_shutdown = true;
    m_refreshQueued = false;
    m_pendingTransactionId = 0;
    m_confirmationTimer->stop();
    disconnect(m_backend, nullptr, this, nullptr);
    disconnect(m_sessionSwitcher, nullptr, this, nullptr);
}

AudioOutputSnapshot AudioOutputController::audioOutputSnapshot() const
{
    return m_snapshot;
}

void AudioOutputController::refreshAudioOutputs()
{
    if (m_shutdown || m_refreshQueued)
    {
        return;
    }

    m_refreshQueued = true;
    if (m_snapshot.state != AudioOutputState::Applying)
    {
        m_snapshot.state = AudioOutputState::Refreshing;
    }
    publishSnapshot();
    QTimer::singleShot(0,
                       this,
                       &AudioOutputController::performRefresh);
}

void AudioOutputController::selectAudioOutput(
    const AudioOutputKey& key)
{
    if (m_shutdown)
    {
        return;
    }
    if (m_snapshot.state == AudioOutputState::Applying)
    {
        m_snapshot.errorText = QStringLiteral(
            "正在切换音频输出，请稍候。");
        publishSnapshot();
        return;
    }
    if (!key.isValid() || !containsDevice(key))
    {
        failSelection(QStringLiteral("所选音频输出设备当前不可用。"));
        return;
    }
    if (key == m_snapshot.applied
        && m_snapshot.state != AudioOutputState::Unavailable)
    {
        m_snapshot.desired = key;
        m_snapshot.state = AudioOutputState::Ready;
        m_snapshot.errorText.clear();
        publishSnapshot();
        return;
    }
    beginSelection(key);
}

void AudioOutputController::setAutomaticFallback(bool enabled)
{
    if (m_shutdown || m_snapshot.autoFallback == enabled)
    {
        return;
    }

    m_snapshot.autoFallback = enabled;
    QString errorText;
    if (!m_settingsStore->saveAutomaticFallback(enabled, &errorText))
    {
        m_snapshot.errorText = errorText;
    }
    publishSnapshot();
}

QMetaObject::Connection AudioOutputController::observeAudioOutput(
    QObject* context,
    std::function<void(const AudioOutputSnapshot&)> observer)
{
    if (!context || !observer)
    {
        return {};
    }
    return connect(this,
                   &AudioOutputController::audioOutputSnapshotChanged,
                   context,
                   std::move(observer));
}

void AudioOutputController::performRefresh()
{
    if (m_shutdown || !m_refreshQueued)
    {
        return;
    }
    m_refreshQueued = false;

    QString errorText;
    QVector<AudioOutputDevice> enumerated =
        m_backend->enumerateDevices(&errorText);
    if (!errorText.isEmpty())
    {
        m_snapshot.catalogStale = true;
        m_snapshot.errorText = errorText;
        if (m_pendingTarget.isValid())
        {
            m_snapshot.state = AudioOutputState::Applying;
        }
        else
        {
            m_snapshot.state = m_snapshot.devices.isEmpty()
                                   ? AudioOutputState::Failed
                                   : AudioOutputState::Ready;
        }
        publishSnapshot();
        return;
    }

    QSet<AudioOutputKey> seen;
    QVector<AudioOutputDevice> normalized;
    normalized.reserve(enumerated.size() + 1);
    normalized.append(systemDefaultDevice());
    seen.insert(normalized.constFirst().key);

    std::stable_sort(
        enumerated.begin(),
        enumerated.end(),
        [](const AudioOutputDevice& left,
           const AudioOutputDevice& right) {
            const int moduleOrder = QString::localeAwareCompare(
                left.moduleDisplayName,
                right.moduleDisplayName);
            if (moduleOrder != 0)
            {
                return moduleOrder < 0;
            }
            return QString::localeAwareCompare(
                       left.displayName,
                       right.displayName)
                   < 0;
        });

    for (const AudioOutputDevice& device : std::as_const(enumerated))
    {
        if (!device.key.isValid() || seen.contains(device.key))
        {
            continue;
        }
        seen.insert(device.key);
        normalized.append(device);
    }

    const AudioOutputKey trackedSelection =
        m_snapshot.desired.isValid()
            ? m_snapshot.desired
            : m_snapshot.applied;
    const bool trackedSelectionWasKnown =
        trackedSelection.isValid()
        && containsDevice(trackedSelection);
    m_snapshot.devices = normalized;
    m_snapshot.catalogStale = false;
    m_snapshot.errorText.clear();

    const AudioOutputKey actual = m_backend->actualOutput();
    if (actual.isValid())
    {
        m_snapshot.applied = actual;
        if (m_pendingTarget.isValid()
            && m_pendingTransactionId == 0
            && actual == m_pendingTarget)
        {
            confirmSelection(actual);
            return;
        }
    }

    if (trackedSelection.isValid()
        && trackedSelectionWasKnown
        && !containsDevice(trackedSelection))
    {
        handleUnavailableSelectedDevice();
        return;
    }

    if (m_pendingTarget.isValid())
    {
        m_snapshot.state = AudioOutputState::Applying;
    }
    else
    {
        m_snapshot.state = AudioOutputState::Ready;
    }
    publishSnapshot();

    if (!m_pendingTarget.isValid()
        && m_snapshot.desired.isValid()
        && m_backend->hasActivePlayer()
        && m_snapshot.desired != m_snapshot.applied)
    {
        applyDesiredToActivePlayer();
    }
}

void AudioOutputController::onActualOutputChanged(
    const AudioOutputKey& key)
{
    if (m_shutdown || !key.isValid())
    {
        return;
    }

    m_snapshot.applied = key;
    if (m_snapshot.devices.isEmpty())
    {
        m_snapshot.desired = key;
        refreshAudioOutputs();
        return;
    }
    if (!m_snapshot.devices.isEmpty()
        && !containsDevice(key))
    {
        refreshAudioOutputs();
        return;
    }
    if (m_pendingTarget.isValid())
    {
        if (key == m_pendingTarget
            && m_pendingTransactionId == 0)
        {
            confirmSelection(key);
        }
        else
        {
            publishSnapshot();
        }
        return;
    }

    if (!m_snapshot.desired.isValid())
    {
        m_snapshot.desired = key;
        m_backend->setPreferredOutput(key);
        m_snapshot.state = AudioOutputState::Ready;
        publishSnapshot();
        return;
    }
    if (m_snapshot.desired == key)
    {
        m_snapshot.state = AudioOutputState::Ready;
        publishSnapshot();
        return;
    }
    refreshAudioOutputs();
}

void AudioOutputController::onPlayerCreated()
{
    if (m_shutdown)
    {
        return;
    }
    refreshAudioOutputs();
    if (m_snapshot.desired.isValid())
    {
        if (!m_pendingTarget.isValid())
        {
            m_pendingTarget = m_snapshot.desired;
            m_previousConfirmed = m_snapshot.applied;
        }
        m_snapshot.state = AudioOutputState::Applying;
        const AudioOutputKey actual = m_backend->actualOutput();
        if (actual == m_pendingTarget
            && m_pendingTransactionId == 0)
        {
            confirmSelection(actual);
        }
        else if (m_pendingTransactionId != 0)
        {
            publishSnapshot();
        }
        else
        {
            m_confirmationTimer->start();
            QTimer::singleShot(150, this, [this]() {
                if (!m_pendingTarget.isValid()
                    || m_pendingTransactionId != 0
                    || m_shutdown)
                {
                    return;
                }
                const AudioOutputKey queried =
                    m_backend->actualOutput();
                if (queried == m_pendingTarget)
                {
                    confirmSelection(queried);
                }
            });
            publishSnapshot();
        }
    }
}

void AudioOutputController::onSwitchCompleted(
    quint64 transactionId,
    const AudioOutputKey& applied,
    bool success,
    const QString& errorText)
{
    if (m_shutdown
        || transactionId == 0
        || transactionId != m_pendingTransactionId)
    {
        return;
    }

    if (!success)
    {
        failSelection(errorText.isEmpty()
                          ? QStringLiteral("切换音频输出失败。")
                          : errorText);
        return;
    }

    // The playback transaction is complete. Any remaining wait is only for
    // LibVLC to expose the selected device as the actual output.
    m_pendingTransactionId = 0;

    if (applied == m_pendingTarget)
    {
        confirmSelection(applied);
        return;
    }

    const AudioOutputKey queried = m_backend->actualOutput();
    if (queried == m_pendingTarget)
    {
        confirmSelection(queried);
        return;
    }
    m_confirmationTimer->start();
    QTimer::singleShot(150, this, [this]() {
        if (!m_pendingTarget.isValid() || m_shutdown)
        {
            return;
        }
        const AudioOutputKey actual = m_backend->actualOutput();
        if (actual == m_pendingTarget)
        {
            confirmSelection(actual);
        }
    });
}

void AudioOutputController::onConfirmationTimeout()
{
    if (!m_pendingTarget.isValid())
    {
        return;
    }
    failSelection(QStringLiteral("音频输出设备未确认切换成功。"));
}

bool AudioOutputController::containsDevice(
    const AudioOutputKey& key) const
{
    return std::any_of(
        m_snapshot.devices.cbegin(),
        m_snapshot.devices.cend(),
        [&key](const AudioOutputDevice& device) {
            return device.available && device.key == key;
        });
}

bool AudioOutputController::sameModule(
    const AudioOutputKey& left,
    const AudioOutputKey& right) const
{
    return left.isValid()
           && right.isValid()
           && !left.systemDefault
           && !right.systemDefault
           && left.outputModuleId == right.outputModuleId;
}

QString AudioOutputController::displayNameFor(
    const AudioOutputKey& key) const
{
    const auto found = std::find_if(
        m_snapshot.devices.cbegin(),
        m_snapshot.devices.cend(),
        [&key](const AudioOutputDevice& device) {
            return device.key == key;
        });
    return found == m_snapshot.devices.cend()
               ? QString()
               : found->displayName;
}

void AudioOutputController::beginSelection(
    const AudioOutputKey& key)
{
    m_confirmationTimer->stop();
    m_previousConfirmed = m_snapshot.applied;
    m_pendingTarget = key;
    m_snapshot.desired = key;
    m_snapshot.state = AudioOutputState::Applying;
    m_snapshot.errorText.clear();
    m_backend->setPreferredOutput(key);
    publishSnapshot();

    if (!m_backend->hasActivePlayer())
    {
        m_pendingTarget = {};
        m_snapshot.state = AudioOutputState::Ready;
        publishSnapshot();
        return;
    }
    applyDesiredToActivePlayer();
}

void AudioOutputController::applyDesiredToActivePlayer()
{
    if (m_shutdown
        || !m_snapshot.desired.isValid()
        || !m_backend->hasActivePlayer())
    {
        return;
    }

    if (!m_pendingTarget.isValid())
    {
        m_pendingTarget = m_snapshot.desired;
        m_previousConfirmed = m_snapshot.applied;
        m_snapshot.state = AudioOutputState::Applying;
        publishSnapshot();
    }

    if (m_snapshot.applied.isValid()
        && sameModule(m_snapshot.applied, m_pendingTarget))
    {
        QString errorText;
        const AudioOutputApplyResult result =
            m_backend->applyToActivePlayer(m_pendingTarget,
                                           &errorText);
        if (result == AudioOutputApplyResult::Rejected)
        {
            failSelection(errorText);
        }
        else if (result == AudioOutputApplyResult::Confirmed)
        {
            confirmSelection(m_pendingTarget);
        }
        else
        {
            m_confirmationTimer->start();
            QTimer::singleShot(150, this, [this]() {
                if (!m_pendingTarget.isValid()
                    || m_pendingTransactionId != 0
                    || m_shutdown)
                {
                    return;
                }
                const AudioOutputKey queried =
                    m_backend->actualOutput();
                if (queried == m_pendingTarget)
                {
                    confirmSelection(queried);
                }
            });
        }
        return;
    }

    m_pendingTransactionId = m_nextTransactionId++;
    if (m_nextTransactionId == 0)
    {
        ++m_nextTransactionId;
    }
    m_sessionSwitcher->switchOutput(m_pendingTransactionId,
                                    m_pendingTarget,
                                    m_previousConfirmed);
}

void AudioOutputController::confirmSelection(
    const AudioOutputKey& key)
{
    m_confirmationTimer->stop();
    m_pendingTransactionId = 0;
    m_pendingTarget = {};
    m_previousConfirmed = {};
    m_snapshot.applied = key;
    m_snapshot.desired = key;
    m_snapshot.state = AudioOutputState::Ready;
    m_snapshot.errorText.clear();
    m_backend->setPreferredOutput(key);

    QString errorText;
    if (!m_settingsStore->saveConfirmedSelection(
            key,
            displayNameFor(key),
            &errorText))
    {
        m_snapshot.errorText = errorText;
    }
    publishSnapshot();
}

void AudioOutputController::failSelection(
    const QString& errorText)
{
    m_confirmationTimer->stop();
    m_pendingTransactionId = 0;
    m_pendingTarget = {};
    m_snapshot.desired = m_previousConfirmed.isValid()
                             ? m_previousConfirmed
                             : m_snapshot.applied;
    m_previousConfirmed = {};
    if (m_snapshot.desired.isValid())
    {
        m_backend->setPreferredOutput(m_snapshot.desired);
    }
    m_snapshot.state = AudioOutputState::Failed;
    m_snapshot.errorText = errorText.isEmpty()
                               ? QStringLiteral("切换音频输出失败。")
                               : errorText;
    publishSnapshot();
}

void AudioOutputController::handleUnavailableSelectedDevice()
{
    m_confirmationTimer->stop();
    m_pendingTransactionId = 0;
    m_pendingTarget = {};
    m_snapshot.state = AudioOutputState::Unavailable;
    m_snapshot.errorText = QStringLiteral("当前音频输出设备已断开。");
    publishSnapshot();

    if (m_snapshot.autoFallback)
    {
        beginSelection(AudioOutputKey::systemDefaultKey());
        return;
    }

    m_sessionSwitcher->pauseForUnavailableOutput();
    emit audioOutputAttentionRequired(
        QStringLiteral("音频输出设备已断开，请选择新的输出设备。"));
}

void AudioOutputController::publishSnapshot()
{
    ++m_snapshot.revision;
    if (m_snapshot.revision == 0)
    {
        ++m_snapshot.revision;
    }
    emit audioOutputSnapshotChanged(m_snapshot);
}

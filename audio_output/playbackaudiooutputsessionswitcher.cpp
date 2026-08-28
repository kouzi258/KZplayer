#include "playbackaudiooutputsessionswitcher.h"

#include "playbackcoordinator.h"

PlaybackAudioOutputSessionSwitcher::
    PlaybackAudioOutputSessionSwitcher(
        PlaybackCoordinator* coordinator,
        IAudioOutputBackend* backend,
        QObject* parent)
    : IAudioOutputSessionSwitcher(parent)
    , m_coordinator(coordinator)
    , m_backend(backend)
{
    Q_ASSERT(m_coordinator);
    Q_ASSERT(m_backend);
    connect(m_coordinator,
            &PlaybackCoordinator::audioOutputReopenCompleted,
            this,
            &PlaybackAudioOutputSessionSwitcher::onReopenCompleted);
}

void PlaybackAudioOutputSessionSwitcher::switchOutput(
    quint64 transactionId,
    const AudioOutputKey& target,
    const AudioOutputKey& previous)
{
    if (transactionId == 0 || !target.isValid())
    {
        emit switchCompleted(
            transactionId,
            {},
            false,
            QStringLiteral("音频输出切换请求无效。"));
        return;
    }
    if (m_transactionId != 0)
    {
        finish(false,
               m_backend->actualOutput(),
               QStringLiteral("新的音频输出请求取代了旧请求。"));
    }

    m_transactionId = transactionId;
    m_target = target;
    m_previous = previous;
    m_originalError.clear();
    m_rollingBack = false;
    m_backend->setPreferredOutput(target);
    m_coordinator->reopenForAudioOutput(transactionId, target);
}

void PlaybackAudioOutputSessionSwitcher::pauseForUnavailableOutput()
{
    m_coordinator->pause();
}

void PlaybackAudioOutputSessionSwitcher::onReopenCompleted(
    quint64 transactionId,
    bool success,
    bool cancelled,
    const QString& errorText)
{
    if (transactionId == 0 || transactionId != m_transactionId)
    {
        return;
    }

    if (success)
    {
        const AudioOutputKey actual = m_backend->actualOutput();
        if (m_rollingBack)
        {
            const QString message = m_originalError.isEmpty()
                                        ? QStringLiteral(
                                              "切换音频输出失败，已恢复原设备。")
                                        : m_originalError;
            finish(false, actual, message);
        }
        else
        {
            finish(true, actual, {});
        }
        return;
    }

    if (cancelled)
    {
        finish(false, m_backend->actualOutput(), errorText);
        return;
    }

    if (!m_rollingBack && m_previous.isValid())
    {
        m_originalError = errorText;
        m_rollingBack = true;
        m_backend->setPreferredOutput(m_previous);
        m_coordinator->reopenForAudioOutput(transactionId,
                                            m_previous);
        return;
    }

    QString message = errorText;
    if (m_rollingBack)
    {
        message = QStringLiteral("%1 原输出设备恢复也失败：%2")
                      .arg(m_originalError, errorText);
    }
    finish(false, m_backend->actualOutput(), message);
}

void PlaybackAudioOutputSessionSwitcher::finish(
    bool success,
    const AudioOutputKey& applied,
    const QString& errorText)
{
    const quint64 completedId = m_transactionId;
    m_transactionId = 0;
    m_target = {};
    m_previous = {};
    m_originalError.clear();
    m_rollingBack = false;
    emit switchCompleted(completedId,
                         applied,
                         success,
                         errorText);
}

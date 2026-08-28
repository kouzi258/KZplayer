#include "audioanalysisbus.h"

namespace AudioAnalysis
{
AudioAnalysisBus::AudioAnalysisBus(QObject* parent)
    : QObject(parent)
{
}

void AudioAnalysisBus::registerConsumer(QObject* consumer)
{
    if (!consumer || m_consumers.contains(consumer))
    {
        return;
    }

    const QMetaObject::Connection destroyedConnection =
        connect(consumer,
                &QObject::destroyed,
                this,
                [this, consumer]() {
        m_consumers.remove(consumer);
        emit consumerCountChanged(m_consumers.size());
    });
    m_consumers.insert(consumer, destroyedConnection);
    emit consumerCountChanged(m_consumers.size());
}

void AudioAnalysisBus::unregisterConsumer(QObject* consumer)
{
    const auto iterator = m_consumers.find(consumer);
    if (iterator == m_consumers.end())
    {
        return;
    }
    disconnect(iterator.value());
    m_consumers.erase(iterator);
    emit consumerCountChanged(m_consumers.size());
}

int AudioAnalysisBus::consumerCount() const
{
    return m_consumers.size();
}

void AudioAnalysisBus::publishFrame(const Frame& frame)
{
    if (!m_consumers.isEmpty())
    {
        emit frameReady(frame);
    }
}

void AudioAnalysisBus::publishDiagnostics(
    const Diagnostics& diagnostics)
{
    emit diagnosticsChanged(diagnostics);
}
}

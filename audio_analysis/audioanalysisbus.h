#ifndef AUDIOANALYSISBUS_H
#define AUDIOANALYSISBUS_H

#include "audioanalysisframe.h"

#include <QHash>
#include <QObject>

namespace AudioAnalysis
{
class AudioAnalysisBus final : public QObject
{
    Q_OBJECT

public:
    explicit AudioAnalysisBus(QObject* parent = nullptr);

    void registerConsumer(QObject* consumer);
    void unregisterConsumer(QObject* consumer);
    int consumerCount() const;

    void publishFrame(const Frame& frame);
    void publishDiagnostics(const Diagnostics& diagnostics);

signals:
    void consumerCountChanged(int count);
    void frameReady(const AudioAnalysis::Frame& frame);
    void diagnosticsChanged(
        const AudioAnalysis::Diagnostics& diagnostics);

private:
    QHash<QObject*, QMetaObject::Connection> m_consumers;
};
}

#endif // AUDIOANALYSISBUS_H

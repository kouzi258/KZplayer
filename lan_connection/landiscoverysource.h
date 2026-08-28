#ifndef LANDISCOVERYSOURCE_H
#define LANDISCOVERYSOURCE_H

#include "lanconnectiontypes.h"

#include <QObject>

class LanDiscoverySource : public QObject
{
    Q_OBJECT

public:
    explicit LanDiscoverySource(QObject* parent = nullptr)
        : QObject(parent)
    {
    }
    ~LanDiscoverySource() override = default;

    virtual void start() = 0;
    virtual void stop() = 0;

signals:
    void candidateUpserted(const LanServerCandidate& candidate);
    void candidateRemoved(const QString& serverId);
    void discoveryWarning(const QString& message);
};

#endif // LANDISCOVERYSOURCE_H

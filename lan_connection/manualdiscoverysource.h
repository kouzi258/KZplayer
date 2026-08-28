#ifndef MANUALDISCOVERYSOURCE_H
#define MANUALDISCOVERYSOURCE_H

#include "landiscoverysource.h"

class ManualLanDiscoverySource final
    : public LanDiscoverySource
{
    Q_OBJECT

public:
    explicit ManualLanDiscoverySource(QObject* parent = nullptr);

    static QUrl normalizeAddress(
        const QString& address,
        QString* errorMessage = nullptr);
    void addAddress(const QString& address);

    void start() override;
    void stop() override;

private:
    bool m_started = false;
};

#endif // MANUALDISCOVERYSOURCE_H

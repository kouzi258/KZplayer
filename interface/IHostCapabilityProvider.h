#ifndef IHOSTCAPABILITYPROVIDER_H
#define IHOSTCAPABILITYPROVIDER_H

#include <QString>
#include <QtPlugin>

class QObject;

class IHostCapabilityProvider
{
public:
    virtual ~IHostCapabilityProvider() = default;

    virtual QObject* hostCapability(const QString& capability) const = 0;
};

#define IHOSTCAPABILITYPROVIDER_IID \
    "com.qtmusic.IHostCapabilityProvider/1.0"
Q_DECLARE_INTERFACE(IHostCapabilityProvider,
                    IHOSTCAPABILITYPROVIDER_IID)

#endif // IHOSTCAPABILITYPROVIDER_H

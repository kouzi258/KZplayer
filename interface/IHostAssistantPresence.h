#pragma once
#include <QObject>

// Optional companion capability; keeps IHostAssistantChat's existing plugin ABI intact.
class IHostAssistantPresence
{
public:
    virtual ~IHostAssistantPresence() = default;
    virtual bool sendIdleHeartbeat() = 0;
    virtual void cancelIdleHeartbeat() = 0;
};
#define IHostAssistantPresence_iid "com.qtmusic.IHostAssistantPresence/1.0"
Q_DECLARE_INTERFACE(IHostAssistantPresence, IHostAssistantPresence_iid)

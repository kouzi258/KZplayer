#pragma once
#include <QObject>
#include <QStringList>

// Optional extension of host.assistant-chat. Each object implements
// IHostAssistantChat, with its own tool owner and in-memory conversation.
class IHostAssistantSessions
{
public:
    virtual ~IHostAssistantSessions() = default;
    virtual QObject* createPrivateChat() = 0;
    virtual QStringList availableTools() const = 0;
};
Q_DECLARE_INTERFACE(IHostAssistantSessions, "com.qtmusic.IHostAssistantSessions/1.0")

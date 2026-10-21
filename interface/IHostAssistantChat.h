#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <functional>

// GUI-thread capability. The host owns conversation/network state across popup lifetimes.
class IHostAssistantChat
{
  public:
    virtual ~IHostAssistantChat() = default;
    // Visible turns from this host startup; the durable archive remains private to the host.
    virtual QJsonArray history() const = 0;
    // May include a local startup greeting (not a user turn or model request).
    virtual QJsonObject chatState() const = 0;
    virtual bool sendMessage(const QString &text, QString *error = nullptr) = 0;
    virtual void cancelReply() = 0;
    virtual QMetaObject::Connection observeChat(QObject *context,
                                                std::function<void()> callback) = 0;
};
#define IHostAssistantChat_iid "com.qtmusic.IHostAssistantChat/1.0"
Q_DECLARE_INTERFACE(IHostAssistantChat, IHostAssistantChat_iid)

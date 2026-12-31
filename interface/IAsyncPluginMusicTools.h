#pragma once
#include <QJsonObject>
#include <QtPlugin>
#include <functional>

class QObject;

// Optional companion to IPluginMusicTools. The host still validates README
// arguments and the active provider generation before calling this interface.
// Both invocation and completion run on the GUI thread. The host owns operation:
// its destruction cancels unfinished work, including follow-up commands.
class IAsyncPluginMusicTools
{
public:
    using Completion = std::function<void(QJsonObject result, QString error)>;
    virtual ~IAsyncPluginMusicTools() = default;
    virtual void invokeToolAsync(QObject* operation, const QString& name,
                                 const QJsonObject& arguments, Completion done) = 0;
};
Q_DECLARE_INTERFACE(IAsyncPluginMusicTools, "com.qtmusic.IAsyncPluginMusicTools/1.0")

#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QtPlugin>

class IPluginToolReadme {
public:
    virtual ~IPluginToolReadme() = default;
    virtual QByteArray toolReadme() const = 0;
};
Q_DECLARE_INTERFACE(IPluginToolReadme, "com.qtmusic.IPluginToolReadme/1.0")

// Started plugins expose their UTF-8 README and handle calls on the GUI thread.
// Return the actual result or set error to a non-empty error code.
class IPluginMusicTools : public IPluginToolReadme {
public:
    ~IPluginMusicTools() override = default;
    virtual QJsonObject invokeTool(const QString& name, const QJsonObject& arguments,
                                   QString* error) = 0;
};
Q_DECLARE_INTERFACE(IPluginMusicTools, "com.qtmusic.IPluginMusicTools/1.0")

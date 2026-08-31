#ifndef PLUGINMETADATA_H
#define PLUGINMETADATA_H

#include "plugincapability.h"

#include <QList>
#include <QString>
#include <QStringList>

enum class PluginNavigationPlacement
{
    Hidden,
    MyMusic,
    OnlineMusic
};

struct PluginMetadata
{
    QString id;
    QString filePath;
    QString name;
    QString version;
    QString description;
    QString author;
    QStringList dependencies;
    QStringList capabilities;
    QList<PluginCapabilityRequirement> requirements;
    QList<PluginCapabilityProvision> providedCapabilities;
    QStringList warnings;
    PluginNavigationPlacement navigationPlacement = PluginNavigationPlacement::Hidden;
    bool defaultEnabled = true;
    bool requiresSession = false;
    bool valid = false;
};

inline QString pluginNavigationPlacementName(PluginNavigationPlacement placement)
{
    switch (placement)
    {
    case PluginNavigationPlacement::MyMusic:
        return QStringLiteral("my_music");
    case PluginNavigationPlacement::OnlineMusic:
        return QStringLiteral("online_music");
    case PluginNavigationPlacement::Hidden:
        return QStringLiteral("hidden");
    }
    return QStringLiteral("hidden");
}

#endif // PLUGINMETADATA_H

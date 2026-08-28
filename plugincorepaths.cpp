#include "plugincorepaths.h"

#include <QCoreApplication>
#include <QDir>

QString PluginCorePaths::applicationFilePath(const QString& fileName)
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(fileName);
}

QString PluginCorePaths::pluginStateFilePath()
{
    return applicationFilePath(QStringLiteral("plugin_state.ini"));
}

QString PluginCorePaths::pluginCacheDirectory()
{
    return applicationFilePath(QStringLiteral(".plugin_cache"));
}

QString PluginCorePaths::pluginConfigFilePath()
{
    return applicationFilePath(QStringLiteral("plugin_config.ini"));
}

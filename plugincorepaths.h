#ifndef PLUGINCOREPATHS_H
#define PLUGINCOREPATHS_H

#include <QString>

namespace PluginCorePaths
{

QString applicationFilePath(const QString& fileName);
QString pluginStateFilePath();
QString pluginCacheDirectory();
QString pluginConfigFilePath();

}

#endif // PLUGINCOREPATHS_H

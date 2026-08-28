#ifndef PLUGINMETADATAREADER_H
#define PLUGINMETADATAREADER_H

#include "pluginmetadata.h"

#include <QList>
#include <QStringList>

class PluginMetadataReader
{
public:
    QStringList fileNameFilters() const;
    QList<PluginMetadata> discover(const QStringList& directories) const;
    PluginMetadata read(const QString& filePath) const;

    QString normalizePath(const QString& path) const;

private:
    QString defaultPluginIdForPath(const QString& path) const;
    QStringList findPluginFiles(const QString& directory) const;
    bool isLibraryFile(const QString& filePath) const;
};

#endif // PLUGINMETADATAREADER_H

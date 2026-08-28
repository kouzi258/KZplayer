#ifndef PLUGINLOADCACHE_H
#define PLUGINLOADCACHE_H

#include <QString>

class PluginLoadCache
{
public:
    explicit PluginLoadCache(const QString& cacheDirectory = QString());

    void setCacheDirectory(const QString& cacheDirectory);
    QString cacheDirectory() const;

    QString prepareForLoading(const QString& sourcePath, QString* errorString = nullptr) const;
    bool removeIfCached(const QString& filePath) const;

private:
    QString m_cacheDirectory;
};

#endif // PLUGINLOADCACHE_H

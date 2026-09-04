#ifndef PLUGINLOADCACHE_H
#define PLUGINLOADCACHE_H

#include <QByteArray>
#include <QString>

struct PluginLoadArtifact
{
    QString sourcePath;
    QString cachedPath;
    QByteArray sourceDigest;
    quint64 generation = 0;
};

class PluginLoadCache
{
public:
    explicit PluginLoadCache(const QString& cacheDirectory = QString());

    void setCacheDirectory(const QString& cacheDirectory);
    QString cacheDirectory() const;

    QString prepareForLoading(const QString& sourcePath, QString* errorString = nullptr) const;
    PluginLoadArtifact stage(const QString& sourcePath,
                             const QString& pluginId,
                             quint64 generation,
                             QString* errorString = nullptr) const;
    bool removeIfCached(const QString& filePath) const;

private:
    QString m_cacheDirectory;
};

#endif // PLUGINLOADCACHE_H

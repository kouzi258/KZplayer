#include "pluginloadcache.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>

PluginLoadCache::PluginLoadCache(const QString& cacheDirectory)
    : m_cacheDirectory(cacheDirectory)
{
}

void PluginLoadCache::setCacheDirectory(const QString& cacheDirectory)
{
    m_cacheDirectory = cacheDirectory;
}

QString PluginLoadCache::cacheDirectory() const
{
    if (m_cacheDirectory.trimmed().isEmpty())
    {
        return {};
    }

    QDir().mkpath(m_cacheDirectory);
    return QFileInfo(m_cacheDirectory).absoluteFilePath();
}

QString PluginLoadCache::prepareForLoading(const QString& sourcePath, QString* errorString) const
{
    const QFileInfo sourceInfo(sourcePath);
    if (!sourceInfo.exists())
    {
        if (errorString) *errorString = QObject::tr("Plugin file does not exist: %1").arg(sourcePath);
        return {};
    }

    const QString cachePath = cacheDirectory();
    if (cachePath.isEmpty())
    {
        if (errorString) *errorString = QObject::tr("Plugin cache directory is not configured");
        return {};
    }

    const QString cacheName = QStringLiteral("%1_%2.%3")
        .arg(sourceInfo.completeBaseName(),
             QString::number(QDateTime::currentMSecsSinceEpoch()),
             sourceInfo.suffix());
    const QString targetPath = QDir(cachePath).filePath(cacheName);

    if (!QFile::copy(sourcePath, targetPath))
    {
        if (errorString) *errorString = QObject::tr("Failed to copy plugin to cache: %1").arg(targetPath);
        return {};
    }
    return targetPath;
}

bool PluginLoadCache::removeIfCached(const QString& filePath) const
{
    const QString cachePath = cacheDirectory();
    if (cachePath.isEmpty() || filePath.trimmed().isEmpty())
    {
        return false;
    }

    const QString cachedFile = QDir::cleanPath(QFileInfo(filePath).absoluteFilePath());
    const QString cachePrefix = QDir::cleanPath(QDir(cachePath).absolutePath()) + QLatin1Char('/');
    if (!cachedFile.startsWith(cachePrefix))
    {
        return false;
    }
    return QFile::remove(cachedFile);
}

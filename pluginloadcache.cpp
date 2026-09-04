#include "pluginloadcache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QRandomGenerator>
#include <QTemporaryFile>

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

    if (!QDir().mkpath(m_cacheDirectory))
    {
        return {};
    }
    return QFileInfo(m_cacheDirectory).canonicalFilePath();
}

QString PluginLoadCache::prepareForLoading(const QString& sourcePath, QString* errorString) const
{
    const quint64 generation = qMax(quint64(1), QRandomGenerator::global()->generate64());
    return stage(sourcePath, QFileInfo(sourcePath).absoluteFilePath(),
                 generation, errorString).cachedPath;
}

PluginLoadArtifact PluginLoadCache::stage(const QString& sourcePath,
                                         const QString& pluginId,
                                         quint64 generation,
                                         QString* errorString) const
{
    if (errorString) errorString->clear();
    const auto fail = [errorString](const QString& error) {
        if (errorString) *errorString = error;
        return PluginLoadArtifact{};
    };
    if (pluginId.trimmed().isEmpty() || generation == 0)
    {
        return fail(QObject::tr("Plugin identity and a nonzero generation are required"));
    }
    const QFileInfo sourceInfo(sourcePath);
    QFile source(sourcePath);
    if (!sourceInfo.isFile() || !source.open(QIODevice::ReadOnly))
    {
        return fail(QObject::tr("Cannot read plugin file: %1").arg(sourcePath));
    }

    const QString cachePath = cacheDirectory();
    if (cachePath.isEmpty())
    {
        return fail(QObject::tr("Plugin cache directory is not available"));
    }

    QTemporaryFile temporary(QDir(cachePath).filePath("staging-XXXXXX"));
    if (!temporary.open())
    {
        return fail(QObject::tr("Cannot create plugin staging file"));
    }
    // Hash the copied bytes, not a separate read of a changing source DLL.
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!source.atEnd())
    {
        const QByteArray block = source.read(256 * 1024);
        if (source.error() != QFileDevice::NoError
            || temporary.write(block) != block.size())
        {
            return fail(QObject::tr("Failed to copy plugin staging bytes"));
        }
        hash.addData(block);
    }
    if (temporary.size() == 0 || !temporary.flush())
    {
        return fail(QObject::tr("Plugin staging file is empty or could not be flushed"));
    }
    const QByteArray digest = hash.result();
    const QString identity = QString::fromLatin1(QCryptographicHash::hash(
        pluginId.trimmed().toUtf8(), QCryptographicHash::Sha256).toHex());
    const QString cacheName = QStringLiteral("%1_%2_%3.%4")
        .arg(identity, QString::fromLatin1(digest.toHex()),
             QString::number(generation), sourceInfo.suffix());
    const QString targetPath = QDir(cachePath).filePath(cacheName);

    if (QFileInfo::exists(targetPath))
    {
        QFile existing(targetPath);
        QCryptographicHash existingHash(QCryptographicHash::Sha256);
        if (QFileInfo(targetPath).isSymLink()
            || !existing.open(QIODevice::ReadOnly)
            || !existingHash.addData(&existing)
            || existingHash.result() != digest)
        {
            return fail(QObject::tr("Existing plugin artifact failed integrity validation"));
        }
    }
    else
    {
        if (!temporary.rename(targetPath))
        {
            return fail(QObject::tr("Cannot publish plugin staging file"));
        }
        temporary.setAutoRemove(false);
    }
    return {sourceInfo.absoluteFilePath(), targetPath, digest, generation};
}

bool PluginLoadCache::removeIfCached(const QString& filePath) const
{
    const QString cachePath = cacheDirectory();
    if (cachePath.isEmpty() || filePath.trimmed().isEmpty())
    {
        return false;
    }

    const QString cachedFile = QFileInfo(filePath).canonicalFilePath();
    const QString cachePrefix = QDir::cleanPath(QDir(cachePath).absolutePath()) + QLatin1Char('/');
    if (!cachedFile.startsWith(cachePrefix))
    {
        return false;
    }
    return QFile::remove(cachedFile);
}

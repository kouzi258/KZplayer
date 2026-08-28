#include "media_cache/diskchunkstore.h"

#include "media_cache/mediacachekey.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

#include <utility>

namespace
{
constexpr qint64 kMaxManifestBytes = 64LL * 1024 * 1024;
constexpr qint64 kTouchWriteIntervalMs = 60LL * 1000;

bool fail(QString* error, const QString& message)
{
    if (error)
    {
        *error = message;
    }
    return false;
}
}

DiskChunkStore::DiskChunkStore(const QString& rootPath)
    : m_rootPath(
          rootPath.trimmed().isEmpty()
              ? QString()
              : QDir::cleanPath(
                    QDir(rootPath).absolutePath()))
{
}

QString DiskChunkStore::rootPath() const
{
    return m_rootPath;
}

bool DiskChunkStore::initialize(QString* error)
{
    if (m_rootPath.trimmed().isEmpty())
    {
        return fail(error,
                    QStringLiteral("cache root is empty"));
    }
    QDir root;
    if (!root.mkpath(m_rootPath))
    {
        return fail(error,
                    QStringLiteral("cannot create cache root"));
    }
    return true;
}

bool DiskChunkStore::loadManifest(
    const QString& cacheKey,
    CacheManifest* manifest,
    QString* error) const
{
    if (!manifest || !isValidCacheKey(cacheKey))
    {
        return fail(error,
                    QStringLiteral("invalid manifest request"));
    }

    const QString path = manifestPath(cacheKey);
    if (!isInsideRoot(path))
    {
        return fail(error,
                    QStringLiteral("manifest path escaped root"));
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return fail(error, file.errorString());
    }
    if (file.size() <= 0 || file.size() > kMaxManifestBytes)
    {
        return fail(error,
                    QStringLiteral("manifest size is invalid"));
    }

    CacheManifest parsed;
    if (!CacheManifest::fromJson(
            file.readAll(),
            &parsed,
            error))
    {
        return false;
    }
    if (parsed.cacheKey() != cacheKey)
    {
        return fail(error,
                    QStringLiteral("manifest key mismatch"));
    }

    *manifest = std::move(parsed);
    return true;
}

bool DiskChunkStore::createManifest(
    const MediaCacheIdentity& identity,
    qint64 fileSize,
    const QString& contentType,
    qint64 chunkSize,
    CacheManifest* manifest,
    QString* error)
{
    const QString cacheKey =
        MediaCacheKey::fromIdentity(identity);
    CacheManifest created = CacheManifest::create(
        cacheKey,
        identity,
        fileSize,
        contentType,
        chunkSize);
    if (!created.isValid(error))
    {
        return false;
    }

    CacheManifest existing;
    if (loadManifest(cacheKey, &existing, nullptr))
    {
        if (manifest)
        {
            *manifest = existing;
        }
        return true;
    }

    if (QFileInfo::exists(entryPath(cacheKey))
        && !removeEntry(cacheKey, error))
    {
        return false;
    }
    const QString directory = chunksPath(cacheKey);
    if (!isInsideRoot(directory)
        || !QDir().mkpath(directory))
    {
        return fail(error,
                    QStringLiteral(
                        "cannot create cache entry directory"));
    }
    if (!saveManifest(created, error))
    {
        return false;
    }
    if (manifest)
    {
        *manifest = created;
    }
    return true;
}

bool DiskChunkStore::validateCompleteEntry(
    const QString& cacheKey,
    CacheManifest* manifest,
    QString* error) const
{
    CacheManifest loaded;
    if (!loadManifest(cacheKey, &loaded, error))
    {
        return false;
    }
    if (!loaded.isComplete()
        || loaded.storedBytes() != loaded.fileSize())
    {
        return fail(
            error,
            QStringLiteral("cache entry is incomplete"));
    }
    for (qint64 chunkIndex = 0;
         chunkIndex < loaded.chunkCount();
         ++chunkIndex)
    {
        const ChunkDescriptor descriptor =
            loaded.chunk(chunkIndex);
        const QString path =
            chunkPath(cacheKey, chunkIndex);
        const QFileInfo info(path);
        if (!isInsideRoot(path)
            || !info.exists()
            || !info.isFile()
            || info.size() != descriptor.span.length())
        {
            return fail(
                error,
                QStringLiteral(
                    "complete cache chunk is missing"));
        }
    }
    if (manifest)
    {
        *manifest = loaded;
    }
    return true;
}

DiskChunkReadResult DiskChunkStore::readVerifiedChunk(
    const QString& cacheKey,
    qint64 chunkIndex)
{
    CacheManifest manifest;
    QString loadError;
    if (!loadManifest(cacheKey, &manifest, &loadError))
    {
        return DiskChunkReadResult{
            DiskChunkReadStatus::Miss,
            {},
            loadError};
    }
    if (!manifest.hasChunk(chunkIndex))
    {
        return {};
    }

    const ChunkDescriptor descriptor =
        manifest.chunk(chunkIndex);
    const QString path = chunkPath(cacheKey, chunkIndex);
    QFile file(path);
    if (!isInsideRoot(path)
        || !file.open(QIODevice::ReadOnly))
    {
        QString invalidationError;
        invalidateChunk(
            &manifest,
            chunkIndex,
            &invalidationError);
        return DiskChunkReadResult{
            DiskChunkReadStatus::Corrupt,
            {},
            invalidationError.isEmpty()
                ? file.errorString()
                : invalidationError};
    }

    if (file.size() != descriptor.span.length())
    {
        file.close();
        QFile::remove(path);
        QString invalidationError;
        invalidateChunk(
            &manifest,
            chunkIndex,
            &invalidationError);
        return DiskChunkReadResult{
            DiskChunkReadStatus::Corrupt,
            {},
            invalidationError.isEmpty()
                ? QStringLiteral("chunk length mismatch")
                : invalidationError};
    }

    const QByteArray bytes = file.readAll();
    if (bytes.size() != descriptor.span.length()
        || QCryptographicHash::hash(
               bytes,
               QCryptographicHash::Sha256)
               != descriptor.sha256)
    {
        file.close();
        QFile::remove(path);
        QString invalidationError;
        invalidateChunk(
            &manifest,
            chunkIndex,
            &invalidationError);
        return DiskChunkReadResult{
            DiskChunkReadStatus::Corrupt,
            {},
            invalidationError.isEmpty()
                ? QStringLiteral("chunk checksum mismatch")
                : invalidationError};
    }

    return DiskChunkReadResult{
        DiskChunkReadStatus::Hit,
        bytes,
        {}};
}

bool DiskChunkStore::commitChunk(
    const QString& cacheKey,
    qint64 chunkIndex,
    const QByteArray& bytes,
    CacheManifest* updatedManifest,
    QString* error)
{
    CacheManifest manifest;
    if (!loadManifest(cacheKey, &manifest, error))
    {
        return false;
    }

    const ChunkDescriptor expected =
        manifest.chunk(chunkIndex);
    if (!expected.span.isValid()
        || bytes.size() != expected.span.length())
    {
        return fail(error,
                    QStringLiteral("chunk length is invalid"));
    }

    const QByteArray sha256 =
        QCryptographicHash::hash(
            bytes,
            QCryptographicHash::Sha256);
    const QString finalPath =
        chunkPath(cacheKey, chunkIndex);
    const QString temporaryPath =
        partPath(cacheKey, chunkIndex);
    if (!isInsideRoot(finalPath)
        || !isInsideRoot(temporaryPath)
        || !QDir().mkpath(chunksPath(cacheKey)))
    {
        return fail(error,
                    QStringLiteral("chunk path is invalid"));
    }

    if (manifest.hasChunk(chunkIndex))
    {
        const DiskChunkReadResult existing =
            readVerifiedChunk(cacheKey, chunkIndex);
        if (existing.status == DiskChunkReadStatus::Hit
            && existing.bytes == bytes)
        {
            if (updatedManifest)
            {
                *updatedManifest = manifest;
            }
            return true;
        }

        manifest.clearChunk(chunkIndex);
        if (!saveManifest(manifest, error))
        {
            return false;
        }
        QFile::remove(finalPath);
    }
    else
    {
        QFile::remove(finalPath);
    }

    QFile::remove(temporaryPath);
    QFile temporary(temporaryPath);
    if (!temporary.open(
            QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return fail(error, temporary.errorString());
    }
    if (temporary.write(bytes) != bytes.size()
        || !temporary.flush())
    {
        const QString writeError = temporary.errorString();
        temporary.close();
        QFile::remove(temporaryPath);
        return fail(error, writeError);
    }
    temporary.close();
    if (temporary.error() != QFileDevice::NoError)
    {
        QFile::remove(temporaryPath);
        return fail(error, temporary.errorString());
    }
    if (!QFile::rename(temporaryPath, finalPath))
    {
        QFile::remove(temporaryPath);
        return fail(error,
                    QStringLiteral(
                        "cannot atomically publish chunk"));
    }

    if (!manifest.recordChunk(
            chunkIndex,
            bytes.size(),
            sha256)
        || !saveManifest(manifest, error))
    {
        QFile::remove(finalPath);
        return false;
    }

    if (updatedManifest)
    {
        *updatedManifest = manifest;
    }
    return true;
}

bool DiskChunkStore::touch(
    const QString& cacheKey,
    qint64 utcMs,
    QString* error)
{
    CacheManifest manifest;
    if (!loadManifest(cacheKey, &manifest, error))
    {
        return false;
    }
    if (utcMs <= manifest.lastAccessUtcMs()
        || utcMs - manifest.lastAccessUtcMs()
               < kTouchWriteIntervalMs)
    {
        return true;
    }

    manifest.setLastAccessUtcMs(utcMs);
    return saveManifest(manifest, error);
}

bool DiskChunkStore::removeEntry(
    const QString& cacheKey,
    QString* error)
{
    if (!isValidCacheKey(cacheKey))
    {
        return fail(error,
                    QStringLiteral("invalid cache key"));
    }
    const QString path = entryPath(cacheKey);
    if (!isInsideRoot(path))
    {
        return fail(error,
                    QStringLiteral("entry path escaped root"));
    }
    if (!QFileInfo::exists(path))
    {
        return true;
    }
    if (!QDir(path).removeRecursively())
    {
        return fail(error,
                    QStringLiteral("cannot remove cache entry"));
    }
    return true;
}

QVector<CacheManifest> DiskChunkStore::scanManifests(
    QStringList* diagnostics) const
{
    QVector<CacheManifest> manifests;
    if (m_rootPath.isEmpty())
    {
        return manifests;
    }
    const QDir root(m_rootPath);
    const QFileInfoList entries = root.entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot,
        QDir::Name);
    for (const QFileInfo& entry : entries)
    {
        const QString cacheKey = entry.fileName();
        if (!isValidCacheKey(cacheKey))
        {
            continue;
        }

        CacheManifest manifest;
        QString error;
        if (loadManifest(cacheKey, &manifest, &error))
        {
            manifests.append(std::move(manifest));
        }
        else if (diagnostics)
        {
            diagnostics->append(
                QStringLiteral("%1: %2")
                    .arg(cacheKey, error));
        }
    }
    return manifests;
}

qsizetype DiskChunkStore::discardInterruptedParts(
    QStringList* diagnostics)
{
    if (m_rootPath.isEmpty())
    {
        return 0;
    }
    qsizetype removed = 0;
    QDirIterator iterator(
        m_rootPath,
        QStringList{QStringLiteral("*.part")},
        QDir::Files,
        QDirIterator::Subdirectories);
    while (iterator.hasNext())
    {
        const QString path = iterator.next();
        if (!isInsideRoot(path))
        {
            if (diagnostics)
            {
                diagnostics->append(
                    QStringLiteral(
                        "ignored part outside cache root"));
            }
            continue;
        }
        if (QFile::remove(path))
        {
            ++removed;
        }
        else if (diagnostics)
        {
            diagnostics->append(
                QStringLiteral("cannot remove %1")
                    .arg(QFileInfo(path).fileName()));
        }
    }
    return removed;
}

QString DiskChunkStore::manifestRelativePath(
    const QString& cacheKey) const
{
    if (!isValidCacheKey(cacheKey))
    {
        return {};
    }
    return QDir(m_rootPath).relativeFilePath(
        manifestPath(cacheKey));
}

bool DiskChunkStore::saveManifest(
    const CacheManifest& manifest,
    QString* error) const
{
    const QByteArray json = manifest.toJson(error);
    if (json.isEmpty())
    {
        return false;
    }

    const QString path = manifestPath(manifest.cacheKey());
    if (!isInsideRoot(path)
        || !QDir().mkpath(
            QFileInfo(path).absolutePath()))
    {
        return fail(error,
                    QStringLiteral("manifest path is invalid"));
    }

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
    {
        return fail(error, file.errorString());
    }
    if (file.write(json) != json.size())
    {
        file.cancelWriting();
        return fail(error, file.errorString());
    }
    if (!file.commit())
    {
        return fail(error, file.errorString());
    }
    return true;
}

bool DiskChunkStore::invalidateChunk(
    CacheManifest* manifest,
    qint64 chunkIndex,
    QString* error)
{
    if (!manifest)
    {
        return fail(error,
                    QStringLiteral("manifest is null"));
    }
    manifest->clearChunk(chunkIndex);
    return saveManifest(*manifest, error);
}

bool DiskChunkStore::isValidCacheKey(
    const QString& cacheKey) const
{
    static const QRegularExpression expression(
        QStringLiteral("^[0-9a-f]{64}$"));
    return expression.match(cacheKey).hasMatch();
}

bool DiskChunkStore::isInsideRoot(
    const QString& path) const
{
    if (m_rootPath.isEmpty() || path.isEmpty())
    {
        return false;
    }
    const QString root =
        QDir::fromNativeSeparators(
            QDir::cleanPath(
                QDir(m_rootPath).absolutePath()));
    const QString candidate =
        QDir::fromNativeSeparators(
            QDir::cleanPath(
                QFileInfo(path).absoluteFilePath()));
    const Qt::CaseSensitivity sensitivity =
#ifdef Q_OS_WIN
        Qt::CaseInsensitive;
#else
        Qt::CaseSensitive;
#endif
    if (candidate.compare(root, sensitivity) == 0)
    {
        return true;
    }
    const QString prefix = root + QLatin1Char('/');
    return candidate.startsWith(prefix, sensitivity);
}

QString DiskChunkStore::entryPath(
    const QString& cacheKey) const
{
    if (!isValidCacheKey(cacheKey))
    {
        return {};
    }
    return QDir(m_rootPath).absoluteFilePath(cacheKey);
}

QString DiskChunkStore::manifestPath(
    const QString& cacheKey) const
{
    const QString entry = entryPath(cacheKey);
    return entry.isEmpty()
               ? QString()
               : QDir(entry).absoluteFilePath(
                     QStringLiteral("manifest.json"));
}

QString DiskChunkStore::chunksPath(
    const QString& cacheKey) const
{
    const QString entry = entryPath(cacheKey);
    return entry.isEmpty()
               ? QString()
               : QDir(entry).absoluteFilePath(
                     QStringLiteral("chunks"));
}

QString DiskChunkStore::chunkPath(
    const QString& cacheKey,
    qint64 chunkIndex) const
{
    if (chunkIndex < 0)
    {
        return {};
    }
    return QDir(chunksPath(cacheKey)).absoluteFilePath(
        QStringLiteral("%1.chunk")
            .arg(chunkIndex,
                 8,
                 10,
                 QLatin1Char('0')));
}

QString DiskChunkStore::partPath(
    const QString& cacheKey,
    qint64 chunkIndex) const
{
    if (chunkIndex < 0)
    {
        return {};
    }
    return QDir(chunksPath(cacheKey)).absoluteFilePath(
        QStringLiteral("%1.part")
            .arg(chunkIndex,
                 8,
                 10,
                 QLatin1Char('0')));
}

#ifndef DISKCHUNKSTORE_H
#define DISKCHUNKSTORE_H

#include "media_cache/cachemanifest.h"

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QtGlobal>

enum class DiskChunkReadStatus
{
    Miss,
    Hit,
    Corrupt,
    IoError
};

struct DiskChunkReadResult
{
    DiskChunkReadStatus status = DiskChunkReadStatus::Miss;
    QByteArray bytes;
    QString error;
};

class DiskChunkStore
{
public:
    explicit DiskChunkStore(const QString& rootPath);

    QString rootPath() const;
    bool initialize(QString* error = nullptr);

    bool loadManifest(const QString& cacheKey,
                      CacheManifest* manifest,
                      QString* error = nullptr) const;
    bool validateCompleteEntry(
        const QString& cacheKey,
        CacheManifest* manifest = nullptr,
        QString* error = nullptr) const;
    bool createManifest(
        const MediaCacheIdentity& identity,
        qint64 fileSize,
        const QString& contentType,
        qint64 chunkSize,
        CacheManifest* manifest = nullptr,
        QString* error = nullptr);

    DiskChunkReadResult readVerifiedChunk(
        const QString& cacheKey,
        qint64 chunkIndex);
    bool commitChunk(const QString& cacheKey,
                     qint64 chunkIndex,
                     const QByteArray& bytes,
                     CacheManifest* updatedManifest = nullptr,
                     QString* error = nullptr);

    bool touch(const QString& cacheKey,
               qint64 utcMs,
               QString* error = nullptr);
    bool removeEntry(const QString& cacheKey,
                     QString* error = nullptr);

    QVector<CacheManifest> scanManifests(
        QStringList* diagnostics = nullptr) const;
    qsizetype discardInterruptedParts(
        QStringList* diagnostics = nullptr);

    QString manifestRelativePath(
        const QString& cacheKey) const;

private:
    bool saveManifest(const CacheManifest& manifest,
                      QString* error) const;
    bool invalidateChunk(CacheManifest* manifest,
                         qint64 chunkIndex,
                         QString* error);
    bool isValidCacheKey(const QString& cacheKey) const;
    bool isInsideRoot(const QString& path) const;
    QString entryPath(const QString& cacheKey) const;
    QString manifestPath(const QString& cacheKey) const;
    QString chunksPath(const QString& cacheKey) const;
    QString chunkPath(const QString& cacheKey,
                      qint64 chunkIndex) const;
    QString partPath(const QString& cacheKey,
                     qint64 chunkIndex) const;

    QString m_rootPath;
};

#endif // DISKCHUNKSTORE_H

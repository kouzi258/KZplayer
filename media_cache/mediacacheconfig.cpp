#include "media_cache/mediacacheconfig.h"
#include "user_data/applicationpaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include <QVariant>
#include <QtGlobal>

#include <limits>

namespace
{
constexpr qint64 kMiB = 1024LL * 1024;

QString defaultCacheRoot()
{
    QString base = QtMusicPaths::writableLocation(
        QStandardPaths::CacheLocation);
    if (base.trimmed().isEmpty())
    {
        base = QDir(QCoreApplication::applicationDirPath())
                   .filePath(QStringLiteral("cache"));
    }
    return QDir(base).filePath(QStringLiteral("media"));
}

qint64 bytesFromMiB(const QSettings& settings,
                    const QString& key,
                    qint64 fallbackBytes)
{
    bool ok = false;
    const qint64 value =
        settings.value(key, fallbackBytes / kMiB)
            .toLongLong(&ok);
    if (!ok || value <= 0)
    {
        return fallbackBytes;
    }
    if (value
        > std::numeric_limits<qint64>::max() / kMiB)
    {
        return std::numeric_limits<qint64>::max();
    }
    return value * kMiB;
}

int integerValue(const QSettings& settings,
                 const QString& key,
                 int fallback)
{
    bool ok = false;
    const int value =
        settings.value(key, fallback).toInt(&ok);
    return ok ? value : fallback;
}
}

MediaCacheConfig MediaCacheConfig::defaults()
{
    MediaCacheConfig config;
    config.rootPath = defaultCacheRoot();
    return config.normalized();
}

MediaCacheConfig MediaCacheConfig::fromSettings(
    const QSettings& settings)
{
    MediaCacheConfig config = defaults();
    config.enabled =
        settings.value(QStringLiteral("MediaCache/Enabled"),
                       config.enabled)
            .toBool();
    config.diskLimitBytes =
        bytesFromMiB(settings,
                     QStringLiteral("MediaCache/DiskLimitMiB"),
                     config.diskLimitBytes);
    config.memoryLimitBytes =
        bytesFromMiB(settings,
                     QStringLiteral("MediaCache/MemoryLimitMiB"),
                     config.memoryLimitBytes);
    bool chunkKiBOk = false;
    const qint64 chunkKiB =
        settings.value(QStringLiteral("MediaCache/ChunkSizeKiB"))
            .toLongLong(&chunkKiBOk);
    if (chunkKiBOk && chunkKiB > 0
        && chunkKiB
               <= std::numeric_limits<qint64>::max() / 1024)
    {
        config.chunkSizeBytes = chunkKiB * 1024;
    }

    config.maxMergedFetchBytes =
        bytesFromMiB(
            settings,
            QStringLiteral("MediaCache/MaxMergedFetchMiB"),
            config.maxMergedFetchBytes);
    config.partialTtlDays =
        integerValue(settings,
                     QStringLiteral("MediaCache/PartialTtlDays"),
                     config.partialTtlDays);
    config.completeTtlDays =
        integerValue(settings,
                     QStringLiteral("MediaCache/CompleteTtlDays"),
                     config.completeTtlDays);
    config.cleanupIntervalMinutes =
        integerValue(
            settings,
            QStringLiteral(
                "MediaCache/CleanupIntervalMinutes"),
            config.cleanupIntervalMinutes);

    const QString configuredRoot =
        settings.value(QStringLiteral("MediaCache/RootPath"))
            .toString()
            .trimmed();
    if (!configuredRoot.isEmpty())
    {
        config.rootPath =
            QDir::isAbsolutePath(configuredRoot)
                ? configuredRoot
                : QDir(defaultCacheRoot())
                      .absoluteFilePath(configuredRoot);
    }

    return config.normalized();
}

MediaCacheConfig MediaCacheConfig::normalized() const
{
    MediaCacheConfig result = *this;
    result.diskLimitBytes =
        qBound(64LL * kMiB,
               result.diskLimitBytes,
               1024LL * 1024 * kMiB);
    result.memoryLimitBytes =
        qBound(8LL * kMiB,
               result.memoryLimitBytes,
               4096LL * kMiB);
    result.chunkSizeBytes =
        qBound(64LL * 1024,
               result.chunkSizeBytes,
               8LL * kMiB);
    result.maxMergedFetchBytes =
        qBound(result.chunkSizeBytes,
               result.maxMergedFetchBytes,
               64LL * kMiB);
    result.maxMergedFetchBytes =
        (result.maxMergedFetchBytes
         / result.chunkSizeBytes)
        * result.chunkSizeBytes;
    result.partialTtlDays =
        qBound(1, result.partialTtlDays, 3650);
    result.completeTtlDays =
        qBound(result.partialTtlDays,
               result.completeTtlDays,
               3650);
    result.cleanupIntervalMinutes =
        qBound(5, result.cleanupIntervalMinutes, 1440);

    if (result.rootPath.trimmed().isEmpty())
    {
        result.rootPath = defaultCacheRoot();
    }
    result.rootPath =
        QDir::cleanPath(QDir(result.rootPath).absolutePath());
    return result;
}

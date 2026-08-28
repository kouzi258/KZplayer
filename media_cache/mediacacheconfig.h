#ifndef MEDIACACHECONFIG_H
#define MEDIACACHECONFIG_H

#include <QMetaType>
#include <QString>
#include <QtGlobal>

class QSettings;

struct MediaCacheConfig
{
    bool enabled = true;
    qint64 diskLimitBytes = 2048LL * 1024 * 1024;
    qint64 memoryLimitBytes = 64LL * 1024 * 1024;
    qint64 chunkSizeBytes = 512LL * 1024;
    qint64 maxMergedFetchBytes = 4LL * 1024 * 1024;
    int partialTtlDays = 7;
    int completeTtlDays = 30;
    int cleanupIntervalMinutes = 30;
    QString rootPath;

    static MediaCacheConfig defaults();
    static MediaCacheConfig fromSettings(
        const QSettings& settings);

    MediaCacheConfig normalized() const;
};

Q_DECLARE_METATYPE(MediaCacheConfig)

#endif // MEDIACACHECONFIG_H

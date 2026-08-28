#include "media_cache/cacheindex.h"
#include "media_cache/cachejanitor.h"
#include "media_cache/cachemanifest.h"
#include "media_cache/diskchunkstore.h"
#include "media_cache/mediacachekey.h"

#include <QDateTime>
#include <QTemporaryDir>
#include <QTest>

class CacheJanitorTest : public QObject
{
    Q_OBJECT

private slots:
    void evictsExpiredPartialAndProtectsActiveEntry();
};

namespace
{
CacheManifest createPartial(
    DiskChunkStore& store,
    const char* mediaId,
    qint64 access)
{
    const MediaCacheIdentity identity{
        QString::fromLatin1(mediaId),
        QStringLiteral("etag:\"v1\""),
        QStringLiteral("standard")};
    CacheManifest manifest;
    store.createManifest(
        identity,
        512,
        QStringLiteral("audio/mpeg"),
        512,
        &manifest);
    manifest.setLastAccessUtcMs(access);
    return manifest;
}
}

void CacheJanitorTest::
    evictsExpiredPartialAndProtectsActiveEntry()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    DiskChunkStore store(temporary.path());
    QVERIFY(store.initialize());
    CacheIndex index(temporary.path());
    QVERIFY(index.open());

    const qint64 oldAccess =
        QDateTime::currentMSecsSinceEpoch()
        - 8LL * 24 * 60 * 60 * 1000;
    const CacheManifest expired =
        createPartial(store, "expired", oldAccess);
    const CacheManifest protectedEntry =
        createPartial(store, "protected", oldAccess);
    QVERIFY(index.upsert(
        expired.summary(
            store.manifestRelativePath(
                expired.cacheKey()))));
    QVERIFY(index.upsert(
        protectedEntry.summary(
            store.manifestRelativePath(
                protectedEntry.cacheKey()))));

    MediaCacheConfig config = MediaCacheConfig::defaults();
    config.rootPath = temporary.path();
    CacheJanitor janitor(config, &store, &index);
    janitor.setProtectedCacheKeys(
        QSet<QString>{protectedEntry.cacheKey()});
    janitor.runNow();

    CacheEntrySummary foundSummary;
    bool found = true;
    QVERIFY(index.find(
        expired.cacheKey(),
        &foundSummary,
        &found));
    QVERIFY(!found);
    QVERIFY(index.find(
        protectedEntry.cacheKey(),
        &foundSummary,
        &found));
    QVERIFY(found);
}

QTEST_APPLESS_MAIN(CacheJanitorTest)

#include "tst_cachejanitor.moc"

#include "media_cache/cacheindex.h"
#include "media_cache/cachemanifest.h"
#include "media_cache/mediacachekey.h"

#include <QTemporaryDir>
#include <QTest>

class CacheIndexTest : public QObject
{
    Q_OBJECT

private slots:
    void persistsAndFindsLatestComplete();
    void rebuildUsesManifestSnapshot();
    void rejectsExternalManifestPath();
};

namespace
{
CacheEntrySummary summary(const char* mediaId,
                          const char* version,
                          qint64 access,
                          bool complete)
{
    const MediaCacheIdentity identity{
        QString::fromLatin1(mediaId),
        QString::fromLatin1(version),
        QStringLiteral("standard")};
    const QString key =
        MediaCacheKey::fromIdentity(identity);
    CacheManifest manifest = CacheManifest::create(
        key,
        identity,
        1024,
        QStringLiteral("audio/mpeg"),
        512,
        access);
    if (complete)
    {
        const QByteArray hash(32, '\x11');
        manifest.recordChunk(0, 512, hash);
        manifest.recordChunk(1, 512, hash);
    }
    return manifest.summary(
        key + QStringLiteral("/manifest.json"));
}
}

void CacheIndexTest::persistsAndFindsLatestComplete()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    CacheIndex index(temporary.path());
    QVERIFY(index.open());

    const CacheEntrySummary older =
        summary("music", "etag:a", 1000, true);
    const CacheEntrySummary newer =
        summary("music", "etag:b", 2000, true);
    const CacheEntrySummary partial =
        summary("music", "etag:c", 3000, false);
    QVERIFY(index.upsert(older));
    QVERIFY(index.upsert(newer));
    QVERIFY(index.upsert(partial));

    CacheEntrySummary foundSummary;
    bool found = false;
    QVERIFY(index.findLatestComplete(
        QStringLiteral("music"),
        QStringLiteral("standard"),
        &foundSummary,
        &found));
    QVERIFY(found);
    QCOMPARE(foundSummary.cacheKey, newer.cacheKey);

    qint64 total = 0;
    QVERIFY(index.totalStoredBytes(&total));
    QCOMPARE(total, qint64(2048));
}

void CacheIndexTest::rebuildUsesManifestSnapshot()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    CacheIndex index(temporary.path());
    QVERIFY(index.open());

    const CacheEntrySummary stale =
        summary("stale", "etag:a", 1000, false);
    const CacheEntrySummary current =
        summary("current", "etag:b", 2000, true);
    QVERIFY(index.upsert(stale));
    QVERIFY(index.rebuild({current}));

    qint64 count = 0;
    QVERIFY(index.entryCount(&count));
    QCOMPARE(count, qint64(1));

    CacheEntrySummary foundSummary;
    bool found = true;
    QVERIFY(index.find(
        stale.cacheKey,
        &foundSummary,
        &found));
    QVERIFY(!found);
}

void CacheIndexTest::rejectsExternalManifestPath()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    CacheIndex index(temporary.path());
    QVERIFY(index.open());

    CacheEntrySummary invalid =
        summary("music", "etag:a", 1000, false);
    invalid.manifestRelativePath =
        QStringLiteral("../outside/manifest.json");
    QVERIFY(!index.upsert(invalid));
}

QTEST_GUILESS_MAIN(CacheIndexTest)

#include "tst_cacheindex.moc"

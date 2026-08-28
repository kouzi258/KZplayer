#include "media_cache/diskchunkstore.h"
#include "media_cache/mediacachekey.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

class DiskChunkStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void commitsAndReadsVerifiedChunk();
    void rejectsCorruptChunk();
    void discardsInterruptedPart();
};

namespace
{
MediaCacheIdentity identity()
{
    return MediaCacheIdentity{
        QStringLiteral("music-7"),
        QStringLiteral("last-modified:version-2"),
        QStringLiteral("standard")};
}
}

void DiskChunkStoreTest::commitsAndReadsVerifiedChunk()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    DiskChunkStore store(temporary.path());
    QVERIFY(store.initialize());

    CacheManifest manifest;
    QVERIFY(store.createManifest(
        identity(),
        700,
        QStringLiteral("audio/mpeg"),
        512,
        &manifest));
    const QByteArray bytes(512, '\x5a');
    QVERIFY(store.commitChunk(
        manifest.cacheKey(),
        0,
        bytes));

    const DiskChunkReadResult result =
        store.readVerifiedChunk(manifest.cacheKey(), 0);
    QVERIFY(result.status == DiskChunkReadStatus::Hit);
    QCOMPARE(result.bytes, bytes);
}

void DiskChunkStoreTest::rejectsCorruptChunk()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    DiskChunkStore store(temporary.path());
    QVERIFY(store.initialize());

    CacheManifest manifest;
    QVERIFY(store.createManifest(
        identity(),
        512,
        QStringLiteral("audio/mpeg"),
        512,
        &manifest));
    QVERIFY(store.commitChunk(
        manifest.cacheKey(),
        0,
        QByteArray(512, '\x01')));

    const QString chunkPath =
        temporary.path()
        + QLatin1Char('/')
        + manifest.cacheKey()
        + QStringLiteral("/chunks/00000000.chunk");
    QFile corrupt(chunkPath);
    QVERIFY(corrupt.open(
        QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(corrupt.write(QByteArray(512, '\x02')),
             qint64(512));
    corrupt.close();

    const DiskChunkReadResult result =
        store.readVerifiedChunk(manifest.cacheKey(), 0);
    QVERIFY(result.status == DiskChunkReadStatus::Corrupt);
    QVERIFY(!QFile::exists(chunkPath));

    CacheManifest reloaded;
    QVERIFY(store.loadManifest(
        manifest.cacheKey(),
        &reloaded));
    QVERIFY(!reloaded.hasChunk(0));
}

void DiskChunkStoreTest::discardsInterruptedPart()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    DiskChunkStore store(temporary.path());
    QVERIFY(store.initialize());

    CacheManifest manifest;
    QVERIFY(store.createManifest(
        identity(),
        512,
        QStringLiteral("audio/mpeg"),
        512,
        &manifest));
    const QString partPath =
        temporary.path()
        + QLatin1Char('/')
        + manifest.cacheKey()
        + QStringLiteral("/chunks/00000000.part");
    QFile part(partPath);
    QVERIFY(part.open(QIODevice::WriteOnly));
    QVERIFY(part.write("partial") > 0);
    part.close();

    QCOMPARE(store.discardInterruptedParts(),
             qsizetype(1));
    QVERIFY(!QFile::exists(partPath));
}

QTEST_APPLESS_MAIN(DiskChunkStoreTest)

#include "tst_diskchunkstore.moc"

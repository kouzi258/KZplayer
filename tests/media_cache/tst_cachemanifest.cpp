#include "media_cache/cachemanifest.h"
#include "media_cache/mediacachekey.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

class CacheManifestTest : public QObject
{
    Q_OBJECT

private slots:
    void roundTripsVerifiedChunks();
    void rejectsInconsistentTotals();
    void neverSerializesOriginSecrets();
};

namespace
{
MediaCacheIdentity identity()
{
    return MediaCacheIdentity{
        QStringLiteral("music-42"),
        QStringLiteral("etag:\"version-1\""),
        QStringLiteral("lossless")};
}
}

void CacheManifestTest::roundTripsVerifiedChunks()
{
    const MediaCacheIdentity source = identity();
    CacheManifest manifest = CacheManifest::create(
        MediaCacheKey::fromIdentity(source),
        source,
        1200,
        QStringLiteral("audio/mpeg"),
        512,
        1000);
    QVERIFY(manifest.isValid());

    const QByteArray hash(32, '\x2a');
    QVERIFY(manifest.recordChunk(0, 512, hash));
    QVERIFY(manifest.recordChunk(2, 176, hash));
    QCOMPARE(manifest.storedBytes(), qint64(688));
    QVERIFY(!manifest.isComplete());

    CacheManifest restored;
    QString error;
    QVERIFY2(CacheManifest::fromJson(
                 manifest.toJson(),
                 &restored,
                 &error),
             qPrintable(error));
    QCOMPARE(restored.cacheKey(), manifest.cacheKey());
    QCOMPARE(restored.chunkCount(), qint64(3));
    QCOMPARE(restored.chunk(2).sha256, hash);
}

void CacheManifestTest::rejectsInconsistentTotals()
{
    const MediaCacheIdentity source = identity();
    CacheManifest manifest = CacheManifest::create(
        MediaCacheKey::fromIdentity(source),
        source,
        1024,
        QStringLiteral("audio/flac"),
        512,
        1000);
    QJsonObject object =
        QJsonDocument::fromJson(manifest.toJson())
            .object();
    object.insert(QStringLiteral("storedBytes"),
                  QStringLiteral("512"));

    CacheManifest restored;
    QVERIFY(!CacheManifest::fromJson(
        QJsonDocument(object).toJson(
            QJsonDocument::Compact),
        &restored));
}

void CacheManifestTest::neverSerializesOriginSecrets()
{
    const MediaCacheIdentity source = identity();
    const QByteArray json = CacheManifest::create(
                                MediaCacheKey::fromIdentity(source),
                                source,
                                512,
                                QStringLiteral("audio/mpeg"),
                                512,
                                1000)
                                .toJson();
    QVERIFY(!json.contains("https://"));
    QVERIFY(!json.contains("Authorization"));
    QVERIFY(!json.contains("token="));
    QVERIFY(!json.contains("test-token"));
}

QTEST_APPLESS_MAIN(CacheManifestTest)

#include "tst_cachemanifest.moc"

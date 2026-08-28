#include "media_cache/mediacachekey.h"

#include <QTest>

class MediaCacheKeyTest : public QObject
{
    Q_OBJECT

private slots:
    void stableForSameIdentity();
    void separatesFieldBoundaries();
    void rejectsMissingIdentity();
};

void MediaCacheKeyTest::stableForSameIdentity()
{
    const MediaCacheIdentity identity{
        QStringLiteral("music-42"),
        QStringLiteral("etag:\"abc\""),
        QStringLiteral("lossless")};
    const QString first =
        MediaCacheKey::fromIdentity(identity);
    const QString second =
        MediaCacheKey::fromIdentity(identity);
    QCOMPARE(first, second);
    QCOMPARE(first.size(), qsizetype(64));
    QVERIFY(!first.contains(QStringLiteral("test-token")));
}

void MediaCacheKeyTest::separatesFieldBoundaries()
{
    const QString first =
        MediaCacheKey::fromIdentity(
            {QStringLiteral("ab"),
             QStringLiteral("c"),
             QString()});
    const QString second =
        MediaCacheKey::fromIdentity(
            {QStringLiteral("a"),
             QStringLiteral("bc"),
             QString()});
    QVERIFY(!first.isEmpty());
    QVERIFY(first != second);
}

void MediaCacheKeyTest::rejectsMissingIdentity()
{
    QVERIFY(MediaCacheKey::fromIdentity({}).isEmpty());
    QVERIFY(
        MediaCacheKey::fromIdentity(
            {QStringLiteral("music"),
             QString(),
             QStringLiteral("default")})
            .isEmpty());
}

QTEST_APPLESS_MAIN(MediaCacheKeyTest)

#include "tst_mediacachekey.moc"

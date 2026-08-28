#include "media_cache/httpbyterange.h"

#include <QTest>

class HttpByteRangeTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesRequestRanges();
    void classifiesRequestFailures();
    void parsesContentRanges();
};

void HttpByteRangeTest::parsesRequestRanges()
{
    const auto closed =
        HttpByteRange::parseRequest("bytes=100-299", 1000);
    QVERIFY(closed.kind == HttpByteRangeKind::Single);
    QCOMPARE(closed.range.start, 100);
    QCOMPARE(closed.range.end, 299);

    const auto open =
        HttpByteRange::parseRequest("bytes=500-", 1000);
    QVERIFY(open.kind == HttpByteRangeKind::Single);
    QCOMPARE(open.range.start, 500);
    QCOMPARE(open.range.end, 999);

    const auto suffix =
        HttpByteRange::parseRequest("bytes=-1200", 1000);
    QVERIFY(suffix.kind == HttpByteRangeKind::Single);
    QCOMPARE(suffix.range.start, 0);
    QCOMPARE(suffix.range.end, 999);

    const auto absent =
        HttpByteRange::parseRequest({}, 1000, false);
    QVERIFY(absent.kind == HttpByteRangeKind::Absent);
}

void HttpByteRangeTest::classifiesRequestFailures()
{
    QVERIFY(
        HttpByteRange::parseRequest("items=0-1", 1000).kind
        == HttpByteRangeKind::Invalid);
    QVERIFY(
        HttpByteRange::parseRequest("bytes=9-3", 1000).kind
        == HttpByteRangeKind::Invalid);
    QVERIFY(
        HttpByteRange::parseRequest("bytes=-0", 1000).kind
        == HttpByteRangeKind::Invalid);
    QVERIFY(
        HttpByteRange::parseRequest("bytes=1000-", 1000)
            .kind
        == HttpByteRangeKind::Unsatisfiable);
    QVERIFY(
        HttpByteRange::parseRequest(
            "bytes=0-99,200-299",
            1000)
            .kind
        == HttpByteRangeKind::Multipart);
}

void HttpByteRangeTest::parsesContentRanges()
{
    const auto range =
        HttpByteRange::parseContentRange(
            "bytes 100-299/1000");
    QVERIFY(range.kind == HttpContentRangeKind::Range);
    QCOMPARE(range.range.start, 100);
    QCOMPARE(range.range.end, 299);
    QCOMPARE(range.totalSize, 1000);

    const auto unsatisfied =
        HttpByteRange::parseContentRange("bytes */1000");
    QVERIFY(
        unsatisfied.kind
        == HttpContentRangeKind::Unsatisfied);
    QCOMPARE(unsatisfied.totalSize, 1000);

    QVERIFY(
        HttpByteRange::parseContentRange(
            "bytes 100-1000/1000")
            .kind
        == HttpContentRangeKind::Invalid);
}

QTEST_APPLESS_MAIN(HttpByteRangeTest)

#include "tst_httpbyterange.moc"

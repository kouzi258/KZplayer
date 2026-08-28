#include "media_cache/remoterangefetcher.h"

#include <QTest>

class RemoteRangeFetcherContractTest : public QObject
{
    Q_OBJECT

private slots:
    void validatesStableRangeRequest();
    void rejectsWeakEntityTagWithoutFallback();
};

void RemoteRangeFetcherContractTest::
    validatesStableRangeRequest()
{
    RemoteRangeRequest request;
    request.requestId = 1;
    request.originUrl =
        QUrl(QStringLiteral("https://example.invalid/media"));
    request.range = ByteSpan{0, 511};
    request.expectedTotalSize = 1024;
    request.strongEtag = QStringLiteral("\"version-1\"");
    QVERIFY(request.isValid());
}

void RemoteRangeFetcherContractTest::
    rejectsWeakEntityTagWithoutFallback()
{
    RemoteRangeRequest request;
    request.requestId = 1;
    request.originUrl =
        QUrl(QStringLiteral("https://example.invalid/media"));
    request.range = ByteSpan{0, 511};
    request.expectedTotalSize = 1024;
    request.strongEtag = QStringLiteral("W/\"version-1\"");
    QVERIFY(!request.isValid());

    request.lastModified =
        QStringLiteral("Mon, 27 Jul 2026 10:00:00 GMT");
    QVERIFY(request.isValid());
}

QTEST_APPLESS_MAIN(RemoteRangeFetcherContractTest)

#include "tst_remoterangefetcher_contract.moc"

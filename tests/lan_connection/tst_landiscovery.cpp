#include "lan_connection/manualdiscoverysource.h"

#include <QtTest>

class LanDiscoveryTest final : public QObject
{
    Q_OBJECT

private slots:
    void normalizesManualHttpsAddresses();
    void rejectsUnsafeManualAddresses();
};

void LanDiscoveryTest::normalizesManualHttpsAddresses()
{
    QString error;
    QCOMPARE(
        ManualLanDiscoverySource::normalizeAddress(
            QStringLiteral("192.168.1.8"), &error),
        QUrl(QStringLiteral("https://192.168.1.8:9001/")));
    QCOMPARE(
        ManualLanDiscoverySource::normalizeAddress(
            QStringLiteral("https://music-box.local:9443"), &error),
        QUrl(QStringLiteral("https://music-box.local:9443/")));
}

void LanDiscoveryTest::rejectsUnsafeManualAddresses()
{
    QString error;
    QVERIFY(ManualLanDiscoverySource::normalizeAddress(
                QStringLiteral("http://192.168.1.8:9001"), &error).isEmpty());
    QVERIFY(!error.isEmpty());
    QVERIFY(ManualLanDiscoverySource::normalizeAddress(
                QStringLiteral("https://user:pass@host:9001"), &error).isEmpty());
    QVERIFY(ManualLanDiscoverySource::normalizeAddress(
                QStringLiteral("https://host:9001/path?q=secret"), &error).isEmpty());
}

QTEST_MAIN(LanDiscoveryTest)
#include "tst_landiscovery.moc"

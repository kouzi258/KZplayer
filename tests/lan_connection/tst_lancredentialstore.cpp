#include "lan_connection/lancredentialstore.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class LanCredentialStoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void ephemeralStoreRoundTripsAndRemoves();
    void persistentStoreNeverWritesPlainToken();
};

void LanCredentialStoreTest::ephemeralStoreRoundTripsAndRemoves()
{
    EphemeralLanCredentialStore store;
    LanServerCredential credential;
    credential.serverId = QStringLiteral("server-a");
    credential.baseUrl = QUrl(QStringLiteral("https://192.168.1.2:9001"));
    credential.certificateSha256 = QByteArray(32, '\x2a');
    credential.deviceId = QStringLiteral("device-a");
    credential.bearerToken = QByteArrayLiteral("token-a");

    QString error;
    QVERIFY2(store.save(credential, &error), qPrintable(error));
    const auto loaded = store.load(credential.serverId, &error);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->bearerToken, credential.bearerToken);
    QCOMPARE(store.loadAll(&error).size(), 1);
    QVERIFY(store.remove(credential.serverId, &error));
    QVERIFY(!store.load(credential.serverId, &error).has_value());
}

void LanCredentialStoreTest::persistentStoreNeverWritesPlainToken()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    DpapiLanCredentialStore store(directory.path());
    if (!store.persistenceAvailable())
    {
        QSKIP("DPAPI persistence is available only on Windows");
    }

    LanServerCredential credential;
    credential.serverId = QStringLiteral("server-secret");
    credential.baseUrl = QUrl(QStringLiteral("https://127.0.0.1:9001"));
    credential.certificateSha256 = QByteArray(32, '\x12');
    credential.deviceId = QStringLiteral("device-secret");
    credential.bearerToken = QByteArrayLiteral("plain-token-must-not-appear");

    QString error;
    QVERIFY2(store.save(credential, &error), qPrintable(error));
    const auto loaded = store.load(credential.serverId, &error);
    QVERIFY2(loaded.has_value(), qPrintable(error));
    QCOMPARE(loaded->bearerToken, credential.bearerToken);

    const QStringList files = QDir(directory.path()).entryList(QDir::Files);
    QCOMPARE(files.size(), 1);
    QFile file(QDir(directory.path()).filePath(files.first()));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(!file.readAll().contains(credential.bearerToken));
}

QTEST_MAIN(LanCredentialStoreTest)
#include "tst_lancredentialstore.moc"

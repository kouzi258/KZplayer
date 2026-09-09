#include "account_sync/accountcredentialstore.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace
{
AccountCredential testCredential()
{
    AccountCredential credential;
    credential.serverId = QStringLiteral("server-a");
    credential.userId = QStringLiteral("user-a");
    credential.username = QStringLiteral("alice");
    credential.displayName = QStringLiteral("Alice");
    credential.roles = {QStringLiteral("user")};
    credential.accessToken = QByteArrayLiteral("access-token-must-never-persist");
    credential.refreshToken = QByteArrayLiteral("refresh-token-must-be-protected");
    credential.accessExpiresAtMs = QDateTime::currentMSecsSinceEpoch() + 3600000;
    credential.refreshExpiresAtMs = QDateTime::currentMSecsSinceEpoch() + 86400000;
    return credential;
}
}

class AccountCredentialStoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void ephemeralStoreKeepsSessionInMemory();
    void persistentStoreRestoresOnlyProtectedRefreshCredential();
};

void AccountCredentialStoreTest::ephemeralStoreKeepsSessionInMemory()
{
    EphemeralAccountCredentialStore store;
    const AccountCredential credential = testCredential();
    QString error;
    QVERIFY2(store.save(credential, &error), qPrintable(error));
    const auto loaded = store.load(credential.serverId, &error);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->accessToken, credential.accessToken);
    QCOMPARE(loaded->refreshToken, credential.refreshToken);
    QVERIFY(!store.persistenceAvailable());
    QVERIFY(store.remove(credential.serverId, &error));
    QVERIFY(!store.load(credential.serverId, &error).has_value());
}

void AccountCredentialStoreTest::persistentStoreRestoresOnlyProtectedRefreshCredential()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    DpapiAccountCredentialStore store(directory.path());
    if (!store.persistenceAvailable())
    {
        QSKIP("DPAPI persistence is available only on Windows");
    }

    const AccountCredential credential = testCredential();
    QString error;
    QVERIFY2(store.save(credential, &error), qPrintable(error));

    const QStringList files = QDir(directory.path()).entryList(QDir::Files);
    QCOMPARE(files.size(), 1);
    QFile file(QDir(directory.path()).filePath(files.first()));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray serialized = file.readAll();
    QVERIFY(!serialized.contains(credential.accessToken));
    QVERIFY(!serialized.contains(credential.refreshToken));

    const auto loaded = store.load(credential.serverId, &error);
    QVERIFY2(loaded.has_value(), qPrintable(error));
    QVERIFY(loaded->accessToken.isEmpty());
    QCOMPARE(loaded->refreshToken, credential.refreshToken);
    QCOMPARE(loaded->displayName, credential.displayName);
}

QTEST_MAIN(AccountCredentialStoreTest)
#include "tst_accountcredentialstore.moc"

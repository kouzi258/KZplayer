#include "library_core/librarycore.h"
#include "library_core/libraryusersyncstore.h"

#include <QDir>
#include <QTemporaryDir>
#include <QTest>

namespace
{
PendingUserMutation favoriteMutation(bool liked)
{
    PendingUserMutation mutation;
    mutation.accountId = QStringLiteral("account-1");
    mutation.entityType = QStringLiteral("favorite");
    mutation.entityId = QStringLiteral("track-1");
    mutation.payload.insert(QStringLiteral("liked"), liked);
    return mutation;
}

}

class LibraryUserSyncStoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void compactsUnsentFavoriteToggles();
    void persistsPendingMutationsAcrossRestart();
};

void LibraryUserSyncStoreTest::compactsUnsentFavoriteToggles()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryCore library;
    LibraryOpenOptions options;
    options.databasePath = databasePath;
    QVERIFY(library.open(options).isReady());

    LibraryUserSyncStore store(databasePath);
    QString error;
    QVERIFY2(store.initialize(&error), qPrintable(error));
    QVERIFY2(store.enqueue(favoriteMutation(true), &error), qPrintable(error));
    QVERIFY2(store.enqueue(favoriteMutation(false), &error), qPrintable(error));
    const QList<PendingUserMutation> pending = store.pending(
        QStringLiteral("account-1"), 10, &error);
    QCOMPARE(pending.size(), 1);
    QCOMPARE(pending.constFirst().payload.value(QStringLiteral("liked")).toBool(), false);
}

void LibraryUserSyncStoreTest::persistsPendingMutationsAcrossRestart()
{
    QTemporaryDir temporary;
    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryCore library;
    LibraryOpenOptions options;
    options.databasePath = databasePath;
    QVERIFY(library.open(options).isReady());
    QString error;
    {
        LibraryUserSyncStore first(databasePath);
        QVERIFY(first.enqueue(favoriteMutation(true), &error));
    }
    LibraryUserSyncStore reopened(databasePath);
    const QList<PendingUserMutation> pending = reopened.pending(
        QStringLiteral("account-1"), 10, &error);
    QCOMPARE(pending.size(), 1);
    QVERIFY(reopened.acknowledge(pending.constFirst().mutationId, 7, &error));
    QCOMPARE(reopened.pending(QStringLiteral("account-1"), 10, &error).size(), 0);
}

QTEST_MAIN(LibraryUserSyncStoreTest)
#include "tst_libraryusersyncstore.moc"

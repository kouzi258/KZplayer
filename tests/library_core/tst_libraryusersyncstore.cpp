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
    void keepsDeviceFavoriteOverridesOutOfServerMutations();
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

void LibraryUserSyncStoreTest::keepsDeviceFavoriteOverridesOutOfServerMutations()
{
    QTemporaryDir temporary;
    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryCore library;
    LibraryOpenOptions options;
    options.databasePath = databasePath;
    QVERIFY(library.open(options).isReady());

    RemoteCatalogEntry entry;
    entry.mediaId = QStringLiteral("remote-track");
    entry.versionTag = QStringLiteral("v1");
    entry.title = QStringLiteral("Remote Track");
    entry.streamUrl = QUrl(QStringLiteral("https://server.test/media/remote-track"));
    RemoteCatalogSnapshot snapshot;
    snapshot.serverId = QStringLiteral("server-1");
    snapshot.protocolVersion = 1;
    snapshot.revision = 1;
    snapshot.entries = {entry};
    QString error;
    QVERIFY2(library.applyRemoteSnapshot(snapshot, &error), qPrintable(error));
    const QString assetId = library.tracks(LibraryView::Remote).constFirst().assetId;

    LibraryUserSyncStore store(databasePath);
    QVERIFY2(store.setFavorite(assetId, true, QStringLiteral("account-1"), 0, &error),
             qPrintable(error));
    QCOMPARE(store.pendingCount(QStringLiteral("account-1"), &error), 1);
    QVERIFY2(store.setFavoriteDeviceOverride(
                 assetId, QStringLiteral("account-1"), true, true, &error),
             qPrintable(error));
    QCOMPARE(store.pendingCount(QStringLiteral("account-1"), &error), 0);

    RemoteUserDataChange remoteRemoval;
    remoteRemoval.entityType = QStringLiteral("favorite");
    remoteRemoval.entityId = assetId;
    remoteRemoval.revision = 2;
    remoteRemoval.payload.insert(QStringLiteral("liked"), false);
    QVERIFY2(store.applyRemoteChanges(
                 QStringLiteral("account-1"), {remoteRemoval}, 2, false, &error),
             qPrintable(error));
    QCOMPARE(library.tracks(LibraryView::Favorites).size(), 1);

    QVERIFY2(store.setFavoriteDeviceOverride(
                 assetId, QStringLiteral("account-1"), false, false, &error),
             qPrintable(error));
    QCOMPARE(library.tracks(LibraryView::Favorites).size(), 0);
    QVERIFY2(store.setFavorite(assetId, true, QStringLiteral("account-1"), 2, &error),
             qPrintable(error));
    QCOMPARE(library.tracks(LibraryView::Favorites).size(), 1);
    QCOMPARE(store.pendingCount(QStringLiteral("account-1"), &error), 1);
}

QTEST_MAIN(LibraryUserSyncStoreTest)
#include "tst_libraryusersyncstore.moc"

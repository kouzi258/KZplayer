#include "library_core/librarycore.h"
#include "library_core/libraryuserdatacoordinator.h"
#include "library_core/libraryusersyncstore.h"

#include <QDir>
#include <QSemaphore>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <memory>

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

SyncedInboxMessage inboxMessage(const QString& messageId, const QString& accountId)
{
    SyncedInboxMessage message;
    message.messageId = messageId;
    message.accountId = accountId;
    message.title = QStringLiteral("Message title");
    message.body = QStringLiteral("Message body");
    message.category = QStringLiteral("system");
    message.sender = QStringLiteral("QtMusic");
    message.receivedAt = QStringLiteral("2026-10-15T08:00:00.000Z");
    message.revision = 1;
    return message;
}

RemoteUserDataChange unreadInboxChange(const QString& messageId, qint64 revision)
{
    RemoteUserDataChange change;
    change.entityType = QStringLiteral("inboxState");
    change.entityId = messageId;
    change.revision = revision;
    change.payload = {
        {QStringLiteral("readAtMs"), QJsonValue::Null},
        {QStringLiteral("archivedAtMs"), QJsonValue::Null},
        {QStringLiteral("deletedAtMs"), QJsonValue::Null}
    };
    return change;
}

}

class LibraryUserSyncStoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void compactsUnsentFavoriteToggles();
    void persistsPendingMutationsAcrossRestart();
    void keepsDeviceFavoriteOverridesOutOfServerMutations();
    void favoriteSurvivesConcurrentCatalogWrite();
    void interactiveFavoriteDoesNotBlockOnWriter();
    void createsLocalPlaylistWithoutAccount();
    void resolvesSnapshotTitleForRemoteHistoryAndPlaylistItems();
    void preservesPendingInboxStateDuringRefresh_data();
    void preservesPendingInboxStateDuringRefresh();
    void readsRestoresAndDeletesArchivedMessages();
    void acknowledgingOlderInboxMutationKeepsNewerMutation();
    void keepsCachedInboxContentUntilSnapshotCompletes();
    void acceptsInboxMessageWithEmptyMetadata();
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

void LibraryUserSyncStoreTest::favoriteSurvivesConcurrentCatalogWrite()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    LibraryOpenOptions options;
    options.databasePath = temporary.filePath("library.db");
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    RemoteCatalogEntry entry;
    entry.mediaId = "track";
    entry.title = "Track";
    entry.versionTag = "v1";
    entry.streamUrl = QUrl("https://example.invalid/track");
    RemoteCatalogSnapshot snapshot;
    snapshot.serverId = "server";
    snapshot.protocolVersion = 1;
    snapshot.revision = 1;
    snapshot.entries = {entry};
    QString error;
    QVERIFY2(library.applyRemoteSnapshot(snapshot, &error), qPrintable(error));
    const auto remote = library.tracks(LibraryView::Remote);
    QCOMPARE(remote.size(), 1);
    const auto id = remote.first().assetId;

    // A scanner has its own connection and may already be writing when the
    // user clicks the favorite button. Keep this transaction short and bounded.
    QSemaphore started;
    bool acquired = false;
    std::unique_ptr<QThread> writer(QThread::create([&] {
        const auto name = QStringLiteral("test_favorite_concurrent_writer");
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(options.databasePath);
            acquired = db.open() && QSqlQuery(db).exec("BEGIN IMMEDIATE");
            started.release();
            if (acquired) {
                QThread::msleep(120);
                db.commit();
            }
        }
        QSqlDatabase::removeDatabase(name);
    }));
    writer->start();
    started.acquire();
    LibraryUserSyncStore store(options.databasePath);
    const bool saved = store.setFavorite(id, true, "account", 0, &error);
    writer->wait();
    QVERIFY(acquired);
    QVERIFY2(saved, qPrintable(error));
    QCOMPARE(library.tracks(LibraryView::Favorites).size(), 1);
    QCOMPARE(store.pendingCount("account", &error), 1);
}

void LibraryUserSyncStoreTest::interactiveFavoriteDoesNotBlockOnWriter()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    LibraryOpenOptions options;
    options.databasePath = temporary.filePath("library.db");
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    LibraryUserDataCoordinator coordinator(&library, options.databasePath);
    HostMediaTrack track;
    track.mediaId = "missing";
    const QString name = QStringLiteral("test_favorite_busy");
    {
        auto writer = QSqlDatabase::addDatabase("QSQLITE", name);
        writer.setDatabaseName(options.databasePath);
        QVERIFY(writer.open());
        QVERIFY(QSqlQuery(writer).exec("BEGIN IMMEDIATE"));
        QString error;
        QElapsedTimer timer;
        timer.start();
        QCOMPARE(coordinator.trySetFavorite(track, true, &error), FavoriteWriteResult::Busy);
        QVERIFY(timer.elapsed() < 500);
        QVERIFY(writer.rollback());
        // A missing asset must not be retried like a temporary writer lock.
        QCOMPARE(coordinator.trySetFavorite(track, true, &error), FavoriteWriteResult::Failed);
        QVERIFY(!error.isEmpty());
    }
    QSqlDatabase::removeDatabase(name);
}

void LibraryUserSyncStoreTest::createsLocalPlaylistWithoutAccount()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString databasePath = QDir(temporary.path()).filePath(
        QStringLiteral("library.db"));
    LibraryCore library;
    LibraryOpenOptions options;
    options.databasePath = databasePath;
    QVERIFY(library.open(options).isReady());

    LibraryUserDataCoordinator coordinator(
        &library, databasePath, QString());
    QString playlistId;
    QString error;
    QVERIFY2(coordinator.createPlaylist(
                 QStringLiteral("本地歌单"),
                 QString(),
                 QString(),
                 &playlistId,
                 &error),
             qPrintable(error));
    QCOMPARE(library.playlists(&error).size(), 1);
    QCOMPARE(library.playlists(&error).constFirst().name,
             QStringLiteral("本地歌单"));
}

void LibraryUserSyncStoreTest::resolvesSnapshotTitleForRemoteHistoryAndPlaylistItems()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryCore library;
    LibraryOpenOptions options;
    options.databasePath = databasePath;
    QVERIFY(library.open(options).isReady());

    // history / playlistItem 变更都要求目标资产已存在于本地，否则会在 resolve 阶段被跳过。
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

    RemoteUserDataChange playlist;
    playlist.entityType = QStringLiteral("playlist");
    playlist.entityId = QStringLiteral("playlist-1");
    playlist.revision = 2;
    playlist.payload.insert(QStringLiteral("title"), QStringLiteral("云端歌单"));

    RemoteUserDataChange playlistItem;
    playlistItem.entityType = QStringLiteral("playlistItem");
    playlistItem.entityId = QStringLiteral("item-1");
    playlistItem.revision = 2;
    playlistItem.payload.insert(QStringLiteral("playlistId"), QStringLiteral("playlist-1"));
    playlistItem.payload.insert(QStringLiteral("mediaId"), assetId);
    playlistItem.payload.insert(QStringLiteral("position"), 1);

    RemoteUserDataChange history;
    history.entityType = QStringLiteral("history");
    history.entityId = QStringLiteral("history-1");
    history.revision = 2;
    history.payload.insert(QStringLiteral("mediaId"), assetId);
    history.payload.insert(QStringLiteral("playedAtMs"), static_cast<qint64>(1700000000000LL));
    history.payload.insert(QStringLiteral("positionMs"), 4200);

    // 回归点：snapshot_title 是 NOT NULL，而远端 history / playlistItem payload 都不含标题。
    // 曾经绑定空 QString（= SQL NULL），整批同步回滚并把游标卡死在同一条变更上。
    QVERIFY2(store.applyRemoteChanges(
                 QStringLiteral("account-1"), {playlist, playlistItem, history}, 2, false, &error),
             qPrintable(error));
    QCOMPARE(store.cursor(QStringLiteral("account-1"), &error), 2);

    const QList<LibraryPlaylistItem> items = library.playlistItems(
        QStringLiteral("playlist-1"), &error);
    QCOMPARE(items.size(), 1);
    QCOMPARE(items.constFirst().title, QStringLiteral("Remote Track"));

    // playback_history 没有公开读接口，直接回读落库结果，确认标题是资产标题而非空值。
    const QString connectionName = QStringLiteral("QtMusicSyncStoreReadback");
    {
        QSqlDatabase readback = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        readback.setDatabaseName(databasePath);
        QVERIFY(readback.open());
        QSqlQuery titles(readback);
        titles.prepare(QStringLiteral(
            "SELECT snapshot_title FROM playback_history WHERE asset_id=? ORDER BY history_id"));
        titles.addBindValue(assetId);
        QVERIFY2(titles.exec(), qPrintable(titles.lastError().text()));
        QVERIFY(titles.next());
        QVERIFY(!titles.value(0).isNull());
        QCOMPARE(titles.value(0).toString(), QStringLiteral("Remote Track"));
    }
    QSqlDatabase::removeDatabase(connectionName);
}

void LibraryUserSyncStoreTest::preservesPendingInboxStateDuringRefresh_data()
{
    QTest::addColumn<int>("state");
    QTest::addColumn<int>("refresh");
    const QStringList states = {QStringLiteral("read"), QStringLiteral("archive"),
                                QStringLiteral("delete")};
    const QStringList refreshes = {
        QStringLiteral("snapshot"), QStringLiteral("empty-snapshot"),
        QStringLiteral("bootstrap"), QStringLiteral("empty-bootstrap"),
        QStringLiteral("delta")
    };
    for (int state = 0; state < states.size(); ++state)
    {
        for (int refresh = 0; refresh < refreshes.size(); ++refresh)
        {
            const QByteArray name = (states.at(state) + QLatin1Char('-')
                                     + refreshes.at(refresh)).toUtf8();
            QTest::newRow(name.constData()) << state << refresh;
        }
    }
}

void LibraryUserSyncStoreTest::preservesPendingInboxStateDuringRefresh()
{
    QFETCH(int, state);
    QFETCH(int, refresh);
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryCore library;
    LibraryOpenOptions options;
    options.databasePath = databasePath;
    QVERIFY(library.open(options).isReady());
    LibraryUserSyncStore store(databasePath);
    QString error;
    const QString accountId = QStringLiteral("account-1");
    const QString otherAccountId = QStringLiteral("account-2");
    SyncedInboxMessage message = inboxMessage(QStringLiteral("message-1"), accountId);
    const SyncedInboxMessage obsolete = inboxMessage(QStringLiteral("obsolete"), accountId);
    const SyncedInboxMessage other = inboxMessage(message.messageId, otherAccountId);
    QVERIFY2(store.replaceInboxMessages(accountId, {message, obsolete}, 1, &error),
             qPrintable(error));
    QVERIFY2(store.replaceInboxMessages(otherAccountId, {other}, 1, &error), qPrintable(error));
    message.read = state == 0;
    message.archived = state == 1;
    message.deleted = state == 2;
    QVERIFY2(store.setInboxState(message, accountId, 1, &error), qPrintable(error));
    const auto before = store.pending(accountId, 10, &error);
    QCOMPARE(before.size(), 1);

    if (refresh < 2)
    {
        SyncedInboxMessage stale = inboxMessage(message.messageId, accountId);
        stale.title = QStringLiteral("Updated server title");
        stale.body = QStringLiteral("Updated server body");
        const QList<SyncedInboxMessage> snapshot = refresh == 0
            ? QList<SyncedInboxMessage>{stale} : QList<SyncedInboxMessage>{};
        QVERIFY2(store.replaceInboxMessages(accountId, snapshot, 2, &error), qPrintable(error));
    }
    else
    {
        const QList<RemoteUserDataChange> changes = refresh == 3
            ? QList<RemoteUserDataChange>{}
            : QList<RemoteUserDataChange>{unreadInboxChange(message.messageId, 2)};
        QVERIFY2(store.applyRemoteChanges(accountId, changes, 2, refresh != 4, &error),
                 qPrintable(error));
        QCOMPARE(store.cursor(accountId, &error), 2);
    }

    // Deleted rows have no public reader: verify the tombstone remains durable too.
    const QString connectionName = QStringLiteral("InboxPendingRefreshReadback");
    {
        QSqlDatabase readback = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        readback.setDatabaseName(databasePath);
        QVERIFY(readback.open());
        QSqlQuery row(readback);
        row.prepare(QStringLiteral(
            "SELECT is_read,is_archived,is_deleted,title,body FROM inbox_projection "
            "WHERE account_id=? AND message_id=?"));
        row.addBindValue(accountId);
        row.addBindValue(message.messageId);
        QVERIFY2(row.exec(), qPrintable(row.lastError().text()));
        QVERIFY(row.next());
        QCOMPARE(row.value(0).toBool(), message.read);
        QCOMPARE(row.value(1).toBool(), message.archived);
        QCOMPARE(row.value(2).toBool(), message.deleted);
        QCOMPARE(row.value(3).toString(), refresh == 0
            ? QStringLiteral("Updated server title") : message.title);
        QCOMPARE(row.value(4).toString(), refresh == 0
            ? QStringLiteral("Updated server body") : message.body);
    }
    QSqlDatabase::removeDatabase(connectionName);

    const auto pending = store.pending(accountId, 10, &error);
    QCOMPARE(pending.size(), 1);
    QCOMPARE(pending.constFirst().mutationId, before.constFirst().mutationId);
    QCOMPARE(pending.constFirst().payload, before.constFirst().payload);
    const auto active = store.inbox(accountId, &error);
    const auto archived = store.archivedInbox(accountId, &error);
    QCOMPARE(active.size(), (state == 0 ? 1 : 0) + (refresh >= 2 ? 1 : 0));
    QCOMPARE(archived.size(), state == 1 ? 1 : 0);
    const auto otherMessages = store.inbox(otherAccountId, &error);
    QCOMPARE(otherMessages.size(), 1);
    QCOMPARE(otherMessages.constFirst().messageId, message.messageId);
    QVERIFY(!otherMessages.constFirst().read);
    QVERIFY(!otherMessages.constFirst().archived);
    QCOMPARE(otherMessages.constFirst().title, other.title);
    QCOMPARE(store.pendingCount(otherAccountId, &error), 0);
}

void LibraryUserSyncStoreTest::readsRestoresAndDeletesArchivedMessages()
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
    const QString accountId = QStringLiteral("account-1");
    const QString otherAccountId = QStringLiteral("account-2");
    SyncedInboxMessage message = inboxMessage(QStringLiteral("message-1"), accountId);
    message.archived = true;
    SyncedInboxMessage deleted = inboxMessage(QStringLiteral("deleted"), accountId);
    deleted.archived = true;
    deleted.deleted = true;
    QVERIFY2(store.replaceInboxMessages(accountId, {message, deleted}, 1, &error), qPrintable(error));
    const SyncedInboxMessage other = inboxMessage(message.messageId, otherAccountId);
    QVERIFY2(store.replaceInboxMessages(otherAccountId, {other}, 1, &error), qPrintable(error));
    QCOMPARE(store.inbox(accountId, &error).size(), 0);
    const auto archived = store.archivedInbox(accountId, &error);
    QCOMPARE(archived.size(), 1);
    QCOMPARE(archived.constFirst().messageId, message.messageId);
    QCOMPARE(archived.constFirst().body, message.body);
    QCOMPARE(archived.constFirst().sender, message.sender);
    QCOMPARE(archived.constFirst().receivedAt, message.receivedAt);
    QVERIFY(store.inbox(QString(), &error).isEmpty());
    QVERIFY(store.archivedInbox(QString(), &error).isEmpty());

    // A stale account's message must not be applied after switching accounts.
    QVERIFY(!store.setInboxState(message, otherAccountId, 1, &error));
    QCOMPARE(store.pendingCount(otherAccountId), 0);
    error.clear();
    message.read = true;
    QVERIFY2(store.setInboxState(message, accountId, 1, &error), qPrintable(error));
    const auto readArchive = store.archivedInbox(accountId, &error);
    QCOMPARE(readArchive.size(), 1);
    QVERIFY(readArchive.constFirst().read);
    QVERIFY(readArchive.constFirst().archived);

    message.archived = false;
    QVERIFY2(store.setInboxState(message, accountId, 1, &error), qPrintable(error));
    QVERIFY(store.archivedInbox(accountId, &error).isEmpty());
    const auto restored = store.inbox(accountId, &error);
    QCOMPARE(restored.size(), 1);
    QVERIFY(restored.constFirst().read);
    QVERIFY(!restored.constFirst().archived);
    QCOMPARE(restored.constFirst().title, message.title);
    const auto restorePending = store.pending(accountId, 10, &error);
    QCOMPARE(restorePending.size(), 1);
    QVERIFY(restorePending.constFirst().payload.value(QStringLiteral("archivedAtMs")).isNull());

    message.deleted = true;
    QVERIFY2(store.setInboxState(message, accountId, 1, &error), qPrintable(error));
    QVERIFY(store.inbox(accountId, &error).isEmpty());
    QVERIFY(store.archivedInbox(accountId, &error).isEmpty());
    const auto deletePending = store.pending(accountId, 10, &error);
    QCOMPARE(deletePending.size(), 1);
    QVERIFY(deletePending.constFirst().payload.value(QStringLiteral("deletedAtMs")).toDouble() > 0);
    QVERIFY(deletePending.constFirst().payload.value(QStringLiteral("readAtMs")).toDouble() > 0);
    QVERIFY2(store.setInboxState(message, accountId, 1, &error), qPrintable(error));
    const auto unchanged = store.pending(accountId, 10, &error);
    QCOMPARE(unchanged.size(), 1);
    QCOMPARE(unchanged.constFirst().mutationId, deletePending.constFirst().mutationId);
    const auto otherMessages = store.inbox(otherAccountId, &error);
    QCOMPARE(otherMessages.size(), 1);
    QVERIFY(!otherMessages.constFirst().read);
}

void LibraryUserSyncStoreTest::acknowledgingOlderInboxMutationKeepsNewerMutation()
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
    const QString accountId = QStringLiteral("account-1");
    SyncedInboxMessage message = inboxMessage(QStringLiteral("message-1"), accountId);
    QVERIFY2(store.replaceInboxMessages(accountId, {message}, 1, &error), qPrintable(error));
    message.read = true;
    QVERIFY2(store.setInboxState(message, accountId, 1, &error), qPrintable(error));
    const auto first = store.pending(accountId, 10, &error);
    QCOMPARE(first.size(), 1);
    message.archived = true;
    QVERIFY2(store.setInboxState(message, accountId, 1, &error), qPrintable(error));
    const auto second = store.pending(accountId, 10, &error);
    QCOMPARE(second.size(), 1);
    QVERIFY(second.constFirst().mutationId != first.constFirst().mutationId);

    QVERIFY2(store.acknowledge(first.constFirst().mutationId, 5, &error), qPrintable(error));
    const auto stillPending = store.pending(accountId, 10, &error);
    QCOMPARE(stillPending.size(), 1);
    QCOMPARE(stillPending.constFirst().mutationId, second.constFirst().mutationId);
    QCOMPARE(stillPending.constFirst().payload, second.constFirst().payload);
    const auto archive = store.archivedInbox(accountId, &error);
    QCOMPARE(archive.size(), 1);
    QVERIFY(archive.constFirst().read);
    QCOMPARE(archive.constFirst().revision, 1);

    QVERIFY2(store.acknowledge(second.constFirst().mutationId, 8, &error), qPrintable(error));
    QCOMPARE(store.pendingCount(accountId, &error), 0);
    const auto acknowledged = store.archivedInbox(accountId, &error);
    QCOMPARE(acknowledged.size(), 1);
    QCOMPARE(acknowledged.constFirst().revision, 8);
    QVERIFY2(store.applyRemoteChanges(accountId, {unreadInboxChange(message.messageId, 9)},
                                     9, false, &error), qPrintable(error));
    QVERIFY(store.archivedInbox(accountId, &error).isEmpty());
    const auto updated = store.inbox(accountId, &error);
    QCOMPARE(updated.size(), 1);
    QVERIFY(!updated.constFirst().read);
    QCOMPARE(updated.constFirst().revision, 9);
}

void LibraryUserSyncStoreTest::keepsCachedInboxContentUntilSnapshotCompletes()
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
    const QString accountId = QStringLiteral("account-1");
    SyncedInboxMessage message = inboxMessage(QStringLiteral("message-1"), accountId);
    const SyncedInboxMessage absent = inboxMessage(QStringLiteral("absent"), accountId);
    QVERIFY2(store.replaceInboxMessages(accountId, {message, absent}, 1, &error), qPrintable(error));
    RemoteUserDataChange read = unreadInboxChange(message.messageId, 2);
    read.payload.insert(QStringLiteral("readAtMs"), static_cast<qint64>(1700000000000LL));
    QVERIFY2(store.applyRemoteChanges(accountId, {read}, 2, true, &error), qPrintable(error));

    // State bootstrap can succeed while a later inbox page fails. Keep cached content
    // until a complete inbox snapshot explicitly replaces it.
    const auto cached = store.inbox(accountId, &error);
    QCOMPARE(cached.size(), 2);
    bool foundMessage = false;
    for (const SyncedInboxMessage& current : cached)
    {
        if (current.messageId != message.messageId) continue;
        foundMessage = true;
        QVERIFY(current.read);
        QCOMPARE(current.title, message.title);
        QCOMPARE(current.body, message.body);
        QCOMPARE(current.sender, message.sender);
        QCOMPARE(current.receivedAt, message.receivedAt);
    }
    QVERIFY(foundMessage);

    message.read = true;
    QVERIFY2(store.replaceInboxMessages(accountId, {message}, 2, &error), qPrintable(error));
    const auto refreshed = store.inbox(accountId, &error);
    QCOMPARE(refreshed.size(), 1);
    QCOMPARE(refreshed.constFirst().messageId, message.messageId);
    QVERIFY(refreshed.constFirst().read);
}

void LibraryUserSyncStoreTest::acceptsInboxMessageWithEmptyMetadata()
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
    SyncedInboxMessage message;
    message.messageId = QStringLiteral("message-1");
    message.accountId = QStringLiteral("account-1");
    QVERIFY2(store.applyInboxState(message, &error), qPrintable(error));
    const auto inbox = store.inbox(message.accountId, &error);
    QCOMPARE(inbox.size(), 1);
    QCOMPARE(inbox.constFirst().messageId, message.messageId);
    QVERIFY(inbox.constFirst().title.isEmpty());
    QVERIFY(inbox.constFirst().body.isEmpty());
    QVERIFY(inbox.constFirst().category.isEmpty());
    QVERIFY(inbox.constFirst().sender.isEmpty());
    QVERIFY(inbox.constFirst().receivedAt.isEmpty());
}

QTEST_MAIN(LibraryUserSyncStoreTest)
#include "tst_libraryusersyncstore.moc"

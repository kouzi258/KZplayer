#include "musicplaylistcommands.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace
{
class Database
{
  public:
    QString name = QUuid::createUuid().toString();
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", name);
    explicit Database(const QString &path)
    {
        db.setDatabaseName(path);
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=3000");
        if (db.open())
            QSqlQuery(db).exec("PRAGMA foreign_keys=ON");
    }
    ~Database()
    {
        db.close();
        db = {};
        QSqlDatabase::removeDatabase(name);
    }
};
bool run(QSqlDatabase &db, const QString &sql, const QVariantList &values = {})
{
    QSqlQuery q(db);
    q.prepare(sql);
    for (const auto &value : values)
        q.addBindValue(value);
    return q.exec();
}
bool schema(QSqlDatabase &db)
{
    return run(db, "CREATE TABLE IF NOT EXISTS music_command_operations (scope TEXT NOT NULL, "
                   "operation_id TEXT NOT NULL, digest BLOB NOT NULL, result_json TEXT NOT NULL, "
                   "PRIMARY KEY(scope,operation_id))") &&
           run(db,
               "CREATE TABLE IF NOT EXISTS music_command_playlists (playlist_id TEXT PRIMARY KEY "
               "REFERENCES playlists(playlist_id) ON DELETE CASCADE, scope TEXT NOT NULL)") &&
           run(db, "CREATE TABLE IF NOT EXISTS music_command_outbox (mutation_id TEXT PRIMARY KEY, "
                   "scope TEXT NOT NULL)");
}
bool visible(QSqlDatabase &db, const QString &id, const QString &scope, const QString &account)
{
    QSqlQuery q(db);
    q.prepare("SELECT 1 FROM playlists p LEFT JOIN music_command_playlists s USING(playlist_id) "
              "WHERE p.playlist_id=? AND COALESCE(p.account_id,'')=? AND (s.scope=? OR (s.scope IS "
              "NULL AND ?='local' AND COALESCE(p.account_id,'')=''))");
    q.addBindValue(id);
    q.addBindValue(account.isEmpty() ? QStringLiteral("") : account);
    q.addBindValue(scope);
    q.addBindValue(scope);
    return q.exec() && q.next();
}
bool enqueue(QSqlDatabase &db, const QString &scope, const QString &account, const QString &type,
             const QString &id, const QJsonObject &payload, const QString &now)
{
    if (account.isEmpty())
        return true;
    const auto mutation = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return run(db,
               "INSERT INTO "
               "sync_outbox(mutation_id,account_id,entity_type,entity_id,base_revision,payload_"
               "json,state,created_at,updated_at) VALUES(?,?,?,?,0,?,'pending',?,?)",
               {mutation, account, type, id,
                QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)), now,
                now}) &&
           run(db, "INSERT INTO music_command_outbox(mutation_id,scope) VALUES(?,?)",
               {mutation, scope});
}
} // namespace
MusicPlaylistCommands::MusicPlaylistCommands(QString path) : m_path(std::move(path))
{
}
QStringList MusicPlaylistCommands::visibleIds(const QString &scope, const QString &account,
                                              QString *error) const
{
    if (error)
        error->clear();
    Database c(m_path);
    // Read paths must also work before the first command, without creating tables.
    QSqlQuery exists(c.db);
    exists.exec(
        "SELECT 1 FROM sqlite_master WHERE type='table' AND name='music_command_playlists'");
    const bool hasScope = exists.next();
    QSqlQuery q(c.db);
    q.prepare(hasScope ? "SELECT p.playlist_id FROM playlists p LEFT JOIN music_command_playlists "
                         "s USING(playlist_id) WHERE COALESCE(p.account_id,'')=? AND (s.scope=? OR "
                         "(s.scope IS NULL AND ?='local' AND COALESCE(p.account_id,'')='')) ORDER "
                         "BY p.updated_at DESC,p.playlist_id"
                       : "SELECT playlist_id FROM playlists WHERE COALESCE(account_id,'')=? AND "
                         "?='local' AND ?='local' ORDER BY updated_at DESC,playlist_id");
    q.addBindValue(account.isEmpty() ? QStringLiteral("") : account);
    q.addBindValue(scope);
    q.addBindValue(scope);
    if (!q.exec())
    {
        if (error)
            *error = "DATABASE_ERROR";
        return {};
    }
    QStringList ids;
    while (q.next())
        ids.append(q.value(0).toString());
    return ids;
}
QJsonObject MusicPlaylistCommands::create(const QString &scope, const QString &account,
                                          const QString &operation, const QString &name,
                                          const QString &description, QString *error,
                                          const QList<LibraryPlaylistItem> &items) const
{
    QJsonArray assets;
    for (const auto &item : items)
        assets.append(item.assetId);
    QJsonObject arguments{
        {"command", "create"}, {"name", name.trimmed()}, {"description", description}};
    if (!assets.isEmpty())
        arguments.insert("assets", assets);
    return execute(scope, account, operation, arguments, items, error);
}
QJsonObject MusicPlaylistCommands::add(const QString &scope, const QString &account,
                                       const QString &operation, const QString &id,
                                       const QList<LibraryPlaylistItem> &items,
                                       QString *error) const
{
    QJsonArray identities;
    for (const auto &item : items)
        identities.append(item.assetId);
    return execute(scope, account, operation,
                   {{"command", "add"}, {"playlistId", id}, {"assets", identities}}, items, error);
}
QJsonObject MusicPlaylistCommands::execute(const QString &scope, const QString &account,
                                           const QString &operation, const QJsonObject &args,
                                           const QList<LibraryPlaylistItem> &items,
                                           QString *error) const
{
    if (error)
        error->clear();
    Database c(m_path);
    const auto fail = [&](const QString &code) {
        c.db.rollback();
        if (error)
            *error = code;
        return QJsonObject{};
    };
    if (!c.db.isOpen() || !run(c.db, "BEGIN IMMEDIATE") || !schema(c.db))
        return fail("DATABASE_ERROR");
    const auto digest = QJsonDocument(args).toJson(QJsonDocument::Compact);
    QSqlQuery prior(c.db);
    prior.prepare(
        "SELECT digest,result_json FROM music_command_operations WHERE scope=? AND operation_id=?");
    prior.addBindValue(scope);
    prior.addBindValue(operation);
    if (!prior.exec())
        return fail("DATABASE_ERROR");
    if (prior.next())
    {
        if (prior.value(0).toByteArray() != digest)
            return fail("REQUEST_ID_CONFLICT");
        auto result = QJsonDocument::fromJson(prior.value(1).toByteArray()).object();
        result.insert("replayed", true);
        c.db.rollback();
        return result;
    }
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    const QString sync = account.isEmpty() ? "local_only" : "pending";
    const QString owner = account.isEmpty() ? QStringLiteral("") : account;
    QJsonObject result{{"replayed", false}, {"syncState", sync}};
    QString playlistId = args.value("playlistId").toString();
    if (args.value("command") == "create")
    {
        // A collection-based create is atomic: do not leave an empty/partial playlist
        // when selected server assets have not reached the trusted local catalog yet.
        for (const auto &item : items)
        {
            QSqlQuery asset(c.db);
            asset.prepare("SELECT 1 FROM media_assets WHERE asset_id=?");
            asset.addBindValue(item.assetId);
            if (!asset.exec())
                return fail("DATABASE_ERROR");
            if (!asset.next())
                return fail("CATALOG_NOT_SYNCED");
        }
        QSqlQuery next(c.db);
        if (!next.exec("SELECT COALESCE(MAX(CAST(playlist_id AS INTEGER)),0)+1 FROM playlists") ||
            !next.next())
            return fail("DATABASE_ERROR");
        playlistId = next.value(0).toString();
        const QString name = args.value("name").toString();
        const QString description = args.value("description").toString();
        if (name.isEmpty() || name.size() > 128 || description.size() > 1024)
            return fail("INVALID_ARGUMENTS");
        if (!run(c.db,
                 "INSERT INTO "
                 "playlists(playlist_id,name,description,cover_path,created_at,updated_at,account_"
                 "id,sync_state,sync_revision) VALUES(?,?,?,':/images/bg.png',?,?,?,?,0)",
                 {playlistId, name, description, now, now, owner, sync}) ||
            !run(c.db, "INSERT INTO music_command_playlists(playlist_id,scope) VALUES(?,?)",
                 {playlistId, scope}) ||
            !enqueue(
                c.db, scope, account, "playlist", playlistId,
                {{"title", name}, {"description", description}, {"coverUrl", ":/images/bg.png"}},
                now))
            return fail("DATABASE_ERROR");
        result.insert("created", true);
        result.insert("name", name);
        result.insert("coverPath", ":/images/bg.png");
    }
    if (args.value("command") != "create" || !items.isEmpty())
    {
        if (!visible(c.db, playlistId, scope, account))
            return fail("UNKNOWN_REFERENCE");
        QJsonArray outcomes;
        for (const auto &item : items)
        {
            QSqlQuery asset(c.db);
            asset.prepare("SELECT asset_id FROM media_assets WHERE asset_id=?");
            asset.addBindValue(item.assetId);
            if (!asset.exec())
                return fail("DATABASE_ERROR");
            if (!asset.next())
            {
                outcomes.append(QJsonObject{{"outcome", "failed"}, {"code", "CATALOG_NOT_SYNCED"}});
                continue;
            }
            QSqlQuery duplicate(c.db);
            duplicate.prepare("SELECT 1 FROM playlist_items WHERE playlist_id=? AND asset_id=?");
            duplicate.addBindValue(playlistId);
            duplicate.addBindValue(item.assetId);
            if (!duplicate.exec())
                return fail("DATABASE_ERROR");
            if (duplicate.next())
            {
                outcomes.append(QJsonObject{{"outcome", "skipped"}});
                continue;
            }
            QSqlQuery position(c.db);
            position.prepare(
                "SELECT COALESCE(MAX(position),-1)+1 FROM playlist_items WHERE playlist_id=?");
            position.addBindValue(playlistId);
            if (!position.exec() || !position.next())
                return fail("DATABASE_ERROR");
            const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            const int index = position.value(0).toInt();
            if (!run(c.db,
                     "INSERT INTO "
                     "playlist_items(item_id,playlist_id,entry_id,asset_id,position,snapshot_title,"
                     "snapshot_artist,snapshot_album,snapshot_source_url,added_at,account_id,sync_"
                     "state,sync_revision) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,0)",
                     {id, playlistId, item.entryId.isEmpty() ? QVariant() : QVariant(item.entryId),
                      item.assetId, index, item.title.isNull() ? QStringLiteral("") : item.title,
                      item.artist.isNull() ? QStringLiteral("") : item.artist,
                      item.album.isNull() ? QStringLiteral("") : item.album,
                      item.sourceUrl.isNull() ? QStringLiteral("") : item.sourceUrl, now, owner,
                      sync}) ||
                !enqueue(c.db, scope, account, "playlistItem", id,
                         {{"playlistId", playlistId},
                          {"mediaId", item.assetId},
                          {"position", index},
                          {"deleted", false}},
                         now))
                return fail("DATABASE_ERROR");
            outcomes.append(QJsonObject{{"outcome", "added"}});
        }
        if (!run(c.db, "UPDATE playlists SET updated_at=? WHERE playlist_id=?", {now, playlistId}))
            return fail("DATABASE_ERROR");
        result.insert("items", outcomes);
    }
    result.insert("playlistId", playlistId);
    if (!run(c.db,
             "INSERT INTO music_command_operations(scope,operation_id,digest,result_json) "
             "VALUES(?,?,?,?)",
             {scope, operation, digest,
              QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact))}) ||
        !c.db.commit())
        return fail("DATABASE_ERROR");
    return result;
}

#pragma once

#include "librarytypes.h"
#include <QSqlDatabase>
#include <memory>

namespace LocalFileScan { struct EntryInput; }

// Private to QtMusicLibraryCore. Callers own the transaction across schema
// upgrades, root registration and both legacy imports.
namespace LibraryDb
{
class ScopedDatabase final
{
public:
    ScopedDatabase(const QString& path, bool readOnly);
    ~ScopedDatabase();
    ScopedDatabase(const ScopedDatabase&) = delete;
    ScopedDatabase& operator=(const ScopedDatabase&) = delete;
    QSqlDatabase& database() { return m_database; }

private:
    QString m_connectionName;
    QSqlDatabase m_database;
};

std::unique_ptr<ScopedDatabase> openDatabase(const QString& path, bool readOnly, QString* errorMessage);
bool execute(QSqlDatabase& db, const QString& sql, QString* errorMessage);
bool columnExists(QSqlDatabase& db, const QString& table, const QString& column);
QString nowUtc();
QString comparisonPath(QString path);
QString deterministicId(const QString& prefix, const QByteArray& value);

struct EntryIdentity
{
    QString assetId;
    QString entryId;
};

enum class PlaylistLookup { RequireAsset, AllowUrlFallback };
bool resolvePlaylistEntry(QSqlDatabase& db, const LibraryPlaylistItem& item,
                          PlaylistLookup lookup, EntryIdentity* result, QString* errorMessage);
bool ensureRoot(QSqlDatabase& db, LibraryRootSpec spec, QString* errorMessage);
bool upsertEntry(QSqlDatabase& db, const LocalFileScan::EntryInput& input,
                 LibraryReconcileResult* stats, EntryIdentity* identity, QString* errorMessage);

bool createSchema(QSqlDatabase& db, QString* errorMessage);
bool checkReadOnlySchema(QSqlDatabase& db, QString* errorMessage);
bool migrateLegacyMusicInfo(QSqlDatabase& db, const LibraryOpenOptions& options, QString* errorMessage);
bool migrateLegacyPlaylists(QSqlDatabase& db, const LibraryOpenOptions& options, QString* errorMessage);
}

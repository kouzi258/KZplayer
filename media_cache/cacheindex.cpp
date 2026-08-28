#include "media_cache/cacheindex.h"

#include "media_cache/mediacachekey.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStringList>
#include <QThread>
#include <QUuid>

#include <limits>
#include <utility>

namespace
{
constexpr int kSchemaVersion = 1;

const QString kSelectColumns = QStringLiteral(
    "cache_key, media_id, version_tag, quality_profile, "
    "content_type, file_size, chunk_size, chunk_count, "
    "stored_bytes, complete, last_access_utc, manifest_path");

bool fail(QString* error, const QString& message)
{
    if (error)
    {
        *error = message;
    }
    return false;
}

bool execute(QSqlQuery& query,
             const QString& statement,
             QString* error)
{
    if (query.exec(statement))
    {
        return true;
    }
    return fail(error, query.lastError().text());
}

bool validCacheKey(const QString& cacheKey)
{
    static const QRegularExpression expression(
        QStringLiteral("^[0-9a-f]{64}$"));
    return expression.match(cacheKey).hasMatch();
}
}

CacheIndex::CacheIndex(const QString& cacheRootPath)
    : m_cacheRootPath(
          cacheRootPath.trimmed().isEmpty()
              ? QString()
              : QDir::cleanPath(
                    QDir(cacheRootPath).absolutePath()))
    , m_databasePath(
          m_cacheRootPath.isEmpty()
              ? QString()
              : QDir(m_cacheRootPath).absoluteFilePath(
                    QStringLiteral("cache-index.sqlite")))
    , m_connectionName(
          QStringLiteral("qt_music_media_cache_%1")
              .arg(QUuid::createUuid().toString(
                  QUuid::WithoutBraces)))
{
}

CacheIndex::~CacheIndex()
{
    if (!m_connectionName.isEmpty()
        && m_ownerThread == QThread::currentThread())
    {
        close(nullptr);
    }
}

bool CacheIndex::open(QString* error)
{
    if (m_cacheRootPath.isEmpty())
    {
        return fail(error,
                    QStringLiteral("cache root is empty"));
    }
    if (m_ownerThread
        && m_ownerThread != QThread::currentThread())
    {
        return fail(error,
                    QStringLiteral(
                        "cache index changed owning thread"));
    }
    if (isOpen())
    {
        return ensureOwner(error);
    }
    if (!QDir().mkpath(m_cacheRootPath))
    {
        return fail(error,
                    QStringLiteral(
                        "cannot create cache index directory"));
    }

    m_ownerThread = QThread::currentThread();
    QSqlDatabase db = QSqlDatabase::addDatabase(
        QStringLiteral("QSQLITE"),
        m_connectionName);
    db.setDatabaseName(m_databasePath);
    db.setConnectOptions(
        QStringLiteral("QSQLITE_BUSY_TIMEOUT=3000"));
    if (!db.open())
    {
        const QString message = db.lastError().text();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
        m_ownerThread = nullptr;
        return fail(error, message);
    }

    QSqlQuery query(db);
    if (!execute(
            query,
            QStringLiteral("PRAGMA foreign_keys = ON"),
            error)
        || !execute(
            query,
            QStringLiteral("PRAGMA journal_mode = WAL"),
            error)
        || !execute(
            query,
            QStringLiteral("PRAGMA synchronous = NORMAL"),
            error))
    {
        close(nullptr);
        return false;
    }

    QSqlQuery versionQuery(db);
    if (!versionQuery.exec(
            QStringLiteral("PRAGMA user_version"))
        || !versionQuery.next())
    {
        const QString message =
            versionQuery.lastError().text();
        close(nullptr);
        return fail(error, message);
    }
    const int version = versionQuery.value(0).toInt();

    if (version == 0)
    {
        QSqlQuery tableQuery(db);
        tableQuery.prepare(QStringLiteral(
            "SELECT COUNT(*) FROM sqlite_master "
            "WHERE type = 'table' AND name = 'cache_entries'"));
        if (!tableQuery.exec()
            || !tableQuery.next())
        {
            const QString message =
                tableQuery.lastError().text();
            close(nullptr);
            return fail(error, message);
        }
        if (tableQuery.value(0).toInt() != 0)
        {
            close(nullptr);
            return fail(
                error,
                QStringLiteral(
                    "unversioned cache index schema"));
        }
        if (!createSchema(db, error))
        {
            close(nullptr);
            return false;
        }
    }
    else if (version != kSchemaVersion
             || !validateSchema(db, error))
    {
        close(nullptr);
        if (version != kSchemaVersion)
        {
            return fail(
                error,
                QStringLiteral(
                    "unsupported cache index schema"));
        }
        return false;
    }
    return true;
}

bool CacheIndex::close(QString* error)
{
    if (m_ownerThread
        && m_ownerThread != QThread::currentThread())
    {
        return fail(
            error,
            QStringLiteral(
                "cache index must close on its owning thread"));
    }
    if (!QSqlDatabase::contains(m_connectionName))
    {
        m_ownerThread = nullptr;
        return true;
    }

    {
        QSqlDatabase db =
            QSqlDatabase::database(
                m_connectionName,
                false);
        if (db.isValid())
        {
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(m_connectionName);
    m_ownerThread = nullptr;
    return true;
}

bool CacheIndex::isOpen() const
{
    if (m_ownerThread
        && m_ownerThread != QThread::currentThread())
    {
        return false;
    }
    if (!QSqlDatabase::contains(m_connectionName))
    {
        return false;
    }
    return QSqlDatabase::database(
               m_connectionName,
               false)
        .isOpen();
}

QString CacheIndex::databasePath() const
{
    return m_databasePath;
}

bool CacheIndex::upsert(
    const CacheEntrySummary& summary,
    QString* error)
{
    if (!validateSummary(summary, error))
    {
        return false;
    }
    QSqlDatabase db = database(error);
    return db.isValid()
           && upsertInternal(db, summary, error);
}

bool CacheIndex::find(
    const QString& cacheKey,
    CacheEntrySummary* summary,
    bool* found,
    QString* error)
{
    if (found)
    {
        *found = false;
    }
    if (!summary || !validCacheKey(cacheKey))
    {
        return fail(error,
                    QStringLiteral("invalid cache index lookup"));
    }

    QSqlDatabase db = database(error);
    if (!db.isValid())
    {
        return false;
    }
    QSqlQuery query(db);
    query.prepare(
        QStringLiteral("SELECT ")
        + kSelectColumns
        + QStringLiteral(
            " FROM cache_entries WHERE cache_key = ?"));
    query.addBindValue(cacheKey);
    if (!query.exec())
    {
        return fail(error, query.lastError().text());
    }
    if (!query.next())
    {
        return true;
    }
    if (!readSummary(query, summary, error))
    {
        return false;
    }
    if (found)
    {
        *found = true;
    }
    return true;
}

bool CacheIndex::findLatestComplete(
    const QString& mediaId,
    const QString& qualityProfile,
    CacheEntrySummary* summary,
    bool* found,
    QString* error)
{
    if (found)
    {
        *found = false;
    }
    if (!summary || mediaId.trimmed().isEmpty())
    {
        return fail(error,
                    QStringLiteral(
                        "invalid offline cache lookup"));
    }

    QSqlDatabase db = database(error);
    if (!db.isValid())
    {
        return false;
    }
    QSqlQuery query(db);
    query.prepare(
        QStringLiteral("SELECT ")
        + kSelectColumns
        + QStringLiteral(
            " FROM cache_entries "
            "WHERE media_id = ? AND quality_profile = ? "
            "AND complete = 1 AND eviction_state = 0 "
            "ORDER BY last_access_utc DESC LIMIT 1"));
    query.addBindValue(mediaId.trimmed());
    query.addBindValue(qualityProfile.trimmed());
    if (!query.exec())
    {
        return fail(error, query.lastError().text());
    }
    if (!query.next())
    {
        return true;
    }
    if (!readSummary(query, summary, error))
    {
        return false;
    }
    if (found)
    {
        *found = true;
    }
    return true;
}

bool CacheIndex::totalStoredBytes(
    qint64* total,
    QString* error)
{
    if (!total)
    {
        return fail(error,
                    QStringLiteral("total output is null"));
    }
    QSqlDatabase db = database(error);
    if (!db.isValid())
    {
        return false;
    }
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral(
            "SELECT COALESCE(SUM(stored_bytes), 0) "
            "FROM cache_entries "
            "WHERE eviction_state = 0"))
        || !query.next())
    {
        return fail(error, query.lastError().text());
    }
    *total = query.value(0).toLongLong();
    return true;
}

bool CacheIndex::entryCount(
    qint64* count,
    QString* error)
{
    if (!count)
    {
        return fail(error,
                    QStringLiteral("count output is null"));
    }
    QSqlDatabase db = database(error);
    if (!db.isValid())
    {
        return false;
    }
    QSqlQuery query(db);
    if (!query.exec(
            QStringLiteral(
                "SELECT COUNT(*) FROM cache_entries"))
        || !query.next())
    {
        return fail(error, query.lastError().text());
    }
    *count = query.value(0).toLongLong();
    return true;
}

QVector<CacheEntrySummary>
CacheIndex::evictionCandidates(
    qsizetype maximumCount,
    QString* error)
{
    return querySummaries(
        QStringLiteral(
            " WHERE eviction_state = 0 "
            "ORDER BY last_access_utc ASC"),
        maximumCount,
        error);
}

QVector<CacheEntrySummary>
CacheIndex::interruptedEvictions(QString* error)
{
    return querySummaries(
        QStringLiteral(
            " WHERE eviction_state = 1 "
            "ORDER BY last_access_utc ASC"),
        std::numeric_limits<qsizetype>::max(),
        error);
}

bool CacheIndex::markEvicting(
    const QString& cacheKey,
    QString* error)
{
    if (!validCacheKey(cacheKey))
    {
        return fail(error,
                    QStringLiteral("invalid cache key"));
    }
    QSqlDatabase db = database(error);
    if (!db.isValid())
    {
        return false;
    }
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "UPDATE cache_entries SET eviction_state = 1 "
        "WHERE cache_key = ?"));
    query.addBindValue(cacheKey);
    if (!query.exec())
    {
        return fail(error, query.lastError().text());
    }
    return true;
}

bool CacheIndex::remove(
    const QString& cacheKey,
    QString* error)
{
    if (!validCacheKey(cacheKey))
    {
        return fail(error,
                    QStringLiteral("invalid cache key"));
    }
    QSqlDatabase db = database(error);
    if (!db.isValid())
    {
        return false;
    }
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "DELETE FROM cache_entries WHERE cache_key = ?"));
    query.addBindValue(cacheKey);
    if (!query.exec())
    {
        return fail(error, query.lastError().text());
    }
    return true;
}

bool CacheIndex::clearEvicting(
    const QString& cacheKey,
    QString* error)
{
    if (!validCacheKey(cacheKey))
    {
        return fail(error,
                    QStringLiteral("invalid cache key"));
    }
    QSqlDatabase db = database(error);
    if (!db.isValid())
    {
        return false;
    }
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "UPDATE cache_entries SET eviction_state = 0 "
        "WHERE cache_key = ?"));
    query.addBindValue(cacheKey);
    if (!query.exec())
    {
        return fail(error, query.lastError().text());
    }
    return true;
}

bool CacheIndex::rebuild(
    const QVector<CacheEntrySummary>& summaries,
    QString* error)
{
    QSqlDatabase db = database(error);
    if (!db.isValid())
    {
        return false;
    }
    for (const CacheEntrySummary& summary : summaries)
    {
        if (!validateSummary(summary, error))
        {
            return false;
        }
    }

    if (!db.transaction())
    {
        return fail(error, db.lastError().text());
    }
    QSqlQuery clear(db);
    if (!clear.exec(
            QStringLiteral("DELETE FROM cache_entries")))
    {
        const QString message = clear.lastError().text();
        db.rollback();
        return fail(error, message);
    }
    for (const CacheEntrySummary& summary : summaries)
    {
        if (!upsertInternal(db, summary, error))
        {
            db.rollback();
            return false;
        }
    }
    if (!db.commit())
    {
        const QString message = db.lastError().text();
        db.rollback();
        return fail(error, message);
    }
    return true;
}

bool CacheIndex::isolateAndRebuild(
    const QVector<CacheEntrySummary>& summaries,
    QString* error)
{
    if (m_ownerThread
        && m_ownerThread != QThread::currentThread())
    {
        return fail(
            error,
            QStringLiteral(
                "cache index recovery changed thread"));
    }
    close(nullptr);

    if (QFileInfo::exists(m_databasePath))
    {
        const QString isolated =
            m_databasePath
            + QStringLiteral(".corrupt-%1")
                  .arg(QDateTime::currentMSecsSinceEpoch());
        if (!QFile::rename(m_databasePath, isolated))
        {
            return fail(
                error,
                QStringLiteral(
                    "cannot isolate corrupt cache index"));
        }
    }
    QFile::remove(m_databasePath
                  + QStringLiteral("-wal"));
    QFile::remove(m_databasePath
                  + QStringLiteral("-shm"));

    return open(error) && rebuild(summaries, error);
}

bool CacheIndex::ensureOwner(QString* error) const
{
    if (!m_ownerThread
        || m_ownerThread != QThread::currentThread())
    {
        return fail(
            error,
            QStringLiteral(
                "cache index used outside owning thread"));
    }
    return true;
}

bool CacheIndex::createSchema(
    QSqlDatabase& database,
    QString* error)
{
    if (!database.transaction())
    {
        return fail(error, database.lastError().text());
    }

    QSqlQuery query(database);
    const QStringList statements{
        QStringLiteral(
            "CREATE TABLE cache_entries ("
            "cache_key TEXT PRIMARY KEY NOT NULL,"
            "media_id TEXT NOT NULL,"
            "version_tag TEXT NOT NULL,"
            "quality_profile TEXT NOT NULL,"
            "content_type TEXT NOT NULL,"
            "file_size INTEGER NOT NULL,"
            "chunk_size INTEGER NOT NULL,"
            "chunk_count INTEGER NOT NULL,"
            "stored_bytes INTEGER NOT NULL,"
            "complete INTEGER NOT NULL,"
            "last_access_utc INTEGER NOT NULL,"
            "manifest_path TEXT NOT NULL,"
            "eviction_state INTEGER NOT NULL DEFAULT 0"
            ")"),
        QStringLiteral(
            "CREATE INDEX cache_entries_media_complete "
            "ON cache_entries("
            "media_id, quality_profile, complete, "
            "last_access_utc DESC)"),
        QStringLiteral(
            "CREATE INDEX cache_entries_eviction "
            "ON cache_entries("
            "eviction_state, last_access_utc ASC)"),
        QStringLiteral("PRAGMA user_version = 1")};
    for (const QString& statement : statements)
    {
        if (!query.exec(statement))
        {
            const QString message =
                query.lastError().text();
            database.rollback();
            return fail(error, message);
        }
    }
    if (!database.commit())
    {
        const QString message =
            database.lastError().text();
        database.rollback();
        return fail(error, message);
    }
    return true;
}

bool CacheIndex::validateSchema(
    QSqlDatabase& database,
    QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(
            QStringLiteral(
                "PRAGMA table_info(cache_entries)")))
    {
        return fail(error, query.lastError().text());
    }

    QSet<QString> columns;
    while (query.next())
    {
        columns.insert(query.value(1).toString());
    }
    const QSet<QString> required{
        QStringLiteral("cache_key"),
        QStringLiteral("media_id"),
        QStringLiteral("version_tag"),
        QStringLiteral("quality_profile"),
        QStringLiteral("content_type"),
        QStringLiteral("file_size"),
        QStringLiteral("chunk_size"),
        QStringLiteral("chunk_count"),
        QStringLiteral("stored_bytes"),
        QStringLiteral("complete"),
        QStringLiteral("last_access_utc"),
        QStringLiteral("manifest_path"),
        QStringLiteral("eviction_state")};
    for (const QString& column : required)
    {
        if (!columns.contains(column))
        {
            return fail(error,
                        QStringLiteral(
                            "cache index schema is incomplete"));
        }
    }
    return true;
}

bool CacheIndex::upsertInternal(
    QSqlDatabase& database,
    const CacheEntrySummary& summary,
    QString* error)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO cache_entries("
        "cache_key, media_id, version_tag, quality_profile, "
        "content_type, file_size, chunk_size, chunk_count, "
        "stored_bytes, complete, last_access_utc, "
        "manifest_path, eviction_state"
        ") VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 0) "
        "ON CONFLICT(cache_key) DO UPDATE SET "
        "media_id = excluded.media_id,"
        "version_tag = excluded.version_tag,"
        "quality_profile = excluded.quality_profile,"
        "content_type = excluded.content_type,"
        "file_size = excluded.file_size,"
        "chunk_size = excluded.chunk_size,"
        "chunk_count = excluded.chunk_count,"
        "stored_bytes = excluded.stored_bytes,"
        "complete = excluded.complete,"
        "last_access_utc = excluded.last_access_utc,"
        "manifest_path = excluded.manifest_path,"
        "eviction_state = 0"));
    query.addBindValue(summary.cacheKey);
    query.addBindValue(summary.identity.mediaId);
    query.addBindValue(summary.identity.versionTag);
    query.addBindValue(summary.identity.qualityProfile);
    query.addBindValue(summary.contentType);
    query.addBindValue(summary.fileSize);
    query.addBindValue(summary.chunkSize);
    query.addBindValue(summary.chunkCount);
    query.addBindValue(summary.storedBytes);
    query.addBindValue(summary.complete ? 1 : 0);
    query.addBindValue(summary.lastAccessUtcMs);
    query.addBindValue(summary.manifestRelativePath);
    if (!query.exec())
    {
        return fail(error, query.lastError().text());
    }
    return true;
}

bool CacheIndex::validateSummary(
    const CacheEntrySummary& summary,
    QString* error) const
{
    if (!validCacheKey(summary.cacheKey)
        || !summary.identity.isValid()
        || MediaCacheKey::fromIdentity(summary.identity)
               != summary.cacheKey)
    {
        return fail(error,
                    QStringLiteral(
                        "invalid cache index identity"));
    }
    if (summary.fileSize <= 0
        || summary.chunkSize <= 0
        || summary.chunkCount
               != 1 + (summary.fileSize - 1)
                          / summary.chunkSize
        || summary.storedBytes < 0
        || summary.storedBytes > summary.fileSize
        || summary.lastAccessUtcMs < 0)
    {
        return fail(error,
                    QStringLiteral(
                        "invalid cache index dimensions"));
    }
    if ((summary.complete
         && summary.storedBytes != summary.fileSize)
        || (!summary.complete
            && summary.storedBytes == summary.fileSize))
    {
        return fail(error,
                    QStringLiteral(
                        "invalid cache completion state"));
    }

    const QString expectedPath =
        summary.cacheKey
        + QStringLiteral("/manifest.json");
    const QString normalized =
        QDir::fromNativeSeparators(
            QDir::cleanPath(
                summary.manifestRelativePath));
    if (QDir::isAbsolutePath(normalized)
        || normalized != expectedPath)
    {
        return fail(error,
                    QStringLiteral(
                        "invalid relative manifest path"));
    }
    return true;
}

bool CacheIndex::readSummary(
    QSqlQuery& query,
    CacheEntrySummary* summary,
    QString* error) const
{
    CacheEntrySummary parsed;
    parsed.cacheKey = query.value(0).toString();
    parsed.identity = MediaCacheIdentity{
        query.value(1).toString(),
        query.value(2).toString(),
        query.value(3).toString()};
    parsed.contentType = query.value(4).toString();
    parsed.fileSize = query.value(5).toLongLong();
    parsed.chunkSize = query.value(6).toLongLong();
    parsed.chunkCount = query.value(7).toLongLong();
    parsed.storedBytes = query.value(8).toLongLong();
    parsed.complete = query.value(9).toInt() != 0;
    parsed.lastAccessUtcMs = query.value(10).toLongLong();
    parsed.manifestRelativePath =
        query.value(11).toString();
    if (!validateSummary(parsed, error))
    {
        return false;
    }
    *summary = std::move(parsed);
    return true;
}

QVector<CacheEntrySummary>
CacheIndex::querySummaries(
    const QString& statement,
    qsizetype maximumCount,
    QString* error)
{
    QVector<CacheEntrySummary> summaries;
    if (maximumCount <= 0)
    {
        return summaries;
    }

    QSqlDatabase db = database(error);
    if (!db.isValid())
    {
        return summaries;
    }
    QSqlQuery query(db);
    QString sql =
        QStringLiteral("SELECT ")
        + kSelectColumns
        + QStringLiteral(" FROM cache_entries")
        + statement;
    if (maximumCount
        != std::numeric_limits<qsizetype>::max())
    {
        sql += QStringLiteral(" LIMIT ?");
    }
    query.prepare(sql);
    if (maximumCount
        != std::numeric_limits<qsizetype>::max())
    {
        query.addBindValue(
            static_cast<qint64>(maximumCount));
    }
    if (!query.exec())
    {
        fail(error, query.lastError().text());
        return {};
    }
    while (query.next())
    {
        CacheEntrySummary summary;
        if (!readSummary(query, &summary, error))
        {
            return {};
        }
        summaries.append(std::move(summary));
    }
    return summaries;
}

QSqlDatabase CacheIndex::database(QString* error) const
{
    if (!ensureOwner(error)
        || !QSqlDatabase::contains(m_connectionName))
    {
        return {};
    }
    QSqlDatabase db =
        QSqlDatabase::database(
            m_connectionName,
            false);
    if (!db.isOpen())
    {
        fail(error,
             QStringLiteral("cache index is not open"));
        return {};
    }
    return db;
}

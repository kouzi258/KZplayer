#include "playbackstatestore.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace {
constexpr int kSchemaVersion = 1;

QJsonObject encodeItem(const PlaybackQueueItem& item)
{
    // Persist the source queue, never the resolved loopback/cache stream or network measurements.
    return {{"musicId", item.musicId}, {"entryId", item.libraryEntryId}, {"title", item.title},
        {"artist", item.artist}, {"album", item.album}, {"url", item.url.toString(QUrl::FullyEncoded)},
        {"cover", item.coverUrl}, {"lyric", item.lyricUrl}, {"download", item.downloadUrl},
        {"quality", item.quality}, {"requestedQuality", item.requestedQualityProfile},
        {"context", item.requestContextId}, {"duration", double(item.durationMs)}, {"history", item.history}};
}

PlaybackQueueItem decodeItem(const QJsonObject& object)
{
    PlaybackQueueItem item;
    item.musicId = object.value("musicId").toString();
    item.libraryEntryId = object.value("entryId").toString();
    item.title = object.value("title").toString();
    item.artist = object.value("artist").toString();
    item.album = object.value("album").toString();
    item.url = QUrl::fromEncoded(object.value("url").toString().toUtf8());
    item.coverUrl = object.value("cover").toString();
    item.lyricUrl = object.value("lyric").toString();
    item.downloadUrl = object.value("download").toString();
    item.quality = object.value("quality").toString();
    item.requestedQualityProfile = object.value("requestedQuality").toString();
    item.requestContextId = object.value("context").toString();
    item.durationMs = qMax<qint64>(0, object.value("duration").toVariant().toLongLong());
    item.history = object.value("history").toBool();
    return item;
}

bool fail(QString* error, const QString& message)
{
    if (error) *error = message;
    return false;
}
}

PlaybackStateStore::~PlaybackStateStore() { close(); }

void PlaybackStateStore::close()
{
    m_ready = false;
    const QString name = m_connectionName;
    m_database.close();
    m_database = {};
    m_connectionName.clear();
    if (!name.isEmpty()) QSqlDatabase::removeDatabase(name);
}

bool PlaybackStateStore::open(const QString& path, bool readOnly, QString* error)
{
    close();
    if (error) error->clear();
    m_readOnly = readOnly;
    if (path.isEmpty()) return fail(error, QStringLiteral("播放偏好数据库路径为空。"));
    if (!readOnly && !QDir().mkpath(QFileInfo(path).absolutePath()))
        return fail(error, QStringLiteral("无法创建播放偏好目录。"));
    m_connectionName = QStringLiteral("playback-state-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_database.setDatabaseName(path);
    m_database.setConnectOptions(readOnly ? QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000")
                                         : QStringLiteral("QSQLITE_BUSY_TIMEOUT=1000"));
    if (!m_database.open()) return fail(error, m_database.lastError().text());
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("PRAGMA user_version")) || !query.next())
        return fail(error, query.lastError().text());
    const int version = query.value(0).toInt();
    if (version > kSchemaVersion || (readOnly && version != kSchemaVersion))
        return fail(error, QStringLiteral("播放偏好数据库版本不受支持。"));
    if (readOnly) { m_ready = true; return true; }
    if (!query.exec(QStringLiteral("PRAGMA journal_mode=WAL"))) return fail(error, query.lastError().text());
    if (!m_database.transaction()) return fail(error, m_database.lastError().text());
    const QStringList schema{
        QStringLiteral("CREATE TABLE IF NOT EXISTS playback_preferences (id INTEGER PRIMARY KEY CHECK(id=1), data TEXT NOT NULL)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS playback_session (id INTEGER PRIMARY KEY CHECK(id=1), queue_json TEXT NOT NULL, current_index INTEGER NOT NULL, position_ms INTEGER NOT NULL, duration_ms INTEGER NOT NULL, volume INTEGER NOT NULL, muted INTEGER NOT NULL, mode INTEGER NOT NULL, was_playing INTEGER NOT NULL)"),
        QStringLiteral("PRAGMA user_version=1")};
    for (const auto& sql : schema) if (!query.exec(sql)) {
        m_database.rollback();
        return fail(error, query.lastError().text());
    }
    if (!m_database.commit()) return fail(error, m_database.lastError().text());
    m_ready = true;
    return true;
}

bool PlaybackStateStore::load(PlaybackPreferences* preferences, PersistentPlaybackState* state, QString* error)
{
    if (error) error->clear();
    if (!m_ready) return fail(error, QStringLiteral("播放偏好数据库未就绪。"));
    *preferences = {};
    *state = {};
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT data FROM playback_preferences WHERE id=1")))
        return fail(error, query.lastError().text());
    if (query.next()) {
        QJsonParseError parseError;
        const auto document = QJsonDocument::fromJson(query.value(0).toByteArray(), &parseError);
        if (!document.isObject() || parseError.error != QJsonParseError::NoError)
            return fail(error, QStringLiteral("播放偏好内容无效。"));
        const auto object = document.object();
        preferences->rememberVolume = object.value("rememberVolume").toBool(true);
        preferences->startupVolume = qBound(0, object.value("startupVolume").toInt(20), 100);
        preferences->restoreQueue = object.value("restoreQueue").toBool(true);
        preferences->restorePosition = object.value("restorePosition").toBool(true);
        preferences->autoPlay = object.value("autoPlay").toBool(false);
    }
    if (!query.exec(QStringLiteral("SELECT queue_json,current_index,position_ms,duration_ms,volume,muted,mode,was_playing FROM playback_session WHERE id=1")))
        return fail(error, query.lastError().text());
    if (!query.next()) return true;
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(query.value(0).toByteArray(), &parseError);
    if (!document.isArray() || parseError.error != QJsonParseError::NoError)
        return fail(error, QStringLiteral("上次播放队列内容无效。"));
    const auto array = document.array();
    const int savedIndex = query.value(1).toInt();
    // Ignore invalid entries but only restore the saved offset if its media survived.
    for (int i = 0; i < array.size(); ++i) {
        if (!array[i].isObject()) continue;
        auto item = decodeItem(array[i].toObject());
        if (item.url.isEmpty() || !item.url.isValid()) continue;
        if (i == savedIndex) state->currentIndex = state->items.size();
        state->items.append(item);
    }
    state->exists = true;
    const bool restoredCurrent = state->currentIndex >= 0;
    state->durationMs = qMax<qint64>(0, query.value(3).toLongLong());
    if (state->currentIndex >= 0) state->positionMs = qMax<qint64>(0, query.value(2).toLongLong());
    else {
        if (!state->items.isEmpty()) state->currentIndex = 0;
        state->durationMs = state->items.isEmpty() ? 0 : state->items.first().durationMs;
    }
    if (state->durationMs > 0) state->positionMs = qMin(state->positionMs, state->durationMs);
    state->volume = qBound(0, query.value(4).toInt(), 100);
    state->muted = query.value(5).toBool();
    const int mode = query.value(6).toInt();
    state->mode = mode >= int(PlaybackMode::Loop) && mode <= int(PlaybackMode::RepeatOne)
        ? PlaybackMode(mode) : PlaybackMode::Random;
    state->wasPlaying = restoredCurrent && query.value(7).toBool();
    return true;
}

bool PlaybackStateStore::savePreferences(const PlaybackPreferences& preferences, QString* error)
{
    if (error) error->clear();
    if (!isWritable()) return fail(error, QStringLiteral("播放偏好数据库处于只读模式。"));
    const QJsonObject object{{"rememberVolume", preferences.rememberVolume},
        {"startupVolume", qBound(0, preferences.startupVolume, 100)}, {"restoreQueue", preferences.restoreQueue},
        {"restorePosition", preferences.restorePosition}, {"autoPlay", preferences.autoPlay}};
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO playback_preferences(id,data) VALUES(1,?) ON CONFLICT(id) DO UPDATE SET data=excluded.data"));
    query.addBindValue(QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)));
    return query.exec() || fail(error, query.lastError().text());
}

bool PlaybackStateStore::saveSession(const PersistentPlaybackState& state, bool includeQueue, QString* error)
{
    if (error) error->clear();
    if (!isWritable()) return fail(error, QStringLiteral("播放偏好数据库处于只读模式。"));
    QJsonArray items;
    if (includeQueue) for (const auto& item : state.items) items.append(encodeItem(item));
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO playback_session(id,queue_json,current_index,position_ms,duration_ms,volume,muted,mode,was_playing) "
        "VALUES(1,:queue,:index,:position,:duration,:volume,:muted,:mode,:playing) ON CONFLICT(id) DO UPDATE SET "
        "queue_json=CASE WHEN :include_queue THEN excluded.queue_json ELSE playback_session.queue_json END,"
        "current_index=excluded.current_index,position_ms=excluded.position_ms,duration_ms=excluded.duration_ms,"
        "volume=excluded.volume,muted=excluded.muted,mode=excluded.mode,was_playing=excluded.was_playing"));
    query.bindValue(QStringLiteral(":queue"), QString::fromUtf8(QJsonDocument(items).toJson(QJsonDocument::Compact)));
    query.bindValue(QStringLiteral(":include_queue"), includeQueue);
    query.bindValue(QStringLiteral(":index"), state.currentIndex);
    query.bindValue(QStringLiteral(":position"), qMax<qint64>(0, state.positionMs));
    query.bindValue(QStringLiteral(":duration"), qMax<qint64>(0, state.durationMs));
    query.bindValue(QStringLiteral(":volume"), qBound(0, state.volume, 100));
    query.bindValue(QStringLiteral(":muted"), state.muted);
    query.bindValue(QStringLiteral(":mode"), int(state.mode));
    query.bindValue(QStringLiteral(":playing"), state.wasPlaying);
    return query.exec() || fail(error, query.lastError().text());
}

bool PlaybackStateStore::savePreferencesAndSession(const PlaybackPreferences& preferences,
                                                   const PersistentPlaybackState& state, QString* error)
{
    if (error) error->clear();
    if (!isWritable()) return fail(error, QStringLiteral("播放偏好数据库处于只读模式。"));
    if (!m_database.transaction()) return fail(error, m_database.lastError().text());
    if (!savePreferences(preferences, error) || !saveSession(state, true, error)) {
        m_database.rollback();
        return false;
    }
    if (!m_database.commit()) {
        const QString message = m_database.lastError().text();
        m_database.rollback();
        return fail(error, message);
    }
    return true;
}

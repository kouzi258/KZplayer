#include "librarymvstore.h"
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>
#include <algorithm>

namespace {
QString text(const QString& value) { return value.isNull() ? QStringLiteral("") : value; }
class Connection {
public:
    QString name = "MvLibrary_" + QUuid::createUuid().toString();
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", name);
    Connection(const QString& path, bool readOnly, QString* error) {
        if (error) error->clear();
        db.setDatabaseName(path);
        db.setConnectOptions(readOnly ? "QSQLITE_OPEN_READONLY" : "QSQLITE_BUSY_TIMEOUT=3000");
        if (!db.open()) { if (error) *error = db.lastError().text(); return; }
        QSqlQuery(db).exec("PRAGMA foreign_keys=ON");
    }
    ~Connection() { db.close(); db = {}; QSqlDatabase::removeDatabase(name); }
};
bool run(QSqlDatabase& db, const QString& sql, const QVariantList& values, QString* error) {
    QSqlQuery query(db);
    query.prepare(sql);
    for (const auto& value : values) query.addBindValue(value);
    if (query.exec()) return true;
    if (error) *error = query.lastError().text();
    return false;
}
QString key(QString name) {
    name = name.normalized(QString::NormalizationForm_KC).toCaseFolded().trimmed();
    name.replace(QRegularExpression(QStringLiteral("(?:[\\[（(【]\\s*mv\\s*[\\]）)】]|\\s+mv)$"),
                                    QRegularExpression::CaseInsensitiveOption), "");
    name.remove(QRegularExpression(QStringLiteral("[\\s_\\-–—]+")));
    return name;
}
QList<MvVideo> readVideos(QSqlDatabase& db, QString* error) {
    QSqlQuery query(db);
    if (!query.exec("SELECT mv_id,audio_asset_id,title,local_url,web_url,manual_binding FROM mv_videos ORDER BY title,mv_id")) {
        if (error) *error = query.lastError().text();
        return {};
    }
    QList<MvVideo> result;
    while (query.next()) {
        MvVideo video;
        video.mvId = query.value(0).toString(); video.audioAssetId = query.value(1).toString();
        video.title = query.value(2).toString(); video.localUrl = QUrl(query.value(3).toString());
        video.webUrl = QUrl(query.value(4).toString()); video.manualBinding = query.value(5).toBool();
        video.localAvailable = video.localUrl.isLocalFile() && QFileInfo(video.localUrl.toLocalFile()).isFile();
        result.append(video);
    }
    return result;
}
bool upsert(QSqlDatabase& db, const MvVideo& v, QString* error) {
    return run(db, "INSERT INTO mv_videos(mv_id,audio_asset_id,title,local_url,web_url,manual_binding,updated_at) "
                   "VALUES(?,?,?,?,?,?,?) ON CONFLICT(mv_id) DO UPDATE SET audio_asset_id=excluded.audio_asset_id,"
                   "title=excluded.title,local_url=excluded.local_url,web_url=excluded.web_url,"
                   "manual_binding=excluded.manual_binding,updated_at=excluded.updated_at",
               {v.mvId, v.audioAssetId.isEmpty() ? QVariant() : QVariant(v.audioAssetId), text(v.title),
                text(v.localUrl.toString(QUrl::FullyEncoded)), text(v.webUrl.toString(QUrl::FullyEncoded)),
                v.manualBinding ? 1 : 0, QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}, error);
}
}

LibraryMvStore::LibraryMvStore(QString databasePath, bool readOnly)
    : m_path(std::move(databasePath)), m_readOnly(readOnly) {}

QList<MvVideo> LibraryMvStore::videos(QString* error) const {
    Connection connection(m_path, true, error);
    return connection.db.isOpen() ? readVideos(connection.db, error) : QList<MvVideo>{};
}
QList<MvAudio> LibraryMvStore::audioChoices(QString* error) const {
    Connection connection(m_path, true, error);
    if (!connection.db.isOpen()) return {};
    QSqlQuery query(connection.db);
    if (!query.exec("SELECT asset_id,title,artist FROM media_assets ORDER BY title,artist,asset_id")) {
        if (error) *error = query.lastError().text();
        return {};
    }
    QList<MvAudio> result;
    while (query.next()) result.append({query.value(0).toString(),query.value(1).toString(),query.value(2).toString()});
    return result;
}

bool LibraryMvStore::saveBinding(const MvVideo& input, QString* error) const {
    if (error) error->clear();
    const auto fail = [error](const QString& reason) { if (error) *error = reason; return false; };
    if (m_readOnly) return fail(QStringLiteral("资料库为只读，无法保存 MV 绑定。"));
    if ((!input.localUrl.isEmpty() && (!input.localUrl.isLocalFile() || !input.localUrl.isValid()
                                      || !QFileInfo(input.localUrl.toLocalFile()).isAbsolute()))
        || (!input.webUrl.isEmpty() && (!input.webUrl.isValid() || input.webUrl.host().isEmpty()
            || !QStringList{"http","https","rtsp","rtsps","rtmp","rtmps","srt","udp","rtp","tcp"}.contains(input.webUrl.scheme().toLower()))))
        return fail(QStringLiteral("Local 必须是本地文件路径，Web 必须是有效的视频直链或流地址。"));
    if (input.localUrl.isEmpty() && input.webUrl.isEmpty()) return fail(QStringLiteral("请至少填写一个 MV 地址。"));
    Connection connection(m_path, false, error);
    auto& db = connection.db;
    if (!db.isOpen() || !db.transaction()) return false;
    auto video = input;
    if (video.mvId.isEmpty()) video.mvId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    video.manualBinding = true;
    if (video.title.trimmed().isEmpty()) video.title = QFileInfo(video.localUrl.toLocalFile()).completeBaseName();
    if (video.title.isEmpty()) video.title = QStringLiteral("网络 MV");
    QSqlQuery duplicate(db);
    duplicate.prepare("SELECT mv_id FROM mv_videos WHERE mv_id<>? AND ((audio_asset_id=? AND ?<>'') OR (local_url=? AND ?<>'')) LIMIT 1");
    duplicate.addBindValue(video.mvId); duplicate.addBindValue(text(video.audioAssetId)); duplicate.addBindValue(text(video.audioAssetId));
    duplicate.addBindValue(video.localUrl.toString(QUrl::FullyEncoded)); duplicate.addBindValue(video.localUrl.toString(QUrl::FullyEncoded));
    if (!duplicate.exec()) { db.rollback(); return fail(duplicate.lastError().text()); }
    if (duplicate.next()) { db.rollback(); return fail(QStringLiteral("该音频或本地视频已有 MV 记录，请编辑原记录。")); }
    if (!upsert(db, video, error)) { db.rollback(); return false; }
    if (!db.commit()) return fail(db.lastError().text());
    return true;
}

QHash<QString, QString> LibraryMvStore::remoteAudioAssetIds(const QString& serverId, QString* error) const {
    Connection connection(m_path, true, error);
    if (!connection.db.isOpen()) return {};
    QSqlQuery query(connection.db);
    query.prepare("SELECT e.relative_path,e.asset_id FROM library_entries e JOIN library_roots r ON r.root_id=e.root_id "
                  "WHERE r.server_id=? AND e.source_kind='remote' AND e.state<>'removed'");
    query.addBindValue(serverId);
    if (!query.exec()) { if (error) *error = query.lastError().text(); return {}; }
    QHash<QString, QString> result;
    while (query.next()) result.insert(query.value(0).toString(), query.value(1).toString());
    return result;
}

bool LibraryMvStore::scanDirectory(const QString& directory, QString* error) const {
    if (error) error->clear();
    if (m_readOnly) { if (error) *error = QStringLiteral("资料库为只读，未执行 MV 扫描。"); return false; }
    if (!QFileInfo(directory).isDir()) { if (error) *error = QStringLiteral("MV_Video 目录不存在或无法读取。"); return false; }
    QStringList paths;
    const QSet<QString> extensions{"mp4","mkv","avi","mov","flv","webm","wmv","ts","m4v","mpeg","mpg","m3u8"};
    QDirIterator files(directory, QDir::Files | QDir::Readable | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString path = files.next();
        if (extensions.contains(QFileInfo(path).suffix().toLower())) paths.append(QFileInfo(path).absoluteFilePath());
        if (paths.size() > 10000) { if (error) *error = QStringLiteral("MV 文件超过 10000 个，请缩小目录。"); return false; }
    }
    paths.sort(Qt::CaseInsensitive);
    Connection connection(m_path, false, error);
    auto& db = connection.db;
    if (!db.isOpen()) return false;
    // Serialize the read/modify/write window with manual edits. Reading first
    // and only then starting a transaction could overwrite a new manual binding.
    if (!run(db, "BEGIN IMMEDIATE", {}, error)) return false;
    // Distinct assets, not entries, are candidates: multiple copies of one audio
    // file must not create a false ambiguity.
    QHash<QString, QSet<QString>> fileKeys, artistKeys, titleKeys;
    QSqlQuery audio(db);
    if (!audio.exec("SELECT a.asset_id,a.title,a.artist,e.source_url FROM media_assets a LEFT JOIN library_entries e ON e.asset_id=a.asset_id")) {
        if (error) *error = audio.lastError().text(); return false;
    }
    while (audio.next()) {
        const QString id = audio.value(0).toString(), title = audio.value(1).toString(), artist = audio.value(2).toString();
        if (!key(title).isEmpty()) titleKeys[key(title)].insert(id);
        if (!artist.isEmpty() && artist != QStringLiteral("未知歌手")) {
            artistKeys[key(artist + " - " + title)].insert(id);
            artistKeys[key(title + " - " + artist)].insert(id);
        }
        const QUrl source(audio.value(3).toString());
        if (source.isLocalFile()) fileKeys[key(QFileInfo(source.toLocalFile()).completeBaseName())].insert(id);
    }
    audio.finish();
    auto records = readVideos(db, error);
    if (error && !error->isEmpty()) return false;
    for (const QString& path : paths) {
        const QUrl url = QUrl::fromLocalFile(path);
        auto existing = std::find_if(records.begin(), records.end(), [&](const MvVideo& v) { return v.localUrl == url; });
        MvVideo video = existing == records.end() ? MvVideo{} : *existing;
        if (video.manualBinding) continue;
        if (video.mvId.isEmpty()) video.mvId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        video.title = QFileInfo(path).completeBaseName(); video.localUrl = url; video.localAvailable = true;
        if (video.audioAssetId.isEmpty()) {
            const QString name = key(video.title);
            QSet<QString> candidates = fileKeys.value(name);
            if (candidates.isEmpty()) candidates = artistKeys.value(name);
            if (candidates.isEmpty()) candidates = titleKeys.value(name);
            if (candidates.size() == 1) {
                const QString asset = *candidates.cbegin();
                auto bound = std::find_if(records.begin(), records.end(), [&](const MvVideo& v) { return v.audioAssetId == asset && v.mvId != video.mvId; });
                if (bound == records.end()) video.audioAssetId = asset;
                else if (bound->localUrl.isEmpty() || (!bound->manualBinding && !bound->localAvailable)) {
                    if (existing != records.end() && !run(db, "DELETE FROM mv_videos WHERE mv_id=?", {video.mvId}, error)) { db.rollback(); return false; }
                    // Keep Web and the audio identity when a local file moves.
                    video.mvId = bound->mvId; video.audioAssetId = asset; video.webUrl = bound->webUrl;
                    video.manualBinding = bound->manualBinding;
                    *bound = video;
                }
            }
        }
        if (!upsert(db, video, error)) { db.rollback(); return false; }
        if (existing == records.end()) records.append(video);
        else *existing = video;
    }
    if (!db.commit()) { if (error) *error = db.lastError().text(); return false; }
    return true;
}

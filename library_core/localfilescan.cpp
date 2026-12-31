#include "localfilescan_p.h"
#include "audioformats.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <utility>

namespace LocalFileScan
{
constexpr int kFingerprintChunkSize = 64 * 1024;

QString normalizedPath(const QString& path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical);
}

QString relativePathForRoot(const QString& filePath, const QString& rootPath)
{
    return QDir::fromNativeSeparators(QDir(rootPath).relativeFilePath(filePath));
}

QString sampledFingerprint(const QString& path, QString* errorMessage)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        if (errorMessage)
        {
            *errorMessage = file.errorString();
        }
        return {};
    }

    const qint64 size = file.size();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArrayLiteral("qtmusic-sampled-fingerprint-v1"));
    hash.addData(QByteArray::number(size));

    const QList<qint64> offsets = {
        0,
        qMax<qint64>(0, (size / 2) - (kFingerprintChunkSize / 2)),
        qMax<qint64>(0, size - kFingerprintChunkSize)
    };
    QSet<qint64> visited;
    for (const qint64 offset : offsets)
    {
        if (visited.contains(offset))
        {
            continue;
        }
        visited.insert(offset);
        if (!file.seek(offset))
        {
            if (errorMessage)
            {
                *errorMessage = file.errorString();
            }
            return {};
        }
        hash.addData(QByteArray::number(offset));
        hash.addData(file.read(kFingerprintChunkSize));
        if (file.error() != QFileDevice::NoError)
        {
            if (errorMessage)
            {
                *errorMessage = file.errorString();
            }
            return {};
        }
    }
    return QString::fromLatin1(hash.result().toHex());
}

namespace
{
QString fullContentHash(const QString& path, const Cancelled& cancelled, QString* errorMessage)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        if (errorMessage)
        {
            *errorMessage = file.errorString();
        }
        return {};
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd())
    {
        if (cancelled && cancelled()) return {};
        const QByteArray chunk = file.read(1024 * 1024);
        if (file.error() != QFileDevice::NoError)
        {
            if (errorMessage)
            {
                *errorMessage = file.errorString();
            }
            return {};
        }
        hash.addData(chunk);
    }
    return QString::fromLatin1(hash.result().toHex());
}

void metadataFromFileName(
    const QString& path,
    QString* title,
    QString* artist,
    QString* album)
{
    const QString baseName = QFileInfo(path).completeBaseName();
    const int separator = baseName.indexOf(QLatin1Char('-'));
    if (separator > 0 && separator < baseName.size() - 1)
    {
        *artist = baseName.left(separator).trimmed();
        *title = baseName.mid(separator + 1).trimmed();
    }
    else
    {
        *title = baseName.trimmed();
        *artist = QStringLiteral("未知歌手");
    }
    if (title->isEmpty())
    {
        *title = QStringLiteral("未知歌曲");
    }
    *album = QStringLiteral("未知专辑");
}

struct Previous
{
    QString entryId;
    QString url;
    QString fingerprint;
    QString contentHash;
    qint64 size = 0;
    qint64 modifiedMs = 0;
    bool available = false;
    bool hasDuration = false;

    bool matches(const EntryInput& file) const
    {
        return !contentHash.isEmpty() && size == file.fileSize && modifiedMs == file.modifiedMs &&
               fingerprint == file.fingerprint && url == file.sourceUrl;
    }
};

bool readPrevious(QSqlDatabase& db, QHash<QString, Previous>& previous,
                  const Cancelled& cancelled, LibraryReconcileResult& result)
{
    QSqlQuery query(db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT e.relative_path,e.entry_id,e.source_url,e.observed_fingerprint,a.full_content_hash,"
        "e.file_size,e.modified_ms,e.state='available',a.duration_ms>0 "
        "FROM library_entries e JOIN media_assets a ON a.asset_id=e.asset_id WHERE e.root_id=?"));
    query.addBindValue(result.rootId);
    if (!query.exec()) {
        result.errors.append(query.lastError().text());
        return false;
    }
    while (query.next()) {
        if (cancelled && cancelled()) {
            result.cancelled = true;
            return false;
        }
        previous.insert(query.value(0).toString(),
                        {query.value(1).toString(), query.value(2).toString(), query.value(3).toString(),
                         query.value(4).toString(), query.value(5).toLongLong(), query.value(6).toLongLong(),
                         query.value(7).toBool(), query.value(8).toBool()});
    }
    if (query.lastError().isValid()) {
        result.errors.append(query.lastError().text());
        return false;
    }
    return true;
}

void readTags(EntryInput& file, const QString& path, const ReadMetadata& read)
{
    metadataFromFileName(path, &file.title, &file.artist, &file.album);
    if (!read) return;
    const auto metadata = read(QUrl::fromLocalFile(path));
    const auto assign = [](QString& field, const QString& value) {
        const auto text = value.trimmed();
        if (text.isEmpty()) return false;
        field = text;
        return true;
    };
    file.titleAuthoritative = assign(file.title, metadata.title);
    file.artistAuthoritative = assign(file.artist, metadata.artist);
    file.albumAuthoritative = assign(file.album, metadata.album);
    if (metadata.durationMs > 0) {
        file.durationMs = metadata.durationMs;
        file.durationAuthoritative = true;
    }
}
}

Plan inspect(QSqlDatabase& db, const QString& root, bool recursive,
             const ReadMetadata& read, const Cancelled& cancelled, LibraryReconcileResult& result)
{
    QHash<QString, Previous> previous;
    if (!readPrevious(db, previous, cancelled, result)) return {};
    Plan plan;
    QList<EntryInput> newPaths;
    QDirIterator iterator(root, QDir::Files | QDir::NoDotAndDotDot,
                          recursive ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
    while (iterator.hasNext()) {
        if (cancelled && cancelled()) {
            result.cancelled = true;
            return {};
        }
        const auto info = iterator.nextFileInfo();
        if (!AudioFormats::supports(info)) continue;
        const auto path = normalizedPath(info.filePath());
        EntryInput file;
        file.rootId = result.rootId;
        file.relativePath = relativePathForRoot(path, root);
        file.sourceUrl = QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
        file.fileSize = info.size();
        file.modifiedMs = info.lastModified().toMSecsSinceEpoch();
        file.available = true;

        // Keep the content sample check even when timestamps and sizes match.
        QString error;
        file.fingerprint = sampledFingerprint(path, &error);
        if (file.fingerprint.isEmpty()) {
            result.errors.append(QStringLiteral("%1: %2").arg(path, error));
            continue;
        }
        const auto prior = previous.take(file.relativePath);
        if (prior.matches(file)) {
            if (prior.available && (!read || prior.hasDuration)) {
                ++result.discovered;
                plan.hasUnchanged = true;
                continue;
            }
            file.fullContentHash = prior.contentHash;
        } else {
            file.fullContentHash = fullContentHash(path, cancelled, &error);
            if (file.fullContentHash.isEmpty()) {
                if (cancelled && cancelled()) {
                    result.cancelled = true;
                    return {};
                }
                result.errors.append(QStringLiteral("%1: %2").arg(path, error));
                continue;
            }
        }
        readTags(file, path, read);
        const QFileInfo after(path);
        if (!after.isFile() || after.size() != file.fileSize ||
            after.lastModified().toMSecsSinceEpoch() != file.modifiedMs) {
            result.errors.append(QStringLiteral("扫描时文件已变化，请稍后重试：%1").arg(path));
            continue;
        }
        ++result.discovered;
        if (prior.entryId.isEmpty()) newPaths.append(std::move(file));
        else plan.entries.append(std::move(file));
    }
    // Reappearing exact paths must regain their old identity before any new
    // path can be matched as a rename by content.
    plan.entries.append(std::move(newPaths));
    for (auto i = previous.cbegin(); i != previous.cend(); ++i) {
        if (i.value().available)
            plan.missing.insert(i.key(), i.value().entryId);
    }
    return plan;
}

bool markMissing(QSqlDatabase& db, const Plan& plan, const QString& scanTime,
                 const Cancelled& cancelled, LibraryReconcileResult& result)
{
    // Only missing paths can be move candidates. Marking the entire root as
    // unseen allows a new duplicate to steal a still-present file's entry ID.
    QSqlQuery mark(db);
    mark.prepare(QStringLiteral(
        "UPDATE library_entries SET state='unseen' WHERE root_id=? AND entry_id=? "
        "AND relative_path=? AND state='available'"));
    for (auto i = plan.missing.cbegin(); i != plan.missing.cend(); ++i) {
        if (cancelled && cancelled()) {
            result.cancelled = true;
            return false;
        }
        mark.bindValue(0, result.rootId);
        mark.bindValue(1, i.value());
        mark.bindValue(2, i.key());
        if (!mark.exec()) {
            result.errors.append(mark.lastError().text());
            return false;
        }
    }
    if (plan.hasUnchanged) {
        QSqlQuery seen(db);
        seen.prepare(QStringLiteral(
            "UPDATE library_entries SET last_seen_at=? WHERE root_id=? AND state='available'"));
        seen.addBindValue(scanTime);
        seen.addBindValue(result.rootId);
        if (!seen.exec()) {
            result.errors.append(seen.lastError().text());
            return false;
        }
    }
    return true;
}
}

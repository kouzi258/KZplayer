#pragma once

#include "librarytypes.h"

#include <QHash>
#include <functional>

class QSqlDatabase;

// Private to LibraryCore. Discover files outside the write transaction, then
// apply only the resulting paths and changes through the existing identity rules.
namespace LocalFileScan
{
struct EntryInput
{
    QString rootId;
    QString relativePath;
    QString sourceUrl;
    QString fingerprint;
    QString fullContentHash;
    QString legacyId;
    QString title;
    QString artist;
    QString album;
    QString coverUrl;
    QString lyricUrl;
    QString quality;
    qint64 durationMs = 0;
    qint64 fileSize = 0;
    qint64 modifiedMs = 0;
    bool titleAuthoritative = false;
    bool artistAuthoritative = false;
    bool albumAuthoritative = false;
    bool durationAuthoritative = false;
    bool available = false;
};

struct Plan
{
    QList<EntryInput> entries;
    QHash<QString, QString> missing; // relative path -> previous entry ID
    bool hasUnchanged = false;
};

using Cancelled = std::function<bool()>;
using ReadMetadata = std::function<LibraryMediaMetadata(const QUrl&)>;

QString normalizedPath(const QString& path);
QString relativePathForRoot(const QString& filePath, const QString& rootPath);
QString sampledFingerprint(const QString& path, QString* errorMessage);

Plan inspect(QSqlDatabase& db, const QString& root, bool recursive,
             const ReadMetadata& read, const Cancelled& cancelled, LibraryReconcileResult& result);

bool markMissing(QSqlDatabase& db, const Plan& plan, const QString& scanTime,
                 const Cancelled& cancelled, LibraryReconcileResult& result);
}

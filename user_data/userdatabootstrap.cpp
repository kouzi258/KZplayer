#include "userdatabootstrap.h"
#include "applicationpaths.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>

namespace
{
constexpr int kManifestSchemaVersion = 1;
constexpr int kAutomaticSnapshotLimit = 5;

QString normalizedAbsolutePath(const QString& path)
{
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

QString canonicalSourcePath(const QString& path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical);
}

QString pathIdentity(const QString& path)
{
#ifdef Q_OS_WIN
    return canonicalSourcePath(path).toLower();
#else
    return canonicalSourcePath(path);
#endif
}

QString utcTimestamp()
{
    return QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd'T'HHmmsszzz'Z'"));
}

QString sourceKey(const QString& sourcePath)
{
    QString baseName = QFileInfo(sourcePath).completeBaseName();
    baseName.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")), QStringLiteral("_"));
    if (baseName.isEmpty())
    {
        baseName = QStringLiteral("database");
    }

    const QByteArray digest = QCryptographicHash::hash(
        canonicalSourcePath(sourcePath).toUtf8(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("%1-%2").arg(baseName, QString::fromLatin1(digest.left(12)));
}

QJsonObject sourceFingerprint(const QString& sourcePath)
{
    const QFileInfo info(sourcePath);
    QJsonObject fingerprint;
    fingerprint.insert(QStringLiteral("sourcePath"), sourcePath);
    fingerprint.insert(QStringLiteral("sourceCanonicalPath"), canonicalSourcePath(sourcePath));
    fingerprint.insert(QStringLiteral("sourceFileSize"), static_cast<double>(info.size()));
    fingerprint.insert(QStringLiteral("sourceLastModifiedUtc"),
                       info.lastModified().toUTC().toString(Qt::ISODateWithMs));
    const QFileInfo walInfo(sourcePath + QStringLiteral("-wal"));
    fingerprint.insert(QStringLiteral("sourceWalSize"),
                       static_cast<double>(walInfo.exists() ? walInfo.size() : 0));
    fingerprint.insert(QStringLiteral("sourceWalLastModifiedUtc"),
                       walInfo.exists()
                           ? walInfo.lastModified().toUTC().toString(Qt::ISODateWithMs)
                           : QString());
    const QFileInfo shmInfo(sourcePath + QStringLiteral("-shm"));
    fingerprint.insert(QStringLiteral("sourceShmSize"),
                       static_cast<double>(shmInfo.exists() ? shmInfo.size() : 0));
    fingerprint.insert(QStringLiteral("sourceShmLastModifiedUtc"),
                       shmInfo.exists()
                           ? shmInfo.lastModified().toUTC().toString(Qt::ISODateWithMs)
                           : QString());
    return fingerprint;
}

QByteArray fileSha256(const QString& path, bool* ok)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        *ok = false;
        return {};
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd())
    {
        const QByteArray block = file.read(1024 * 1024);
        if (block.isEmpty() && file.error() != QFileDevice::NoError)
        {
            *ok = false;
            return {};
        }
        hash.addData(block);
    }

    *ok = true;
    return hash.result().toHex();
}

QJsonObject manifestFileEntry(const QString& path, const QString& name, bool complete)
{
    bool hashOk = false;
    const QByteArray digest = complete ? fileSha256(path, &hashOk) : QByteArray();
    const QFileInfo info(path);

    QJsonObject entry;
    entry.insert(QStringLiteral("name"), name);
    entry.insert(QStringLiteral("size"), static_cast<double>(info.exists() ? info.size() : 0));
    entry.insert(QStringLiteral("sha256"), QString::fromLatin1(digest));
    entry.insert(QStringLiteral("complete"), complete && hashOk);
    return entry;
}

bool writeManifestAtomically(const QString& directory,
                             const QJsonObject& manifest,
                             QString* errorMessage)
{
    const QString finalPath = QDir(directory).filePath(QStringLiteral("manifest.json"));
    const QString partPath = finalPath + QStringLiteral(".part");
    QFile::remove(partPath);

    QFile file(partPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        *errorMessage = file.errorString();
        return false;
    }

    const QByteArray bytes = QJsonDocument(manifest).toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size() || !file.flush())
    {
        *errorMessage = file.errorString();
        file.close();
        return false;
    }
    file.close();

    if (!QFile::rename(partPath, finalPath))
    {
        *errorMessage = QStringLiteral("无法完成清单原子重命名");
        return false;
    }
    return true;
}

bool ensureDirectory(const QString& path, UserDataBootstrapResult* result)
{
    if (QDir().mkpath(path))
    {
        return true;
    }

    result->diagnostics.append({QStringLiteral("prepare-directories"),
                                path,
                                QStringLiteral("directory-create-failed"),
                                QStringLiteral("无法创建用户数据目录")});
    result->message = QStringLiteral("无法创建用户数据目录，启动已取消。");
    result->status = UserDataBootstrapStatus::Fatal;
    return false;
}

bool removeInterruptedFiles(const QString& root, UserDataBootstrapResult* result)
{
    QDirIterator iterator(root,
                          QDir::Files | QDir::NoDotAndDotDot,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext())
    {
        const QString path = iterator.next();
        if (!QFileInfo(path).fileName().endsWith(QStringLiteral(".part")))
        {
            continue;
        }
        if (!QFile::remove(path))
        {
            result->diagnostics.append({QStringLiteral("cleanup-interrupted-files"),
                                        path,
                                        QStringLiteral("remove-failed"),
                                        QStringLiteral("无法清理中断的临时文件")});
            result->message = QStringLiteral("无法清理中断的备份文件，启动已取消。");
            result->status = UserDataBootstrapStatus::Fatal;
            return false;
        }
    }
    return true;
}

UserDataPaths resolvePaths(const UserDataBootstrapOptions& options)
{
    const QString applicationDirectory = normalizedAbsolutePath(options.applicationDirectory);
    const bool portable = QtMusicPaths::isPortable(applicationDirectory, options.arguments);

    QString root = portable
        ? QDir(applicationDirectory).filePath(QStringLiteral("data"))
        : options.standardDataRoot;
    if (root.trimmed().isEmpty())
    {
        root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    }
    root = normalizedAbsolutePath(root);

    UserDataPaths paths;
    paths.root = root;
    paths.databaseDirectory = QDir(root).filePath(QStringLiteral("database"));
    paths.backupDirectory = QDir(root).filePath(QStringLiteral("backups"));
    paths.exportDirectory = QDir(root).filePath(QStringLiteral("exports"));
    paths.recoveryDirectory = QDir(root).filePath(QStringLiteral("recovery"));
    paths.lockFilePath = QDir(root).filePath(QStringLiteral("bootstrap.lock"));
    paths.portable = portable;
    paths.legacyDirectories.append(applicationDirectory);
    if (!portable && !options.workingDirectory.isEmpty())
        paths.legacyDirectories.append(normalizedAbsolutePath(options.workingDirectory));
    paths.legacyDirectories.removeDuplicates();
    return paths;
}

QStringList discoverLegacyDatabases(const UserDataPaths& paths)
{
    const QStringList names = {
        QStringLiteral("QtMusic.db"),
        QStringLiteral("favorites.db"),
        QStringLiteral("playlist_module.db")
    };
    QStringList result;
    QSet<QString> seen;
    for (const QString& root : paths.legacyDirectories)
    {
        for (const QString& name : names)
        {
            const QString candidate = QDir(root).filePath(name);
            const QFileInfo info(candidate);
            if (!info.isFile())
            {
                continue;
            }

            const QString identity = pathIdentity(candidate);
            if (seen.contains(identity))
            {
                continue;
            }
            seen.insert(identity);
            result.append(canonicalSourcePath(candidate));
        }
    }
    return result;
}

QJsonObject readJsonObject(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    return document.isObject() ? document.object() : QJsonObject();
}

bool hasMatchingSnapshot(const QString& sourceRoot, const QJsonObject& fingerprint)
{
    const QStringList fingerprintFields = {
        QStringLiteral("sourceCanonicalPath"),
        QStringLiteral("sourceFileSize"),
        QStringLiteral("sourceLastModifiedUtc"),
        QStringLiteral("sourceWalSize"),
        QStringLiteral("sourceWalLastModifiedUtc"),
        QStringLiteral("sourceShmSize"),
        QStringLiteral("sourceShmLastModifiedUtc")
    };
    const QFileInfoList directories = QDir(sourceRoot).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo& directory : directories)
    {
        const QJsonObject manifest = readJsonObject(
            QDir(directory.absoluteFilePath()).filePath(QStringLiteral("manifest.json")));
        if (manifest.value(QStringLiteral("mode")).toString()
                != QStringLiteral("consistent_snapshot")
            || !manifest.value(QStringLiteral("complete")).toBool())
        {
            continue;
        }

        bool matches = true;
        for (const QString& field : fingerprintFields)
        {
            if (manifest.value(field) != fingerprint.value(field))
            {
                matches = false;
                break;
            }
        }
        if (matches)
        {
            return true;
        }
    }
    return false;
}

bool runQuickCheck(QSqlDatabase& database, QString* resultText)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("PRAGMA quick_check")))
    {
        *resultText = query.lastError().text();
        return false;
    }

    bool sawRow = false;
    while (query.next())
    {
        sawRow = true;
        const QString row = query.value(0).toString();
        if (row.compare(QStringLiteral("ok"), Qt::CaseInsensitive) != 0)
        {
            *resultText = row;
            return false;
        }
    }
    *resultText = sawRow ? QStringLiteral("ok") : QStringLiteral("quick_check returned no rows");
    return sawRow;
}

bool createSnapshot(const QString& sourcePath,
                    const QString& backupRoot,
                    const QJsonObject& fingerprint,
                    QString* errorMessage)
{
    const QString sourceRoot = QDir(backupRoot).filePath(sourceKey(sourcePath));
    if (!QDir().mkpath(sourceRoot))
    {
        *errorMessage = QStringLiteral("无法创建备份目录");
        return false;
    }
    if (hasMatchingSnapshot(sourceRoot, fingerprint))
    {
        return true;
    }

    const QString snapshotDirectory = QDir(sourceRoot).filePath(
        utcTimestamp() + QStringLiteral("-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8));
    if (!QDir().mkpath(snapshotDirectory))
    {
        *errorMessage = QStringLiteral("无法创建快照目录");
        return false;
    }

    const QString partPath = QDir(snapshotDirectory).filePath(QStringLiteral("snapshot.sqlite.part"));
    const QString finalPath = QDir(snapshotDirectory).filePath(QStringLiteral("snapshot.sqlite"));
    const QString connectionName = QStringLiteral("QtMusicUserDataSnapshot_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    bool snapshotCreated = false;

    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        database.setDatabaseName(sourcePath);
        if (!database.open())
        {
            *errorMessage = database.lastError().text();
        }
        else
        {
            QString escapedPath = QDir::toNativeSeparators(partPath);
            escapedPath.replace(QLatin1Char('\''), QStringLiteral("''"));
            QSqlQuery query(database);
            if (!query.exec(QStringLiteral("VACUUM INTO '%1'").arg(escapedPath)))
            {
                *errorMessage = query.lastError().text();
            }
            else
            {
                snapshotCreated = true;
            }
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);

    if (!snapshotCreated || !QFile::rename(partPath, finalPath))
    {
        if (errorMessage->isEmpty())
        {
            *errorMessage = QStringLiteral("无法完成快照文件原子重命名");
        }
        return false;
    }

    const QJsonObject fileEntry = manifestFileEntry(
        finalPath, QStringLiteral("snapshot.sqlite"), true);
    const bool complete = fileEntry.value(QStringLiteral("complete")).toBool();
    QJsonObject manifest = fingerprint;
    manifest.insert(QStringLiteral("schemaVersion"), kManifestSchemaVersion);
    manifest.insert(QStringLiteral("mode"), QStringLiteral("consistent_snapshot"));
    manifest.insert(QStringLiteral("createdAtUtc"),
                    QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    manifest.insert(QStringLiteral("quickCheckResult"), QStringLiteral("ok"));
    manifest.insert(QStringLiteral("complete"), complete);
    manifest.insert(QStringLiteral("files"), QJsonArray{fileEntry});
    if (!complete)
    {
        *errorMessage = QStringLiteral("无法计算快照校验值");
        return false;
    }
    return writeManifestAtomically(snapshotDirectory, manifest, errorMessage);
}

bool copyAtomically(const QString& sourcePath,
                    const QString& destinationPath,
                    QString* errorMessage)
{
    const QString partPath = destinationPath + QStringLiteral(".part");
    QFile::remove(partPath);
    if (!QFile::copy(sourcePath, partPath))
    {
        *errorMessage = QStringLiteral("无法复制 %1").arg(sourcePath);
        return false;
    }
    if (!QFile::rename(partPath, destinationPath))
    {
        *errorMessage = QStringLiteral("无法完成恢复文件原子重命名");
        return false;
    }
    return true;
}

bool createRecoveryBundle(const QString& sourcePath,
                          const QString& recoveryRoot,
                          const QString& integrityResult,
                          QString* errorMessage)
{
    const QString directory = QDir(recoveryRoot).filePath(
        sourceKey(sourcePath) + QStringLiteral("-") + utcTimestamp()
        + QStringLiteral("-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8));
    if (!QDir().mkpath(directory))
    {
        *errorMessage = QStringLiteral("无法创建恢复包目录");
        return false;
    }

    const QStringList sourceFiles = {
        sourcePath,
        sourcePath + QStringLiteral("-wal"),
        sourcePath + QStringLiteral("-shm")
    };
    QJsonArray files;
    bool allComplete = true;
    for (const QString& sourceFile : sourceFiles)
    {
        if (!QFileInfo::exists(sourceFile))
        {
            continue;
        }
        const QString name = QFileInfo(sourceFile).fileName();
        const QString destination = QDir(directory).filePath(name);
        QString copyError;
        const bool copied = copyAtomically(sourceFile, destination, &copyError);
        const QJsonObject fileEntry = manifestFileEntry(destination, name, copied);
        files.append(fileEntry);
        if (!fileEntry.value(QStringLiteral("complete")).toBool())
        {
            allComplete = false;
            if (errorMessage->isEmpty())
            {
                *errorMessage = copyError.isEmpty()
                    ? QStringLiteral("无法校验恢复文件 %1").arg(name)
                    : copyError;
            }
        }
    }

    QJsonObject manifest = sourceFingerprint(sourcePath);
    manifest.insert(QStringLiteral("schemaVersion"), kManifestSchemaVersion);
    manifest.insert(QStringLiteral("mode"), QStringLiteral("raw_recovery_bundle"));
    manifest.insert(QStringLiteral("createdAtUtc"),
                    QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    manifest.insert(QStringLiteral("quickCheckResult"), integrityResult);
    manifest.insert(QStringLiteral("complete"), allComplete);
    manifest.insert(QStringLiteral("files"), files);

    QString manifestError;
    if (!writeManifestAtomically(directory, manifest, &manifestError))
    {
        if (errorMessage->isEmpty())
        {
            *errorMessage = manifestError;
        }
        return false;
    }
    return allComplete;
}

void enforceSnapshotRetention(const QString& sourceRoot)
{
    struct SnapshotDirectory
    {
        QString path;
        QDateTime createdAt;
    };

    QList<SnapshotDirectory> snapshots;
    const QFileInfoList directories = QDir(sourceRoot).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo& directory : directories)
    {
        const QJsonObject manifest = readJsonObject(
            QDir(directory.absoluteFilePath()).filePath(QStringLiteral("manifest.json")));
        if (manifest.value(QStringLiteral("mode")).toString()
                != QStringLiteral("consistent_snapshot")
            || !manifest.value(QStringLiteral("complete")).toBool())
        {
            continue;
        }
        snapshots.append({directory.absoluteFilePath(),
                          QDateTime::fromString(
                              manifest.value(QStringLiteral("createdAtUtc")).toString(),
                              Qt::ISODateWithMs)});
    }

    std::sort(snapshots.begin(), snapshots.end(), [](const auto& left, const auto& right) {
        return left.createdAt > right.createdAt;
    });
    for (qsizetype index = kAutomaticSnapshotLimit; index < snapshots.size(); ++index)
    {
        QDir(snapshots.at(index).path).removeRecursively();
    }
}

bool inspectLegacyDatabase(const QString& sourcePath,
                           const UserDataPaths& paths,
                           UserDataBootstrapResult* result)
{
    const QString connectionName = QStringLiteral("QtMusicUserDataInspect_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    QString integrityResult;
    bool healthy = false;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        database.setDatabaseName(sourcePath);
        if (!database.open())
        {
            integrityResult = database.lastError().text();
        }
        else
        {
            healthy = runQuickCheck(database, &integrityResult);
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);

    if (healthy)
    {
        QString snapshotError;
        const QJsonObject fingerprint = sourceFingerprint(sourcePath);
        if (createSnapshot(sourcePath, paths.backupDirectory, fingerprint, &snapshotError))
        {
            enforceSnapshotRetention(
                QDir(paths.backupDirectory).filePath(sourceKey(sourcePath)));
            return true;
        }
        integrityResult = QStringLiteral("snapshot failed: %1").arg(snapshotError);
    }

    QString recoveryError;
    const bool recoveryComplete = createRecoveryBundle(
        sourcePath, paths.recoveryDirectory, integrityResult, &recoveryError);
    result->diagnostics.append({QStringLiteral("inspect-legacy-database"),
                                sourcePath,
                                healthy ? QStringLiteral("snapshot-failed")
                                        : QStringLiteral("integrity-failed"),
                                recoveryComplete
                                    ? integrityResult
                                    : QStringLiteral("%1; recovery: %2")
                                          .arg(integrityResult, recoveryError)});
    return false;
}
}

QStringList UserDataPaths::legacyDatabaseCandidates(const QString& fileName) const
{
    QStringList candidates{QDir(databaseDirectory).filePath(fileName)};
    for (const auto& dir : legacyDirectories)
        candidates.append(QDir(dir).filePath(fileName));
    candidates.removeDuplicates();
    return candidates;
}

UserDataBootstrap::UserDataBootstrap() = default;

UserDataBootstrap::~UserDataBootstrap() = default;

UserDataBootstrapResult UserDataBootstrap::prepare(const UserDataBootstrapOptions& options)
{
    UserDataBootstrapResult result;
    result.paths = resolvePaths(options);

    const QStringList requiredDirectories = {
        result.paths.root,
        result.paths.databaseDirectory,
        result.paths.backupDirectory,
        result.paths.exportDirectory,
        result.paths.recoveryDirectory
    };
    for (const QString& directory : requiredDirectories)
    {
        if (!ensureDirectory(directory, &result))
        {
            return result;
        }
    }

    m_lockFile = std::make_unique<QLockFile>(result.paths.lockFilePath);
    m_lockFile->setStaleLockTime(30000);
    if (!m_lockFile->tryLock(0))
    {
        result.status = UserDataBootstrapStatus::InUse;
        result.message = QStringLiteral("用户数据正在被另一个 QtMusic 实例使用。");
        result.diagnostics.append({QStringLiteral("acquire-lock"),
                                   result.paths.lockFilePath,
                                   QStringLiteral("lock-contended"),
                                   m_lockFile->error() == QLockFile::LockFailedError
                                       ? QStringLiteral("锁已被占用")
                                       : QStringLiteral("无法获取锁")});
        m_lockFile.reset();
        return result;
    }

    if (!removeInterruptedFiles(result.paths.backupDirectory, &result)
        || !removeInterruptedFiles(result.paths.recoveryDirectory, &result))
    {
        m_lockFile.reset();
        return result;
    }

    bool readOnlyRecovery = false;
    const QStringList legacyDatabases = discoverLegacyDatabases(result.paths);
    for (const QString& databasePath : legacyDatabases)
    {
        if (!inspectLegacyDatabase(databasePath, result.paths, &result))
        {
            readOnlyRecovery = true;
        }
    }

    result.status = readOnlyRecovery
        ? UserDataBootstrapStatus::ReadOnlyRecovery
        : UserDataBootstrapStatus::Ready;
    result.message = readOnlyRecovery
        ? QStringLiteral("检测到数据安全风险，QtMusic 将以只读恢复模式启动。")
        : QString();
    return result;
}

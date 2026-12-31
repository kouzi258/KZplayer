#include <QtTest>

#include "user_data/userdatabootstrap.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>

namespace
{
UserDataBootstrapOptions optionsFor(const QTemporaryDir& temporaryDirectory)
{
    UserDataBootstrapOptions options;
    options.applicationDirectory = QDir(temporaryDirectory.path()).filePath(QStringLiteral("app"));
    options.workingDirectory = QDir(temporaryDirectory.path()).filePath(QStringLiteral("working"));
    options.standardDataRoot = QDir(temporaryDirectory.path()).filePath(QStringLiteral("installed-data"));
    QDir().mkpath(options.applicationDirectory);
    QDir().mkpath(options.workingDirectory);
    return options;
}

bool executeSql(const QString& databasePath, const QStringList& statements)
{
    const QString connectionName = QStringLiteral("QtMusicBootstrapTest_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    bool success = true;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(databasePath);
        success = database.open();
        for (const QString& statement : statements)
        {
            if (!success)
            {
                break;
            }
            QSqlQuery query(database);
            success = query.exec(statement);
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return success;
}

int completeSnapshotCount(const QString& backupDirectory)
{
    int count = 0;
    QDirIterator iterator(backupDirectory,
                          QStringList{QStringLiteral("manifest.json")},
                          QDir::Files,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext())
    {
        QFile file(iterator.next());
        if (!file.open(QIODevice::ReadOnly))
        {
            continue;
        }
        const QJsonObject manifest = QJsonDocument::fromJson(file.readAll()).object();
        if (manifest.value(QStringLiteral("mode")).toString()
                == QStringLiteral("consistent_snapshot")
            && manifest.value(QStringLiteral("complete")).toBool())
        {
            ++count;
        }
    }
    return count;
}

int recoveryBundleCount(const QString& recoveryDirectory)
{
    return QDir(recoveryDirectory).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot).size();
}

QString firstSnapshotPath(const QString& backupDirectory)
{
    QDirIterator iterator(backupDirectory,
                          QStringList{QStringLiteral("snapshot.sqlite")},
                          QDir::Files,
                          QDirIterator::Subdirectories);
    return iterator.hasNext() ? iterator.next() : QString();
}

QString sourceBackupKey(const QString& sourcePath)
{
    const QString canonicalPath = QFileInfo(sourcePath).canonicalFilePath();
    const QByteArray digest = QCryptographicHash::hash(
        QDir::cleanPath(canonicalPath).toUtf8(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("%1-%2")
        .arg(QFileInfo(sourcePath).completeBaseName(),
             QString::fromLatin1(digest.left(12)));
}

QString readSingleTextValue(const QString& databasePath, const QString& statement)
{
    const QString connectionName = QStringLiteral("QtMusicBootstrapRead_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    QString result;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        database.setDatabaseName(databasePath);
        if (database.open())
        {
            QSqlQuery query(database);
            if (query.exec(statement) && query.next())
            {
                result = query.value(0).toString();
            }
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return result;
}
}

class UserDataBootstrapTest final : public QObject
{
    Q_OBJECT

private slots:
    void installedModeUsesStandardRoot();
    void workingDirectoryDoesNotChangeDataRoot();
    void commandLineEnablesPortableMode();
    void portableFlagEnablesPortableMode();
    void portableModeIgnoresOtherWorkingDatabases();
    void unavailableDataRootIsFatal();
    void cleansOnlyInterruptedFiles();
    void rejectsConcurrentOwner();
    void deduplicatesApplicationAndWorkingDirectory();
    void snapshotsHealthyDatabaseAndSuppressesDuplicates();
    void snapshotIncludesCommittedWalData();
    void snapshotFailurePreservesSource();
    void damagedDatabaseCreatesRecoveryBundle();
    void recoveryBundlesAreNotAutomaticallyRemoved();
    void retainsFiveCompleteSnapshots();
};

void UserDataBootstrapTest::installedModeUsesStandardRoot()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const UserDataBootstrapOptions options = optionsFor(temporaryDirectory);

    UserDataBootstrap bootstrap;
    const UserDataBootstrapResult result = bootstrap.prepare(options);

    QCOMPARE(result.status, UserDataBootstrapStatus::Ready);
    QCOMPARE(result.paths.root, QDir::cleanPath(options.standardDataRoot));
    QVERIFY(!result.paths.portable);
    const auto playlist = QStringLiteral("playlist_module.db");
    const QStringList candidates{
        QDir(result.paths.databaseDirectory).filePath(playlist),
        QDir(options.applicationDirectory).filePath(playlist),
        QDir(options.workingDirectory).filePath(playlist)
    };
    QCOMPARE(result.paths.legacyDatabaseCandidates(playlist), candidates);
    QCOMPARE(result.paths.databaseDirectory,
             QDir(result.paths.root).filePath(QStringLiteral("database")));
    QCOMPARE(result.paths.backupDirectory,
             QDir(result.paths.root).filePath(QStringLiteral("backups")));
    QCOMPARE(result.paths.exportDirectory,
             QDir(result.paths.root).filePath(QStringLiteral("exports")));
    QCOMPARE(result.paths.recoveryDirectory,
             QDir(result.paths.root).filePath(QStringLiteral("recovery")));
}

void UserDataBootstrapTest::workingDirectoryDoesNotChangeDataRoot()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    UserDataBootstrapOptions firstOptions = optionsFor(temporaryDirectory);
    const QString secondWorkingDirectory = QDir(temporaryDirectory.path())
        .filePath(QStringLiteral("other-working"));
    QVERIFY(QDir().mkpath(secondWorkingDirectory));

    QString firstRoot;
    {
        UserDataBootstrap bootstrap;
        const UserDataBootstrapResult result = bootstrap.prepare(firstOptions);
        QCOMPARE(result.status, UserDataBootstrapStatus::Ready);
        firstRoot = result.paths.root;
    }

    firstOptions.workingDirectory = secondWorkingDirectory;
    UserDataBootstrap bootstrap;
    const UserDataBootstrapResult result = bootstrap.prepare(firstOptions);
    QCOMPARE(result.status, UserDataBootstrapStatus::Ready);
    QCOMPARE(result.paths.root, firstRoot);
}

void UserDataBootstrapTest::commandLineEnablesPortableMode()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    UserDataBootstrapOptions options = optionsFor(temporaryDirectory);
    options.arguments.append(QStringLiteral("--portable"));

    UserDataBootstrap bootstrap;
    const UserDataBootstrapResult result = bootstrap.prepare(options);

    QCOMPARE(result.status, UserDataBootstrapStatus::Ready);
    QVERIFY(result.paths.portable);
    QCOMPARE(result.paths.legacyDirectories, QStringList{options.applicationDirectory});
    QCOMPARE(result.paths.root,
             QDir(options.applicationDirectory).filePath(QStringLiteral("data")));
}

void UserDataBootstrapTest::portableFlagEnablesPortableMode()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const UserDataBootstrapOptions options = optionsFor(temporaryDirectory);
    QFile flag(QDir(options.applicationDirectory).filePath(QStringLiteral("portable.flag")));
    QVERIFY(flag.open(QIODevice::WriteOnly));
    flag.close();

    UserDataBootstrap bootstrap;
    const UserDataBootstrapResult result = bootstrap.prepare(options);

    QCOMPARE(result.status, UserDataBootstrapStatus::Ready);
    QVERIFY(result.paths.portable);
    QCOMPARE(result.paths.root,
             QDir(options.applicationDirectory).filePath(QStringLiteral("data")));
}

void UserDataBootstrapTest::unavailableDataRootIsFatal()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    UserDataBootstrapOptions options = optionsFor(temporaryDirectory);
    options.standardDataRoot = QDir(temporaryDirectory.path())
        .filePath(QStringLiteral("not-a-directory"));
    QFile blocker(options.standardDataRoot);
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.close();

    UserDataBootstrap bootstrap;
    const UserDataBootstrapResult result = bootstrap.prepare(options);

    QCOMPARE(result.status, UserDataBootstrapStatus::Fatal);
    QVERIFY(!result.diagnostics.isEmpty());
}

void UserDataBootstrapTest::cleansOnlyInterruptedFiles()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const UserDataBootstrapOptions options = optionsFor(temporaryDirectory);
    const QString nested = QDir(options.standardDataRoot)
        .filePath(QStringLiteral("backups/nested"));
    QVERIFY(QDir().mkpath(nested));

    const QString interruptedPath = QDir(nested).filePath(QStringLiteral("snapshot.sqlite.part"));
    const QString retainedPath = QDir(nested).filePath(QStringLiteral("notes.txt"));
    QFile interrupted(interruptedPath);
    QVERIFY(interrupted.open(QIODevice::WriteOnly));
    interrupted.close();
    QFile retained(retainedPath);
    QVERIFY(retained.open(QIODevice::WriteOnly));
    retained.close();

    UserDataBootstrap bootstrap;
    const UserDataBootstrapResult result = bootstrap.prepare(options);

    QCOMPARE(result.status, UserDataBootstrapStatus::Ready);
    QVERIFY(!QFileInfo::exists(interruptedPath));
    QVERIFY(QFileInfo::exists(retainedPath));
}

void UserDataBootstrapTest::rejectsConcurrentOwner()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const UserDataBootstrapOptions options = optionsFor(temporaryDirectory);

    UserDataBootstrap first;
    QCOMPARE(first.prepare(options).status, UserDataBootstrapStatus::Ready);

    UserDataBootstrap second;
    QCOMPARE(second.prepare(options).status, UserDataBootstrapStatus::InUse);
}

void UserDataBootstrapTest::portableModeIgnoresOtherWorkingDatabases()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    auto options = optionsFor(temporary);
    options.arguments << QStringLiteral("--portable");
    const auto name = QStringLiteral("QtMusic.db");
    const auto local = QDir(options.applicationDirectory).filePath(name);
    QVERIFY(executeSql(local, {QStringLiteral("CREATE TABLE local(id INTEGER)")}));
    QFile other(QDir(options.workingDirectory).filePath(name));
    QVERIFY(other.open(QIODevice::WriteOnly));
    QVERIFY(other.write("unrelated database") > 0);
    other.close();

    UserDataBootstrap bootstrap;
    const auto result = bootstrap.prepare(options);
    QCOMPARE(result.status, UserDataBootstrapStatus::Ready);
    QCOMPARE(completeSnapshotCount(result.paths.backupDirectory), 1);
    QCOMPARE(recoveryBundleCount(result.paths.recoveryDirectory), 0);
    const QStringList allowed{QDir(result.paths.databaseDirectory).filePath(name), local};
    QCOMPARE(result.paths.legacyDatabaseCandidates(name), allowed);
}

void UserDataBootstrapTest::deduplicatesApplicationAndWorkingDirectory()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    UserDataBootstrapOptions options = optionsFor(temporaryDirectory);
    options.workingDirectory = options.applicationDirectory;
    const QString databasePath = QDir(options.applicationDirectory)
        .filePath(QStringLiteral("QtMusic.db"));
    QVERIFY(executeSql(databasePath,
                       {QStringLiteral("CREATE TABLE sample(id INTEGER PRIMARY KEY)")}));

    UserDataBootstrap bootstrap;
    const UserDataBootstrapResult result = bootstrap.prepare(options);

    QCOMPARE(result.status, UserDataBootstrapStatus::Ready);
    QCOMPARE(completeSnapshotCount(result.paths.backupDirectory), 1);
}

void UserDataBootstrapTest::snapshotsHealthyDatabaseAndSuppressesDuplicates()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const UserDataBootstrapOptions options = optionsFor(temporaryDirectory);
    const QString databasePath = QDir(options.applicationDirectory)
        .filePath(QStringLiteral("QtMusic.db"));
    QVERIFY(executeSql(databasePath,
                       {QStringLiteral("CREATE TABLE music(id INTEGER PRIMARY KEY, title TEXT)"),
                        QStringLiteral("INSERT INTO music(title) VALUES ('first')")}));

    {
        UserDataBootstrap bootstrap;
        QCOMPARE(bootstrap.prepare(options).status, UserDataBootstrapStatus::Ready);
    }
    const QString backupDirectory = QDir(options.standardDataRoot)
        .filePath(QStringLiteral("backups"));
    QCOMPARE(completeSnapshotCount(backupDirectory), 1);

    QDirIterator manifests(backupDirectory,
                           QStringList{QStringLiteral("manifest.json")},
                           QDir::Files,
                           QDirIterator::Subdirectories);
    QVERIFY(manifests.hasNext());
    QFile manifestFile(manifests.next());
    QVERIFY(manifestFile.open(QIODevice::ReadOnly));
    const QJsonObject manifest = QJsonDocument::fromJson(manifestFile.readAll()).object();
    QCOMPARE(manifest.value(QStringLiteral("schemaVersion")).toInt(), 1);
    QCOMPARE(manifest.value(QStringLiteral("mode")).toString(),
             QStringLiteral("consistent_snapshot"));
    QCOMPARE(manifest.value(QStringLiteral("quickCheckResult")).toString(),
             QStringLiteral("ok"));
    QVERIFY(manifest.contains(QStringLiteral("sourcePath")));
    QVERIFY(manifest.contains(QStringLiteral("sourceCanonicalPath")));
    QVERIFY(manifest.contains(QStringLiteral("sourceFileSize")));
    QVERIFY(manifest.contains(QStringLiteral("sourceLastModifiedUtc")));
    const QJsonArray files = manifest.value(QStringLiteral("files")).toArray();
    QCOMPARE(files.size(), 1);
    QCOMPARE(files.first().toObject().value(QStringLiteral("sha256")).toString().size(), 64);

    {
        UserDataBootstrap bootstrap;
        QCOMPARE(bootstrap.prepare(options).status, UserDataBootstrapStatus::Ready);
    }
    QCOMPARE(completeSnapshotCount(backupDirectory), 1);
}

void UserDataBootstrapTest::snapshotIncludesCommittedWalData()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const UserDataBootstrapOptions options = optionsFor(temporaryDirectory);
    const QString databasePath = QDir(options.applicationDirectory)
        .filePath(QStringLiteral("QtMusic.db"));
    const QString connectionName = QStringLiteral("QtMusicBootstrapWalWriter");
    {
        QSqlDatabase writer = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        writer.setDatabaseName(databasePath);
        QVERIFY(writer.open());
        QSqlQuery query(writer);
        QVERIFY(query.exec(QStringLiteral("PRAGMA journal_mode=WAL")));
        QVERIFY(query.exec(QStringLiteral("PRAGMA wal_autocheckpoint=0")));
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE pending(value TEXT)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO pending(value) VALUES ('from-wal')")));
        QVERIFY(QFileInfo::exists(databasePath + QStringLiteral("-wal")));

        UserDataBootstrap bootstrap;
        const UserDataBootstrapResult result = bootstrap.prepare(options);
        QCOMPARE(result.status, UserDataBootstrapStatus::Ready);
        const QString snapshotPath = firstSnapshotPath(result.paths.backupDirectory);
        QVERIFY(!snapshotPath.isEmpty());
        QCOMPARE(readSingleTextValue(snapshotPath,
                                     QStringLiteral("SELECT value FROM pending LIMIT 1")),
                 QStringLiteral("from-wal"));
        writer.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
}

void UserDataBootstrapTest::snapshotFailurePreservesSource()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const UserDataBootstrapOptions options = optionsFor(temporaryDirectory);
    const QString databasePath = QDir(options.applicationDirectory)
        .filePath(QStringLiteral("favorites.db"));
    QVERIFY(executeSql(databasePath,
                       {QStringLiteral("CREATE TABLE favorite(id INTEGER PRIMARY KEY)")}));
    QFile source(databasePath);
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QByteArray sourceBytes = source.readAll();
    source.close();

    const QString backupRoot = QDir(options.standardDataRoot)
        .filePath(QStringLiteral("backups"));
    QVERIFY(QDir().mkpath(backupRoot));
    QFile blocker(QDir(backupRoot).filePath(sourceBackupKey(databasePath)));
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.close();

    UserDataBootstrap bootstrap;
    const UserDataBootstrapResult result = bootstrap.prepare(options);

    QCOMPARE(result.status, UserDataBootstrapStatus::ReadOnlyRecovery);
    QFile unchanged(databasePath);
    QVERIFY(unchanged.open(QIODevice::ReadOnly));
    QCOMPARE(unchanged.readAll(), sourceBytes);
}

void UserDataBootstrapTest::damagedDatabaseCreatesRecoveryBundle()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const UserDataBootstrapOptions options = optionsFor(temporaryDirectory);
    QFile damaged(QDir(options.workingDirectory).filePath(QStringLiteral("favorites.db")));
    QVERIFY(damaged.open(QIODevice::WriteOnly));
    QVERIFY(damaged.write("not a sqlite database") > 0);
    damaged.close();

    UserDataBootstrap bootstrap;
    const UserDataBootstrapResult result = bootstrap.prepare(options);

    QCOMPARE(result.status, UserDataBootstrapStatus::ReadOnlyRecovery);
    QCOMPARE(recoveryBundleCount(result.paths.recoveryDirectory), 1);
    QVERIFY(!result.diagnostics.isEmpty());
}

void UserDataBootstrapTest::recoveryBundlesAreNotAutomaticallyRemoved()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const UserDataBootstrapOptions options = optionsFor(temporaryDirectory);
    QFile damaged(QDir(options.applicationDirectory).filePath(QStringLiteral("QtMusic.db")));
    QVERIFY(damaged.open(QIODevice::WriteOnly));
    QVERIFY(damaged.write("invalid sqlite payload") > 0);
    damaged.close();

    QString recoveryDirectory;
    {
        UserDataBootstrap bootstrap;
        const UserDataBootstrapResult result = bootstrap.prepare(options);
        QCOMPARE(result.status, UserDataBootstrapStatus::ReadOnlyRecovery);
        recoveryDirectory = result.paths.recoveryDirectory;
    }
    QCOMPARE(recoveryBundleCount(recoveryDirectory), 1);

    {
        UserDataBootstrap bootstrap;
        QCOMPARE(bootstrap.prepare(options).status,
                 UserDataBootstrapStatus::ReadOnlyRecovery);
    }
    QCOMPARE(recoveryBundleCount(recoveryDirectory), 2);
}

void UserDataBootstrapTest::retainsFiveCompleteSnapshots()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const UserDataBootstrapOptions options = optionsFor(temporaryDirectory);
    const QString databasePath = QDir(options.applicationDirectory)
        .filePath(QStringLiteral("playlist_module.db"));
    QVERIFY(executeSql(databasePath,
                       {QStringLiteral("CREATE TABLE entries(id INTEGER PRIMARY KEY, value TEXT)")}));

    for (int index = 0; index < 6; ++index)
    {
        const QString payload(
            8192 + index, QLatin1Char(static_cast<char>('a' + index)));
        const QString statement = QStringLiteral("INSERT INTO entries(value) VALUES ('%1')")
            .arg(payload);
        QVERIFY(executeSql(databasePath, {statement}));
        {
            UserDataBootstrap bootstrap;
            QCOMPARE(bootstrap.prepare(options).status, UserDataBootstrapStatus::Ready);
        }
        QTest::qWait(2);
    }

    const QString backupDirectory = QDir(options.standardDataRoot)
        .filePath(QStringLiteral("backups"));
    QCOMPARE(completeSnapshotCount(backupDirectory), 5);
}

QTEST_GUILESS_MAIN(UserDataBootstrapTest)

#include "tst_userdatabootstrap.moc"

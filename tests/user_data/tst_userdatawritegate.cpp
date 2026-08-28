#include <QtTest>

#include "playlist_module/playliststore.h"
#include "user_data/userdataruntimecontext.h"

#include <QDir>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QUuid>

namespace
{
bool createEmptyDatabase(const QString& path)
{
    const QString connectionName = QStringLiteral("QtMusicWriteGateTest_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    bool opened = false;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(path);
        opened = database.open();
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return opened;
}
}

class UserDataWriteGateTest final : public QObject
{
    Q_OBJECT

private slots:
    void playlistMutationsAreRejectedInRecoveryMode();
};

void UserDataWriteGateTest::playlistMutationsAreRejectedInRecoveryMode()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString databasePath = QDir(temporaryDirectory.path())
        .filePath(QStringLiteral("playlist_module.db"));
    QVERIFY(createEmptyDatabase(databasePath));

    UserDataRuntimeContext::install({}, UserDataAccessMode::ReadOnlyRecovery);
    PlaylistStore store(QStringLiteral("QtMusicWriteGatePlaylist"));
    QVERIFY(store.open(databasePath));
    QVERIFY(!store.createPlaylist(QStringLiteral("blocked")));
    QCOMPARE(store.lastError(), QStringLiteral("数据库处于只读恢复模式"));
}

QTEST_GUILESS_MAIN(UserDataWriteGateTest)

#include "tst_userdatawritegate.moc"

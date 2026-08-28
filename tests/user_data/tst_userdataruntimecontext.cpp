#include <QtTest>

#include "user_data/userdataruntimecontext.h"

class UserDataRuntimeContextTest final : public QObject
{
    Q_OBJECT

private slots:
    void readWriteModeAllowsWrites();
    void recoveryModeRejectsWrites();
    void pathsRoundTrip();
};

void UserDataRuntimeContextTest::readWriteModeAllowsWrites()
{
    UserDataRuntimeContext::install({}, UserDataAccessMode::ReadWrite);

    QString errorMessage = QStringLiteral("stale");
    QVERIFY(UserDataRuntimeContext::canWrite(&errorMessage));
    QVERIFY(errorMessage.isEmpty());
}

void UserDataRuntimeContextTest::recoveryModeRejectsWrites()
{
    UserDataRuntimeContext::install({}, UserDataAccessMode::ReadOnlyRecovery);

    QString errorMessage;
    QVERIFY(!UserDataRuntimeContext::canWrite(&errorMessage));
    QCOMPARE(errorMessage, QStringLiteral("数据库处于只读恢复模式"));
}

void UserDataRuntimeContextTest::pathsRoundTrip()
{
    UserDataPaths paths;
    paths.root = QStringLiteral("C:/data/root");
    paths.databaseDirectory = QStringLiteral("C:/data/root/database");
    paths.backupDirectory = QStringLiteral("C:/data/root/backups");
    paths.exportDirectory = QStringLiteral("C:/data/root/exports");
    paths.recoveryDirectory = QStringLiteral("C:/data/root/recovery");
    paths.lockFilePath = QStringLiteral("C:/data/root/bootstrap.lock");
    paths.portable = true;

    UserDataRuntimeContext::install(paths, UserDataAccessMode::ReadWrite);
    const UserDataPaths actual = UserDataRuntimeContext::paths();

    QCOMPARE(actual.root, paths.root);
    QCOMPARE(actual.databaseDirectory, paths.databaseDirectory);
    QCOMPARE(actual.backupDirectory, paths.backupDirectory);
    QCOMPARE(actual.exportDirectory, paths.exportDirectory);
    QCOMPARE(actual.recoveryDirectory, paths.recoveryDirectory);
    QCOMPARE(actual.lockFilePath, paths.lockFilePath);
    QCOMPARE(actual.portable, paths.portable);
}

QTEST_GUILESS_MAIN(UserDataRuntimeContextTest)

#include "tst_userdataruntimecontext.moc"

#include <QtTest>

#include "task_core/usertaskstore.h"

#include <QDir>
#include <QTemporaryDir>

class UserTaskCoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void recoversInterruptedTask();
    void dispatchesByPriority();
};

void UserTaskCoreTest::recoversInterruptedTask()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    UserTaskStore store;
    QString error;
    QVERIFY2(store.open(QDir(directory.path()).filePath(QStringLiteral("tasks.db")), &error),
             qPrintable(error));

    UserTaskSnapshot task;
    task.taskId = QStringLiteral("recover-me");
    task.kind = UserTaskKind::ManagedImport;
    task.state = UserTaskState::Running;
    task.attemptCount = 1;
    task.maxAttempts = 3;
    task.createdAt = QStringLiteral("2026-01-01T00:00:00.000Z");
    task.updatedAt = task.createdAt;
    QVERIFY2(store.insert(task, &error), qPrintable(error));
    QVERIFY2(store.recoverInterrupted(&error), qPrintable(error));
    QCOMPARE(store.task(task.taskId).state, UserTaskState::Queued);
}

void UserTaskCoreTest::dispatchesByPriority()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    UserTaskStore store;
    QString error;
    QVERIFY2(store.open(QDir(directory.path()).filePath(QStringLiteral("tasks.db")), &error),
             qPrintable(error));

    UserTaskSnapshot low;
    low.taskId = QStringLiteral("low");
    low.priority = 1;
    low.createdAt = QStringLiteral("2026-01-01T00:00:00.000Z");
    low.updatedAt = low.createdAt;
    QVERIFY(store.insert(low, &error));

    UserTaskSnapshot high = low;
    high.taskId = QStringLiteral("high");
    high.priority = 99;
    QVERIFY(store.insert(high, &error));
    QCOMPARE(store.nextQueued().taskId, QStringLiteral("high"));
}

QTEST_GUILESS_MAIN(UserTaskCoreTest)
#include "tst_usertaskcore.moc"

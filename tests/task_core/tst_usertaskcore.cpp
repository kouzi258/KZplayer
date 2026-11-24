#include <QtTest>

#include "task_core/usertaskstore.h"
#include "task_core/usertaskexecutor.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>

class UserTaskCoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void recoversInterruptedTask();
    void dispatchesByPriority();
    void importingSameFileTwiceDoesNotDuplicate();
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

void UserTaskCoreTest::importingSameFileTwiceDoesNotDuplicate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString sourceDirectory = QDir(directory.path()).filePath(QStringLiteral("source"));
    const QString destinationDirectory = QDir(directory.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(sourceDirectory));
    QVERIFY(QDir().mkpath(destinationDirectory));
    const QString source = QDir(sourceDirectory).filePath(QStringLiteral("track.flac"));
    QFile sourceFile(source);
    QVERIFY(sourceFile.open(QIODevice::WriteOnly));
    QCOMPARE(sourceFile.write("same music"), qint64(10));
    sourceFile.close();

    const QString taskDb = QDir(directory.path()).filePath(QStringLiteral("tasks.db"));
    UserTaskStore store;
    QString error;
    QVERIFY2(store.open(taskDb, &error), qPrintable(error));
    for (int index = 0; index < 2; ++index)
    {
        UserTaskSnapshot task;
        task.taskId = QStringLiteral("import-%1").arg(index);
        task.kind = UserTaskKind::ManagedImport;
        task.createdAt = QStringLiteral("2026-01-01T00:00:00.000Z");
        task.updatedAt = task.createdAt;
        task.payload.insert(QStringLiteral("sourcePaths"), QJsonArray{source});
        task.payload.insert(QStringLiteral("destinationDirectory"), destinationDirectory);
        QVERIFY2(store.insert(task, &error), qPrintable(error));
        const UserTaskExecutionResult result = UserTaskExecutor::execute(
            task, nullptr, taskDb, [] { return false; },
            [](int, int, const QJsonObject&) {});
        QVERIFY2(result.succeeded, qPrintable(result.error));
    }
    QCOMPARE(QDir(destinationDirectory).entryList(QDir::Files).size(), 1);

    // Importing a file already in the managed folder must also reuse it.
    UserTaskSnapshot task;
    task.taskId = QStringLiteral("import-in-place");
    task.kind = UserTaskKind::ManagedImport;
    task.createdAt = QStringLiteral("2026-01-01T00:00:00.000Z");
    task.updatedAt = task.createdAt;
    task.payload.insert(QStringLiteral("sourcePaths"),
                        QJsonArray{QDir(destinationDirectory).filePath(QStringLiteral("track.flac"))});
    task.payload.insert(QStringLiteral("destinationDirectory"), destinationDirectory);
    QVERIFY2(store.insert(task, &error), qPrintable(error));
    const UserTaskExecutionResult result = UserTaskExecutor::execute(
        task, nullptr, taskDb, [] { return false; },
        [](int, int, const QJsonObject&) {});
    QVERIFY2(result.succeeded, qPrintable(result.error));
    QCOMPARE(QDir(destinationDirectory).entryList(QDir::Files).size(), 1);

    const QString otherDirectory = QDir(directory.path()).filePath(QStringLiteral("other"));
    QVERIFY(QDir().mkpath(otherDirectory));
    const QString otherSource = QDir(otherDirectory).filePath(QStringLiteral("track.flac"));
    QFile otherFile(otherSource);
    QVERIFY(otherFile.open(QIODevice::WriteOnly));
    QCOMPARE(otherFile.write("other song"), qint64(10));
    otherFile.close();
    task.taskId = QStringLiteral("import-different-content");
    task.payload.insert(QStringLiteral("sourcePaths"), QJsonArray{otherSource});
    QVERIFY2(store.insert(task, &error), qPrintable(error));
    const UserTaskExecutionResult differentResult = UserTaskExecutor::execute(
        task, nullptr, taskDb, [] { return false; },
        [](int, int, const QJsonObject&) {});
    QVERIFY2(differentResult.succeeded, qPrintable(differentResult.error));
    QCOMPARE(QDir(destinationDirectory).entryList(QDir::Files).size(), 2);
}

QTEST_GUILESS_MAIN(UserTaskCoreTest)
#include "tst_usertaskcore.moc"

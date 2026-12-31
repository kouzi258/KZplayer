#include <QtTest>

#include "task_core/usertaskstore.h"
#include "task_core/usertaskruntime.h"
#include "task_core/usertaskexecutor.h"
#include "library_core/librarycore.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QSqlQuery>
#include <QScopeGuard>
#include <QTemporaryDir>

class UserTaskCoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void recoversInterruptedTask();
    void transferControlsAndRecovery();
    void dispatchesByPriority();
    void importingSameFileTwiceDoesNotDuplicate();
    void cancelOnDispatchDoesNotCopy();
    void canCancelWhileAFileIsBeingCopied();
    void batchImportCheckpointsAreMonotonic();
    void staleProgressIsRejected();
    void resumesReservedNamesAfterInterruption();
    void localRescanLeavesServerCatalogAlone();
};

void UserTaskCoreTest::localRescanLeavesServerCatalogAlone()
{
    QTemporaryDir temp;
    const auto music = temp.filePath("Music");
    QVERIFY(QDir().mkpath(music));
    LibraryOpenOptions options;
    options.databasePath = temp.filePath("catalog.db");
    options.roots = {{QStringLiteral("local"), music}};
    LibraryCore library;
    QVERIFY(library.open(options).isReady());

    RemoteCatalogEntry track;
    track.mediaId = "one";
    track.versionTag = "v1";
    track.title = "Online";
    track.streamUrl = QUrl("https://example.test/one");
    auto removed = track;
    removed.mediaId = "two";
    removed.streamUrl = QUrl("https://example.test/two");
    RemoteCatalogSnapshot remote;
    remote.serverId = "fixture";
    remote.protocolVersion = 1;
    remote.revision = 1;
    remote.entries = {track, removed};
    QVERIFY(library.applyRemoteSnapshot(remote));
    remote.revision = 2;
    remote.entries = {track};
    QVERIFY(library.applyRemoteSnapshot(remote));
    QCOMPARE(library.tracks(LibraryView::Remote).size(), 1);
    QVERIFY(library.tracks(LibraryView::Remote).constFirst().available);

    UserTaskRuntime tasks(&library);
    QVERIFY(tasks.open(temp.filePath("tasks.db")));
    const auto id = tasks.submitLibraryReconcile();
    QTRY_COMPARE(tasks.taskSnapshot(id).state, UserTaskState::Succeeded);
    const auto online = library.tracks(LibraryView::Remote);
    QCOMPARE(online.size(), 1);
    QVERIFY(online.constFirst().available);
    QCOMPARE(tasks.taskSnapshot(id).progressTotal, 1);
    QCOMPARE(library.remoteCatalogRevision(remote.serverId), 2);
    const auto roots = library.roots();
    QCOMPARE(roots.size(), 2);
    for (const auto& root : roots) {
        if (root.kind != LibraryRootKind::Remote) continue;
        QVERIFY(!library.reconcileRoot(root.rootId).succeeded());
        QVERIFY(library.tracks(LibraryView::Remote).constFirst().available);
    }
}

void UserTaskCoreTest::transferControlsAndRecovery()
{
    QTemporaryDir directory;
    const auto db = directory.filePath("queue.db");
    QString first, second, third;
    {
        UserTaskRuntime tasks(nullptr);
        QVERIFY(tasks.open(db));
        tasks.setExportLimit(2);
        first = tasks.submitCacheExport({{"mediaId","A"}});
        second = tasks.submitCacheExport({{"mediaId","B"}});
        third = tasks.submitCacheExport({{"mediaId","C"}});
        QTRY_COMPARE(tasks.taskSnapshot(second).state, UserTaskState::Running);
        QCOMPARE(tasks.taskSnapshot(third).state, UserTaskState::Queued);
        QVERIFY(tasks.updateExternalProgress(first, 3, 9));
        QSignalSpy stop(&tasks, &UserTaskRuntime::externalCancellationRequested);
        QVERIFY(tasks.controlExport(first,"pause"));
        QCOMPARE(stop.size(), 1);
        QCOMPARE(stop.first().first().toString(), first);
        QVERIFY(!tasks.completeExternalTask(first, true, {}, {}));
        QTRY_COMPARE(tasks.taskSnapshot(third).state, UserTaskState::Running);
        QCOMPARE(tasks.taskSnapshot(second).state, UserTaskState::Running);
        QVERIFY(tasks.completeExternalTask(second, true, {}, {}));
        QVERIFY(!tasks.controlExport(second,"cancel"));
        for (int i=0;i<3;++i)
        {
            QTRY_COMPARE(tasks.taskSnapshot(third).state, UserTaskState::Running);
            QVERIFY(tasks.completeExternalTask(third,false,{},"disconnected"));
        }
        QCOMPARE(tasks.taskSnapshot(third).state, UserTaskState::Failed);
    }
    UserTaskRuntime restored(nullptr);
    QVERIFY(restored.open(db));
    QCOMPARE(restored.exports().size(),3);
    QCOMPARE(restored.taskSnapshot(first).state,UserTaskState::Paused);
    QCOMPARE(restored.taskSnapshot(first).progressCurrent,3);
    QVERIFY(!restored.controlExport(second,"retry"));
    QVERIFY(restored.controlExport(second,"clear"));
    QVERIFY(restored.controlExport(third,"retry"));
    QVERIFY(restored.controlExport(first,"resume"));
    QTRY_COMPARE(restored.taskSnapshot(first).state,UserTaskState::Running);
    QCOMPARE(restored.taskSnapshot(first).attemptCount,1);
    QTRY_COMPARE(restored.taskSnapshot(third).state,UserTaskState::Running);
    QVERIFY(restored.controlExport(third,"cancel"));
    QVERIFY(!restored.updateExternalProgress(third,1,2));
    QCOMPARE(restored.taskSnapshot(third).state,UserTaskState::Cancelled);
}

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
        task.state = UserTaskState::Running;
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
    task.state = UserTaskState::Running;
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
    const QByteArray timed = "[0,700](0,700,0)Day";
    QFile yrc(QDir(otherDirectory).filePath("track.yrc"));
    QVERIFY(yrc.open(QIODevice::WriteOnly));
    QCOMPARE(yrc.write(timed), timed.size());
    yrc.close();
    task.taskId = QStringLiteral("import-different-content");
    task.payload.insert(QStringLiteral("sourcePaths"), QJsonArray{otherSource});
    QVERIFY2(store.insert(task, &error), qPrintable(error));
    const UserTaskExecutionResult differentResult = UserTaskExecutor::execute(
        task, nullptr, taskDb, [] { return false; },
        [](int, int, const QJsonObject&) {});
    QVERIFY2(differentResult.succeeded, qPrintable(differentResult.error));
    const auto tracks = QDir(destinationDirectory).entryInfoList({"track_*.flac"}, QDir::Files);
    QCOMPARE(tracks.size(), 1);
    QFile timedCopy(tracks.first().absoluteDir().filePath(tracks.first().completeBaseName() + ".yrc"));
    QVERIFY(timedCopy.open(QIODevice::ReadOnly));
    QCOMPARE(timedCopy.readAll(), timed);
    QCOMPARE(QDir(destinationDirectory).entryList(QDir::Files).size(), 3);
}

void UserTaskCoreTest::canCancelWhileAFileIsBeingCopied()
{
    QTemporaryDir dir;
    const auto db = dir.filePath("tasks.db");
    const auto target = dir.filePath("music");
    const auto output = QDir(target).filePath("long.wav");
    const auto stage = QDir(target).filePath(".qtmusic-staging/large/long.wav.part");
    QFile source(dir.filePath("long.wav"));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QVERIFY(source.resize(3 * 1024 * 1024));
    QVERIFY(source.seek(source.size()));
    QCOMPARE(source.write("tail"), 4);
    source.close();
    UserTaskStore store;
    QVERIFY(store.open(db));
    UserTaskSnapshot task;
    task.taskId = "large";
    task.kind = UserTaskKind::ManagedImport;
    task.state = UserTaskState::Running;
    task.createdAt = task.updatedAt = "2026-12-01";
    task.payload = {{"sourcePaths", QJsonArray{source.fileName()}}, {"destinationDirectory", target}};
    QVERIFY(store.insert(task));
    bool stop = false;
    const auto cancelMidCopy = [&] {
        const QFileInfo partial(stage);
        if (partial.isFile() && partial.size() < source.size()) stop = true;
        return stop;
    };
    const auto progress = [](int, int, const QJsonObject&) {};
    const auto first = UserTaskExecutor::execute(task, nullptr, db, cancelMidCopy, progress);
    QVERIFY(first.cancelled);
    QVERIFY(!QFileInfo::exists(output));
    QVERIFY(!QFileInfo::exists(stage));
    const auto retry = UserTaskExecutor::execute(
        store.task(task.taskId), nullptr, db, [] { return false; }, progress);
    QVERIFY2(retry.succeeded, qPrintable(retry.error));
    QFile copied(output);
    QCOMPARE(copied.size(), source.size());
    QVERIFY(copied.open(QIODevice::ReadOnly));
    QVERIFY(copied.seek(3 * 1024 * 1024));
    QCOMPARE(copied.readAll(), QByteArray("tail"));
}

void UserTaskCoreTest::cancelOnDispatchDoesNotCopy()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile file(dir.filePath("cancel.flac"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("audio"), 5);
    file.close();

    UserTaskRuntime runtime(nullptr);
    QVERIFY(runtime.open(dir.filePath("tasks.db")));
    const auto first = runtime.submitManagedImport({file.fileName()}, dir.filePath("canceled"), -1);
    connect(&runtime, &UserTaskRuntime::taskChanged, this, [&](const UserTaskSnapshot& task) {
        if (task.taskId == first && task.state == UserTaskState::Running)
            QVERIFY(runtime.cancel(first));
    });
    const auto second = runtime.submitManagedImport({file.fileName()}, dir.filePath("next"), -1);
    QTRY_COMPARE_WITH_TIMEOUT(runtime.taskSnapshot(second).state, UserTaskState::Succeeded, 10000);
    QCOMPARE(runtime.taskSnapshot(first).state, UserTaskState::Cancelled);
    QVERIFY(QFile::exists(dir.filePath("next/cancel.flac")));
    QVERIFY(!QFile::exists(dir.filePath("canceled/cancel.flac")));
}

void UserTaskCoreTest::batchImportCheckpointsAreMonotonic()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto dbPath = dir.filePath("tasks.db");
    const auto source = dir.filePath("source");
    const auto target = dir.filePath("music");
    QVERIFY(QDir().mkpath(source));
    constexpr int count = 96;
    for (int i = 0; i < count; ++i) {
        QFile file(QDir(source).filePath(QString::number(i) + ".flac"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("x"), 1);
    }

    UserTaskRuntime runtime(nullptr);
    QVERIFY(runtime.open(dbPath));
    const auto connection = QStringLiteral("import-progress-audit");
    const auto closeAudit = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(dbPath);
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("CREATE TABLE logged(n INTEGER, bytes INTEGER)"));
        QVERIFY(q.exec("CREATE TRIGGER observe AFTER UPDATE OF checkpoint_json ON user_tasks "
                       "BEGIN INSERT INTO logged VALUES(new.progress_current,length(new.checkpoint_json)); END"));
        const auto id = runtime.submitManagedImport({source}, target, 1);
        QVERIFY(!id.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(runtime.taskSnapshot(id).state, UserTaskState::Succeeded, 30000);
        auto task = runtime.taskSnapshot(id);
        QCOMPARE(task.progressCurrent, count);
        QCOMPARE(task.progressTotal, count);
        QCOMPARE(task.checkpoint.value("completed").toArray().size(), count);
        QCOMPARE(task.result.value("importedPaths").toArray().size(), count);
        QVERIFY(q.exec("SELECT n, bytes FROM logged ORDER BY rowid"));
        int writes = 0, regressions = 0, previous = -1;
        qint64 bytes = 0;
        while (q.next()) {
            const int n = q.value(0).toInt();
            if (n < previous) ++regressions;
            previous = n;
            bytes += q.value(1).toLongLong();
            ++writes;
        }
        qInfo() << "import files" << count << "writes" << writes
                << "checkpoint chars" << bytes << "regressions" << regressions;
        QCOMPARE(regressions, 0);
        QVERIFY(writes < count / 2);
    }
}

void UserTaskCoreTest::staleProgressIsRejected()
{
    QTemporaryDir dir;
    UserTaskStore store;
    QVERIFY(store.open(dir.filePath("tasks.db")));
    UserTaskSnapshot task;
    task.taskId = "test-progress";
    task.kind = UserTaskKind::ManagedImport;
    task.state = UserTaskState::Running;
    task.createdAt = task.updatedAt = "2026-12-01";
    QVERIFY(store.insert(task));
    QVERIFY(store.updateProgress(task.taskId, 3, 7, {{"files", 3}}));
    QVERIFY(store.requestCancel(task.taskId));
    QVERIFY(!store.updateProgress(task.taskId, 5, 7, {{"files", 5}}));
    QCOMPARE(store.task(task.taskId).progressCurrent, 3);
}

void UserTaskCoreTest::resumesReservedNamesAfterInterruption()
{
    QTemporaryDir dir;
    const auto dbPath = dir.filePath("tasks.db");
    const auto source = dir.filePath("source");
    const auto target = dir.filePath("library");
    for (const auto& sub : {QStringLiteral("a"), QStringLiteral("b")}) {
        QDir folder(QDir(source).filePath(sub));
        QVERIFY(QDir().mkpath(folder.path()));
        for (const auto& name : {"same.OPUS", "same.yrc"}) {
            QFile file(folder.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(sub.toUtf8()), 1);
        }
    }
    UserTaskStore store;
    QVERIFY(store.open(dbPath));
    UserTaskSnapshot task;
    task.taskId = "restart-import";
    task.kind = UserTaskKind::ManagedImport;
    task.state = UserTaskState::Running;
    task.createdAt = task.updatedAt = "2026-12-01";
    task.payload = {{"sourcePaths", QJsonArray{source}}, {"destinationDirectory", target}};
    QVERIFY(store.insert(task));

    // Interrupt before the worker has saved its first batch of completions.
    const auto partial = UserTaskExecutor::execute(
        task, nullptr, dbPath, [&] { return QFileInfo::exists(QDir(target).filePath("same.yrc")); },
        [](int, int, const QJsonObject&) {});
    QVERIFY(partial.cancelled);
    const auto saved = store.task(task.taskId);
    QCOMPARE(saved.checkpoint.value("reservations").toObject().size(), 2);
    QCOMPARE(saved.checkpoint.value("completed").toArray().size(), 0);

    const auto result = UserTaskExecutor::execute(
        saved, nullptr, dbPath, [] { return false; }, [](int, int, const QJsonObject&) {});
    QVERIFY2(result.succeeded, qPrintable(result.error));
    QCOMPARE(result.result.value("errorCount").toInt(), 0);
    QCOMPARE(QDir(target).entryList(QDir::Files).size(), 4);
    const auto paths = result.result.value("importedPaths").toArray();
    QCOMPARE(paths.size(), 2);
    for (int i = 0; i < paths.size(); ++i) {
        QFile audio(paths.at(i).toString());
        const QFileInfo info(audio);
        QFile lyric(info.dir().filePath(info.completeBaseName() + ".yrc"));
        QVERIFY(audio.open(QIODevice::ReadOnly));
        QVERIFY(lyric.open(QIODevice::ReadOnly));
        const QByteArray expected = i == 0 ? "a" : "b";
        QCOMPARE(audio.readAll(), expected);
        QCOMPARE(lyric.readAll(), expected);
    }
}

QTEST_GUILESS_MAIN(UserTaskCoreTest)
#include "tst_usertaskcore.moc"

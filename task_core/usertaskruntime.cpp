#include "usertaskruntime.h"

#include "task_core/usertaskexecutor.h"

#include <QDateTime>
#include <QJsonArray>
#include <QMetaObject>
#include <QThread>
#include <QTimer>
#include <QUuid>

namespace
{
QString nowUtc()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

QStringList strings(const QJsonArray& values)
{
    QStringList result;
    for (const QJsonValue& value : values)
    {
        result.append(value.toString());
    }
    return result;
}
}

UserTaskRuntime::UserTaskRuntime(LibraryCore* libraryCore, QObject* parent)
    : QObject(parent)
    , m_libraryCore(libraryCore)
{
    qRegisterMetaType<UserTaskSnapshot>();
    qRegisterMetaType<UserTaskExecutionResult>();
}

UserTaskRuntime::~UserTaskRuntime()
{
    shutdown();
}

bool UserTaskRuntime::open(const QString& databasePath, QString* errorMessage)
{
    if (m_open)
    {
        return true;
    }
    m_databasePath = databasePath;
    if (!m_store.open(databasePath, errorMessage)
        || !m_store.recoverInterrupted(errorMessage))
    {
        return false;
    }
    m_open = true;
    QTimer::singleShot(0, this, &UserTaskRuntime::dispatchNext);
    return true;
}

QString UserTaskRuntime::submitLibraryReconcile(QString* errorMessage)
{
    if (m_store.hasActive(UserTaskKind::LibraryReconcile))
    {
        return QStringLiteral("active-library-reconcile");
    }
    return submit(UserTaskKind::LibraryReconcile, 20, {}, 3, errorMessage);
}

QString UserTaskRuntime::submitManagedImport(const QStringList& sourcePaths,
                                             const QString& destinationDirectory,
                                             int targetPlaylistId,
                                             QString* errorMessage)
{
    QJsonArray paths;
    for (const QString& sourcePath : sourcePaths)
    {
        paths.append(sourcePath);
    }
    return submit(UserTaskKind::ManagedImport,
                  50,
                  QJsonObject{
                      {QStringLiteral("sourcePaths"), paths},
                      {QStringLiteral("destinationDirectory"), destinationDirectory},
                      {QStringLiteral("targetPlaylistId"), targetPlaylistId}},
                  3,
                  errorMessage);
}

QString UserTaskRuntime::submitCacheExport(const QJsonObject& payload,
                                           QString* errorMessage)
{
    return submit(UserTaskKind::CacheExport, 40, payload, 3, errorMessage);
}

UserTaskSnapshot UserTaskRuntime::taskSnapshot(
    const QString& taskId,
    QString* errorMessage) const
{
    if (!m_open)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("任务调度器尚未打开");
        }
        return {};
    }
    return m_store.task(taskId, errorMessage);
}

bool UserTaskRuntime::updateExternalProgress(const QString& taskId,
                                             int current,
                                             int total,
                                             const QJsonObject& checkpoint)
{
    if (!m_exports.contains(taskId)
        || !m_store.updateProgress(taskId, current, total, checkpoint, nullptr))
    {
        return false;
    }
    emit taskChanged(m_store.task(taskId, nullptr));
    return true;
}

bool UserTaskRuntime::completeExternalTask(const QString& taskId,
                                           bool succeeded,
                                           const QJsonObject& result,
                                           const QString& error)
{
    if (!m_exports.contains(taskId))
    {
        return false;
    }
    const UserTaskSnapshot task = m_store.task(taskId, nullptr);
    finishTask(task, UserTaskExecutionResult{
                         succeeded, false, task.checkpoint, result, error});
    return true;
}

bool UserTaskRuntime::cancel(const QString& taskId, QString* errorMessage)
{
    const bool changed = m_store.requestCancel(taskId, errorMessage);
    if (changed && m_worker && taskId == m_runningTaskId)
    {
        m_worker->requestInterruption();
    }
    else if (changed)
    {
        if (m_exports.remove(taskId)) emit externalCancellationRequested(taskId);
        emit taskChanged(m_store.task(taskId));
        QTimer::singleShot(0, this, &UserTaskRuntime::dispatchNext);
    }
    return changed;
}

QList<UserTaskSnapshot> UserTaskRuntime::exports() const
{
    return m_open ? m_store.exports() : QList<UserTaskSnapshot>{};
}

void UserTaskRuntime::setExportLimit(int limit)
{
    m_exportLimit = qBound(1, limit, 6);
    QTimer::singleShot(0, this, &UserTaskRuntime::dispatchNext);
}

bool UserTaskRuntime::controlExport(const QString& id, const QString& action)
{
    if (!m_open || m_shuttingDown) return false;
    auto task = m_store.task(id);
    if (task.kind != UserTaskKind::CacheExport) return false;
    if (action == "cancel")
    {
        if (task.state != UserTaskState::Failed) return cancel(id);
        task.state = UserTaskState::Cancelled;
        task.updatedAt = nowUtc();
        task.error.clear();
        if (!m_store.update(task)) return false;
        emit taskChanged(task);
        return true;
    }
    if (action == "clear") return m_store.removeFinishedExport(id);
    if (action == "pause" && (task.state == UserTaskState::Queued || task.state == UserTaskState::Running))
    {
        if (task.state == UserTaskState::Running) task.attemptCount = qMax(0, task.attemptCount - 1);
        task.state = UserTaskState::Paused;
    }
    else if ((action == "resume" && task.state == UserTaskState::Paused)
             || (action == "retry" && task.state == UserTaskState::Failed))
    {
        if (task.state == UserTaskState::Failed) task.attemptCount = 0;
        task.state = UserTaskState::Queued;
    }
    else return false;
    task.updatedAt = nowUtc();
    task.error.clear();
    if (!m_store.update(task)) return false;
    if (m_exports.remove(id)) emit externalCancellationRequested(id);
    emit taskChanged(task);
    QTimer::singleShot(0, this, &UserTaskRuntime::dispatchNext);
    return true;
}

void UserTaskRuntime::shutdown()
{
    m_shuttingDown = true;
    if (m_worker)
    {
        QThread* worker = m_worker.data();
        worker->requestInterruption();
        worker->quit();
        worker->wait();
        m_worker = nullptr;
        delete worker;
    }
}

QString UserTaskRuntime::submit(UserTaskKind kind,
                                int priority,
                                const QJsonObject& payload,
                                int maxAttempts,
                                QString* errorMessage)
{
    if (!m_open || m_shuttingDown)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("任务调度器不可用");
        }
        return {};
    }
    UserTaskSnapshot task;
    task.taskId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    task.kind = kind;
    task.priority = priority;
    task.maxAttempts = maxAttempts;
    task.payload = payload;
    task.createdAt = nowUtc();
    task.updatedAt = task.createdAt;
    if (!m_store.insert(task, errorMessage))
    {
        return {};
    }
    emit taskChanged(task);
    QTimer::singleShot(0, this, &UserTaskRuntime::dispatchNext);
    return task.taskId;
}

void UserTaskRuntime::dispatchNext()
{
    const bool localSlot = !m_worker && m_runningTaskId.isEmpty();
    const bool exportSlot = m_exports.size() < m_exportLimit;
    if (m_shuttingDown || !m_open || (!localSlot && !exportSlot))
    {
        return;
    }
    QString error;
    UserTaskSnapshot task = m_store.nextQueued(&error, exportSlot, localSlot);
    if (!error.isEmpty())
    {
        emit taskFailed({}, error);
        return;
    }
    if (task.taskId.isEmpty())
    {
        return;
    }
    task.state = UserTaskState::Running;
    ++task.attemptCount;
    task.error.clear();
    task.updatedAt = nowUtc();
    if (!m_store.update(task, &error))
    {
        emit taskFailed(task.taskId, error);
        return;
    }
    QTimer::singleShot(0, this, &UserTaskRuntime::dispatchNext);
    if (task.kind == UserTaskKind::CacheExport)
    {
        m_exports.insert(task.taskId);
        emit taskChanged(task);
        if (m_exports.contains(task.taskId)) emit cacheExportRequested(task);
        return;
    }
    m_runningTaskId = task.taskId;
    emit taskChanged(task);
    // A synchronous taskChanged handler may have canceled before a worker existed.
    if (m_shuttingDown || m_store.task(task.taskId).state != UserTaskState::Running) {
        m_runningTaskId.clear();
        QTimer::singleShot(0, this, &UserTaskRuntime::dispatchNext);
        return;
    }

    QThread* worker = QThread::create([this, task]() {
        const UserTaskExecutionResult result = UserTaskExecutor::execute(
            task,
            m_libraryCore,
            m_databasePath,
            []() { return QThread::currentThread()->isInterruptionRequested(); },
            [this, task](int current, int total, const QJsonObject& checkpoint) {
                QMetaObject::invokeMethod(this, [this, task, current, total, checkpoint]() {
                    if (m_shuttingDown)
                    {
                        return;
                    }
                    // Import checkpoints belong to the worker. A delayed GUI callback
                    // must not overwrite a later durable reservation or completion.
                    if (task.kind != UserTaskKind::ManagedImport &&
                        !m_store.updateProgress(task.taskId, current, total, checkpoint))
                        return;
                    const auto changed = m_store.task(task.taskId);
                    if (!changed.taskId.isEmpty() && changed.state == UserTaskState::Running)
                    {
                        emit taskChanged(changed);
                    }
                }, Qt::QueuedConnection);
            });
        QMetaObject::invokeMethod(this, [this, task, result]() {
            if (!m_shuttingDown)
            {
                finishTask(task, result);
            }
        }, Qt::QueuedConnection);
    });
    m_worker = worker;
    connect(worker, &QThread::finished, this, [this, worker]() {
        if (m_worker == worker)
        {
            m_worker = nullptr;
        }
        worker->deleteLater();
        QTimer::singleShot(0, this, &UserTaskRuntime::dispatchNext);
    });
    worker->start();
}

void UserTaskRuntime::finishTask(const UserTaskSnapshot& original,
                                 const UserTaskExecutionResult& result)
{
    UserTaskSnapshot task = m_store.task(original.taskId, nullptr);
    if (task.taskId.isEmpty())
    {
        return;
    }
    task.checkpoint = result.checkpoint;
    task.result = result.result;
    task.error = result.error;
    task.updatedAt = nowUtc();
    if (result.cancelled || task.state == UserTaskState::Cancelled)
    {
        task.state = UserTaskState::Cancelled;
    }
    else if (result.succeeded)
    {
        task.state = UserTaskState::Succeeded;
        task.progressCurrent = qMax(task.progressCurrent, task.progressTotal);
    }
    else if (task.attemptCount < task.maxAttempts)
    {
        task.state = UserTaskState::Queued;
    }
    else
    {
        task.state = UserTaskState::Failed;
    }
    m_store.update(task, nullptr);
    emit taskChanged(task);

    if (task.state == UserTaskState::Succeeded)
    {
        if (task.kind == UserTaskKind::ManagedImport)
        {
            emit importFinished(
                task.taskId,
                strings(task.result.value(QStringLiteral("importedPaths")).toArray()),
                task.result.value(QStringLiteral("targetPlaylistId")).toInt(-1),
                task.error);
        }
        else if (task.kind == UserTaskKind::LibraryReconcile)
        {
            emit libraryReconcileFinished(task.taskId, task.result);
        }
    }
    else if (task.state == UserTaskState::Failed)
    {
        if (task.kind == UserTaskKind::LibraryReconcile)
        {
            emit libraryReconcileFailed(task.taskId, task.error);
        }
        emit taskFailed(task.taskId, task.error);
    }
    if (task.kind == UserTaskKind::CacheExport) m_exports.remove(task.taskId);
    else m_runningTaskId.clear();
    QTimer::singleShot(0, this, &UserTaskRuntime::dispatchNext);
}

#include "usertaskstore.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace
{
QString nowUtc()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

QString kindText(UserTaskKind kind)
{
    switch (kind)
    {
    case UserTaskKind::ManagedImport:
        return QStringLiteral("managed_import");
    case UserTaskKind::CacheExport:
        return QStringLiteral("cache_export");
    case UserTaskKind::LibraryReconcile:
    default:
        return QStringLiteral("library_reconcile");
    }
}

UserTaskKind kindFromText(const QString& value)
{
    if (value == QStringLiteral("managed_import"))
    {
        return UserTaskKind::ManagedImport;
    }
    if (value == QStringLiteral("cache_export"))
    {
        return UserTaskKind::CacheExport;
    }
    return UserTaskKind::LibraryReconcile;
}

QString stateText(UserTaskState state)
{
    switch (state)
    {
    case UserTaskState::Paused:
        return QStringLiteral("paused");
    case UserTaskState::Running:
        return QStringLiteral("running");
    case UserTaskState::Succeeded:
        return QStringLiteral("succeeded");
    case UserTaskState::Failed:
        return QStringLiteral("failed");
    case UserTaskState::Cancelled:
        return QStringLiteral("cancelled");
    case UserTaskState::Queued:
    default:
        return QStringLiteral("queued");
    }
}

UserTaskState stateFromText(const QString& value)
{
    if (value == QStringLiteral("paused")) return UserTaskState::Paused;
    if (value == QStringLiteral("running"))
    {
        return UserTaskState::Running;
    }
    if (value == QStringLiteral("succeeded"))
    {
        return UserTaskState::Succeeded;
    }
    if (value == QStringLiteral("failed"))
    {
        return UserTaskState::Failed;
    }
    if (value == QStringLiteral("cancelled"))
    {
        return UserTaskState::Cancelled;
    }
    return UserTaskState::Queued;
}

QString jsonText(const QJsonObject& value)
{
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
}

QString nonNullText(const QString& value)
{
    return value.isNull() ? QStringLiteral("") : value;
}

QJsonObject jsonObject(const QVariant& value)
{
    return QJsonDocument::fromJson(value.toByteArray()).object();
}
}

UserTaskStore::UserTaskStore()
    : m_connectionName(QStringLiteral("QtMusicUserTasks_%1")
                           .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))
{
}

UserTaskStore::~UserTaskStore()
{
    if (m_database.isValid())
    {
        m_database.close();
    }
    m_database = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connectionName);
}

bool UserTaskStore::open(const QString& databasePath, QString* errorMessage)
{
    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    m_database.setDatabaseName(databasePath);
    if (!m_database.open())
    {
        if (errorMessage)
        {
            *errorMessage = m_database.lastError().text();
        }
        return false;
    }
    QSqlQuery pragma(m_database);
    pragma.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    pragma.exec(QStringLiteral("PRAGMA synchronous=FULL"));
    return createSchema(errorMessage);
}

bool UserTaskStore::createSchema(QString* errorMessage)
{
    QSqlQuery query(m_database);
    if (query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS user_tasks ("
            "task_id TEXT PRIMARY KEY, kind TEXT NOT NULL, state TEXT NOT NULL,"
            "priority INTEGER NOT NULL, progress_current INTEGER NOT NULL,"
            "progress_total INTEGER NOT NULL, attempt_count INTEGER NOT NULL,"
            "max_attempts INTEGER NOT NULL, payload_json TEXT NOT NULL,"
            "checkpoint_json TEXT NOT NULL, result_json TEXT NOT NULL,"
            "error_text TEXT NOT NULL, created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"))
        && query.exec(QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_user_tasks_dispatch "
            "ON user_tasks(state, priority DESC, created_at ASC)")))
    {
        return true;
    }
    if (errorMessage)
    {
        *errorMessage = query.lastError().text();
    }
    return false;
}

bool UserTaskStore::recoverInterrupted(QString* errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE user_tasks SET state=CASE WHEN attempt_count < max_attempts "
        "THEN 'queued' ELSE 'failed' END, error_text=CASE WHEN attempt_count < max_attempts "
        "THEN '应用退出后恢复任务' ELSE '任务超过恢复重试上限' END, updated_at=? "
        "WHERE state='running'"));
    query.addBindValue(nowUtc());
    if (query.exec())
    {
        return true;
    }
    if (errorMessage)
    {
        *errorMessage = query.lastError().text();
    }
    return false;
}

bool UserTaskStore::insert(const UserTaskSnapshot& task, QString* errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO user_tasks(task_id,kind,state,priority,progress_current,progress_total,"
        "attempt_count,max_attempts,payload_json,checkpoint_json,result_json,error_text,"
        "created_at,updated_at) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    query.addBindValue(task.taskId);
    query.addBindValue(kindText(task.kind));
    query.addBindValue(stateText(task.state));
    query.addBindValue(task.priority);
    query.addBindValue(task.progressCurrent);
    query.addBindValue(task.progressTotal);
    query.addBindValue(task.attemptCount);
    query.addBindValue(task.maxAttempts);
    query.addBindValue(jsonText(task.payload));
    query.addBindValue(jsonText(task.checkpoint));
    query.addBindValue(jsonText(task.result));
    query.addBindValue(nonNullText(task.error));
    query.addBindValue(task.createdAt);
    query.addBindValue(task.updatedAt);
    if (query.exec())
    {
        return true;
    }
    if (errorMessage)
    {
        *errorMessage = query.lastError().text();
    }
    return false;
}

bool UserTaskStore::update(const UserTaskSnapshot& task, QString* errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE user_tasks SET state=?,priority=?,progress_current=?,progress_total=?,"
        "attempt_count=?,max_attempts=?,payload_json=?,checkpoint_json=?,result_json=?,"
        "error_text=?,updated_at=? WHERE task_id=?"));
    query.addBindValue(stateText(task.state));
    query.addBindValue(task.priority);
    query.addBindValue(task.progressCurrent);
    query.addBindValue(task.progressTotal);
    query.addBindValue(task.attemptCount);
    query.addBindValue(task.maxAttempts);
    query.addBindValue(jsonText(task.payload));
    query.addBindValue(jsonText(task.checkpoint));
    query.addBindValue(jsonText(task.result));
    query.addBindValue(nonNullText(task.error));
    query.addBindValue(task.updatedAt.isEmpty() ? nowUtc() : task.updatedAt);
    query.addBindValue(task.taskId);
    if (query.exec())
    {
        return true;
    }
    if (errorMessage)
    {
        *errorMessage = query.lastError().text();
    }
    return false;
}

bool UserTaskStore::updateProgress(const QString& taskId,
                                   int current,
                                   int total,
                                   const QJsonObject& checkpoint,
                                   QString* errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE user_tasks SET progress_current=?,progress_total=?,checkpoint_json=?,updated_at=? "
        "WHERE task_id=? AND state='running'"));
    query.addBindValue(current);
    query.addBindValue(total);
    query.addBindValue(jsonText(checkpoint));
    query.addBindValue(nowUtc());
    query.addBindValue(taskId);
    if (query.exec())
    {
        if (query.numRowsAffected() == 1)
            return true;
        if (errorMessage)
            *errorMessage = QStringLiteral("任务已停止或不存在");
        return false;
    }
    if (errorMessage)
    {
        *errorMessage = query.lastError().text();
    }
    return false;
}

bool UserTaskStore::requestCancel(const QString& taskId, QString* errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE user_tasks SET state='cancelled',error_text='用户取消',updated_at=? "
        "WHERE task_id=? AND state IN ('queued','running','paused')"));
    query.addBindValue(nowUtc());
    query.addBindValue(taskId);
    if (query.exec()) return query.numRowsAffected() == 1;
    if (errorMessage) *errorMessage = query.lastError().text();
    return false;
}

bool UserTaskStore::hasActive(UserTaskKind kind) const
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT 1 FROM user_tasks WHERE kind=? AND state IN ('queued','running','paused') LIMIT 1"));
    query.addBindValue(kindText(kind));
    return query.exec() && query.next();
}

QList<UserTaskSnapshot> UserTaskStore::exports() const
{
    QList<UserTaskSnapshot> rows;
    QSqlQuery query(m_database);
    if (query.exec(QStringLiteral(
        "SELECT task_id,kind,state,priority,progress_current,progress_total,attempt_count,"
        "max_attempts,payload_json,checkpoint_json,result_json,error_text,created_at,updated_at "
        "FROM user_tasks WHERE kind='cache_export' ORDER BY created_at,rowid")))
    {
        while (query.next()) rows.append(fromQuery(query));
    }
    return rows;
}

bool UserTaskStore::removeFinishedExport(const QString& id)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM user_tasks WHERE task_id=? AND kind='cache_export' "
                                 "AND state IN ('succeeded','cancelled')"));
    query.addBindValue(id);
    return query.exec() && query.numRowsAffected() == 1;
}

UserTaskSnapshot UserTaskStore::nextQueued(QString* errorMessage,
                                           bool allowExports, bool allowLocal) const
{
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "SELECT task_id,kind,state,priority,progress_current,progress_total,attempt_count,"
            "max_attempts,payload_json,checkpoint_json,result_json,error_text,created_at,updated_at "
            "FROM user_tasks WHERE state='queued' %1 ORDER BY priority DESC,created_at,rowid LIMIT 1")
            .arg(!allowExports ? QStringLiteral("AND kind!='cache_export'")
                 : !allowLocal ? QStringLiteral("AND kind='cache_export'") : QString())))
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return {};
    }
    return query.next() ? fromQuery(query) : UserTaskSnapshot{};
}

UserTaskSnapshot UserTaskStore::task(const QString& taskId, QString* errorMessage) const
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT task_id,kind,state,priority,progress_current,progress_total,attempt_count,"
        "max_attempts,payload_json,checkpoint_json,result_json,error_text,created_at,updated_at "
        "FROM user_tasks WHERE task_id=?"));
    query.addBindValue(taskId);
    if (!query.exec())
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return {};
    }
    return query.next() ? fromQuery(query) : UserTaskSnapshot{};
}

UserTaskSnapshot UserTaskStore::fromQuery(const QSqlQuery& query) const
{
    UserTaskSnapshot task;
    task.taskId = query.value(0).toString();
    task.kind = kindFromText(query.value(1).toString());
    task.state = stateFromText(query.value(2).toString());
    task.priority = query.value(3).toInt();
    task.progressCurrent = query.value(4).toInt();
    task.progressTotal = query.value(5).toInt();
    task.attemptCount = query.value(6).toInt();
    task.maxAttempts = query.value(7).toInt();
    task.payload = jsonObject(query.value(8));
    task.checkpoint = jsonObject(query.value(9));
    task.result = jsonObject(query.value(10));
    task.error = query.value(11).toString();
    task.createdAt = query.value(12).toString();
    task.updatedAt = query.value(13).toString();
    return task;
}

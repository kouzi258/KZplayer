#ifndef USERTASKTYPES_H
#define USERTASKTYPES_H

#include <QJsonObject>
#include <QMetaType>
#include <QString>
#include <QStringList>

enum class UserTaskKind
{
    LibraryReconcile,
    ManagedImport,
    CacheExport
};

enum class UserTaskState
{
    Queued,
    Running,
    Succeeded,
    Failed,
    Cancelled,
    Paused
};

struct UserTaskSnapshot
{
    QString taskId;
    UserTaskKind kind = UserTaskKind::LibraryReconcile;
    UserTaskState state = UserTaskState::Queued;
    int priority = 0;
    int progressCurrent = 0;
    int progressTotal = 0;
    int attemptCount = 0;
    int maxAttempts = 3;
    QJsonObject payload;
    QJsonObject checkpoint;
    QJsonObject result;
    QString error;
    QString createdAt;
    QString updatedAt;
};

struct UserTaskExecutionResult
{
    bool succeeded = false;
    bool cancelled = false;
    QJsonObject checkpoint;
    QJsonObject result;
    QString error;
};

Q_DECLARE_METATYPE(UserTaskKind)
Q_DECLARE_METATYPE(UserTaskState)
Q_DECLARE_METATYPE(UserTaskSnapshot)
Q_DECLARE_METATYPE(UserTaskExecutionResult)

#endif // USERTASKTYPES_H

#ifndef USERTASKSTORE_H
#define USERTASKSTORE_H

#include "usertasktypes.h"

#include <QSqlDatabase>

class UserTaskStore final
{
public:
    UserTaskStore();
    ~UserTaskStore();

    bool open(const QString& databasePath, QString* errorMessage = nullptr);
    bool recoverInterrupted(QString* errorMessage = nullptr);
    bool insert(const UserTaskSnapshot& task, QString* errorMessage = nullptr);
    bool update(const UserTaskSnapshot& task, QString* errorMessage = nullptr);
    bool updateProgress(const QString& taskId,
                        int current,
                        int total,
                        const QJsonObject& checkpoint,
                        QString* errorMessage = nullptr);
    bool requestCancel(const QString& taskId, QString* errorMessage = nullptr);
    QList<UserTaskSnapshot> exports() const;
    bool removeFinishedExport(const QString& id);
    bool hasActive(UserTaskKind kind) const;
    UserTaskSnapshot nextQueued(QString* errorMessage = nullptr,
                                bool allowExports = true, bool allowLocal = true) const;
    UserTaskSnapshot task(const QString& taskId, QString* errorMessage = nullptr) const;

private:
    bool createSchema(QString* errorMessage);
    UserTaskSnapshot fromQuery(const class QSqlQuery& query) const;

    QString m_connectionName;
    QSqlDatabase m_database;
};

#endif // USERTASKSTORE_H

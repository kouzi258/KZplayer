#ifndef USERTASKRUNTIME_H
#define USERTASKRUNTIME_H

#include "usertaskstore.h"

#include <QObject>
#include <QSet>
#include <QPointer>

class LibraryCore;
class QThread;

class UserTaskRuntime final : public QObject
{
    Q_OBJECT

public:
    explicit UserTaskRuntime(LibraryCore* libraryCore, QObject* parent = nullptr);
    ~UserTaskRuntime() override;

    bool open(const QString& databasePath, QString* errorMessage = nullptr);
    QString submitLibraryReconcile(QString* errorMessage = nullptr);
    QString submitManagedImport(const QStringList& sourcePaths,
                                const QString& destinationDirectory,
                                int targetPlaylistId = -1,
                                QString* errorMessage = nullptr);
    QString submitCacheExport(const QJsonObject& payload,
                              QString* errorMessage = nullptr);
    UserTaskSnapshot taskSnapshot(
        const QString& taskId,
        QString* errorMessage = nullptr) const;
    bool updateExternalProgress(const QString& taskId,
                                int current,
                                int total,
                                const QJsonObject& checkpoint = {});
    bool completeExternalTask(const QString& taskId,
                              bool succeeded,
                              const QJsonObject& result,
                              const QString& error);
    bool cancel(const QString& taskId, QString* errorMessage = nullptr);
    QList<UserTaskSnapshot> exports() const;
    void setExportLimit(int limit);
    bool controlExport(const QString& id, const QString& action);
    void shutdown();

signals:
    void taskChanged(const UserTaskSnapshot& task);
    void libraryReconcileFinished(const QString& taskId, const QJsonObject& result);
    void libraryReconcileFailed(const QString& taskId, const QString& message);
    void importFinished(const QString& taskId,
                        const QStringList& importedPaths,
                        int targetPlaylistId,
                        const QString& warning);
    void taskFailed(const QString& taskId, const QString& message);
    void cacheExportRequested(const UserTaskSnapshot& task);
    void externalCancellationRequested(const QString& taskId);

private:
    QString submit(UserTaskKind kind,
                   int priority,
                   const QJsonObject& payload,
                   int maxAttempts,
                   QString* errorMessage);
    void dispatchNext();
    void finishTask(const UserTaskSnapshot& task,
                    const UserTaskExecutionResult& result);

    LibraryCore* m_libraryCore = nullptr;
    UserTaskStore m_store;
    QString m_databasePath;
    QPointer<QThread> m_worker;
    QString m_runningTaskId;
    QSet<QString> m_exports;
    int m_exportLimit = 2;
    bool m_open = false;
    bool m_shuttingDown = false;
};

#endif // USERTASKRUNTIME_H

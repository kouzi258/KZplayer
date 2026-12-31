#ifndef MUSICUPLOADRUNTIME_H
#define MUSICUPLOADRUNTIME_H

#include "interface/IMusicUploadService.h"

#include <QHash>
#include <QNetworkAccessManager>
#include <QPointer>

#include <functional>
#include <memory>

class AccountSessionRuntime;
class QIODevice;
class QNetworkReply;

using MusicUploadSourceFactory =
    std::function<QIODevice*(const QString& path, QObject* parent)>;

class MusicUploadRuntime final : public QObject, public IMusicUploadService
{
    Q_OBJECT
    Q_INTERFACES(IMusicUploadService)

public:
    explicit MusicUploadRuntime(AccountSessionRuntime* accountSession,
                                QObject* parent = nullptr);
    MusicUploadRuntime(AccountSessionRuntime* accountSession,
                       QNetworkAccessManager* network,
                       MusicUploadSourceFactory sourceFactory,
                       QObject* parent);
    ~MusicUploadRuntime() override;

    void setStorageDirectory(const QString& path);
    void setConcurrency(int limit);
    void enqueueFiles(const QStringList& files);
    bool control(const QString& taskId, const QString& action);

    MusicUploadPolicy policy() const override;
    QString enqueue(const QString& localPath) override;
    void cancel(const QString& taskId) override;
    QList<MusicUploadSnapshot> tasks() const override;
    void observe(QObject* context, std::function<void()> observer) override;

signals:
    void taskUpdated(const MusicUploadSnapshot& snapshot);
    void historyReset();
    void storageError(const QString& message);

private:
    struct Task
    {
        MusicUploadSnapshot snapshot;
        QString serverId;
        QString userId;
        QPointer<QIODevice> source;
        QPointer<QIODevice> body;
        QPointer<QNetworkReply> reply;
        qint64 modified = 0;
        qint64 confirmed = 0;
        QString transferId;
        bool legacy = false;
        qint64 multipartHeaderBytes = 0;
    };

    QString createTask(const QString& localPath, qint64 totalBytes);
    void failTask(const QString& taskId, const QString& code,
                  const QString& message);
    void finishTask(const QString& taskId, const QString& tlsRejection);
    void cancelTask(const QString& taskId, const QString& code,
                    const QString& message);
    void cancelChangedSessions();
    void releaseTransport(Task& task);
    Q_SIGNAL void snapshotChanged();
    void publish(const QString& id, bool persist = true);
    void pump();
    void startTask(const QString& taskId);
    void switchHistory();
    void saveHistory();
    QHash<QString,QString> m_activePaths;
    bool m_progressPending = false;
    QString m_storageDirectory;
    QString m_historyPath;
    int m_limit = 2;
    bool m_batch = false;
    bool m_savePending = false;
    bool m_pumping = false;

    AccountSessionRuntime* m_accountSession = nullptr;
    std::unique_ptr<QNetworkAccessManager> m_ownedNetwork;
    QNetworkAccessManager* m_network = nullptr;
    MusicUploadSourceFactory m_sourceFactory;
    MusicUploadPolicy m_policy;
    QHash<QString, Task> m_tasks;
    QStringList m_taskOrder;
};

#endif // MUSICUPLOADRUNTIME_H

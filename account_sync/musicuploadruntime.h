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

    MusicUploadPolicy policy() const override;
    QString enqueue(const QString& localPath) override;
    void cancel(const QString& taskId) override;
    QList<MusicUploadSnapshot> tasks() const override;
    void observe(QObject* context, std::function<void()> observer) override;

private:
    struct Observer
    {
        QPointer<QObject> context;
        std::function<void()> callback;
    };

    struct Task
    {
        MusicUploadSnapshot snapshot;
        QString serverId;
        QString userId;
        QPointer<QIODevice> source;
        QPointer<QIODevice> body;
        QPointer<QNetworkReply> reply;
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
    void notifyObservers();

    AccountSessionRuntime* m_accountSession = nullptr;
    std::unique_ptr<QNetworkAccessManager> m_ownedNetwork;
    QNetworkAccessManager* m_network = nullptr;
    MusicUploadSourceFactory m_sourceFactory;
    MusicUploadPolicy m_policy;
    QHash<QString, Task> m_tasks;
    QStringList m_taskOrder;
    QList<Observer> m_observers;
};

#endif // MUSICUPLOADRUNTIME_H

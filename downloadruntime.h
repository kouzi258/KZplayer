#ifndef DOWNLOADRUNTIME_H
#define DOWNLOADRUNTIME_H

#include "interface/HostMediaTrack.h"

#include <QObject>
#include <QPointer>
#include <QHash>
#include <QString>
#include <QUrl>

#include <QSet>

struct UserTaskSnapshot;
class DownloadPage;
class PlaybackCoordinator;
class UserTaskRuntime;
class DefaultMediaSourceResolver;
class ILanConnectionService;

class DownloadRuntime final : public QObject
{
    Q_OBJECT

public:
    explicit DownloadRuntime(QObject* parent = nullptr);

    void setPresentation(DownloadPage* page);
    void setMediaBaseUrl(const QUrl& baseUrl);
    void setLanConnectionService(
        ILanConnectionService* service);
    void setPlaybackCoordinator(PlaybackCoordinator* coordinator);
    void setTaskRuntime(UserTaskRuntime* taskRuntime);
    void setDownloadDirectory(
        const QString& directory);
    int enqueueBatch(const QList<HostMediaTrack>& tracks, QString* error = nullptr);
    bool enqueue(const HostMediaTrack& track,
                 QString* errorString = nullptr);

signals:
    void presentationRequested();
    void downloadFinished(
        const QString& outputPath);

private:
    QUrl normalizedDownloadUrl(
        const HostMediaTrack& track) const;
    QString uniqueOutputPath(
        const HostMediaTrack& track,
        const QUrl& downloadUrl) const;

    void present(const UserTaskSnapshot& task);
    QSet<QString> m_reserved;
    QHash<QString, QString> m_active, m_failed;
    QHash<quint64, qint64> m_sizes;
    bool m_batch = false;
    QPointer<DownloadPage> m_page;
    PlaybackCoordinator* m_playbackCoordinator = nullptr;
    UserTaskRuntime* m_taskRuntime = nullptr;
    DefaultMediaSourceResolver* m_resolver = nullptr;
    QUrl m_mediaBaseUrl;
    QString m_downloadDirectory;
    quint64 m_nextOperationId = 1;
    QHash<quint64, QString> m_operationTasks;
    QHash<quint64, QString> m_operationOutputs;
};

#endif // DOWNLOADRUNTIME_H

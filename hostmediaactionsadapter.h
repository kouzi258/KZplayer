#ifndef HOSTMEDIAACTIONADAPTER_H
#define HOSTMEDIAACTIONADAPTER_H

#include "interface/IHostMediaActions.h"

#include <QObject>

class DownloadRuntime;
class PlaybackCoordinator;
class LibraryUserDataCoordinator;

class HostMediaActionsAdapter final
    : public QObject,
      public IHostMediaActions
{
    Q_OBJECT

public:
    HostMediaActionsAdapter(
        PlaybackCoordinator* playback,
        DownloadRuntime* downloads,
        QObject* parent = nullptr);
    HostMediaActionsAdapter(
        PlaybackCoordinator* playback,
        DownloadRuntime* downloads,
        LibraryUserDataCoordinator* userData,
        QObject* parent);

    bool playQueue(
        const QList<HostMediaTrack>& tracks,
        int startIndex,
        QString* errorString = nullptr) override;
    bool download(
        const HostMediaTrack& track,
        QString* errorString = nullptr) override;
    bool setFavoriteProjection(
        const HostMediaTrack& track,
        bool liked,
        QString* errorString = nullptr) override;

signals:
    void favoriteProjectionChanged(
        const HostMediaTrack& track,
        bool liked);

private:
    PlaybackCoordinator* m_playback;
    DownloadRuntime* m_downloads;
    LibraryUserDataCoordinator* m_userData;
};

#endif // HOSTMEDIAACTIONADAPTER_H

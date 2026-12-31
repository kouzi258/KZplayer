#pragma once
#include "interface/IPhonePlayback.h"
#include "interface/IPhoneInbox.h"
#include <QHash>
#include <QObject>
#include <QVector>
class MusicList;
class PlaybackCoordinator;
class PhonePlaybackBridge final : public QObject, public IPhonePlayback, public IPhoneInbox
{
    Q_OBJECT
    Q_INTERFACES(IPhonePlayback IPhoneInbox)
public:
    PhonePlaybackBridge(MusicList& songs, PlaybackCoordinator* player, QObject* parent)
        : QObject(parent), m_songs(songs), m_player(player) {}
    QJsonObject dispatch(const QJsonObject& request) override;
    QString localAudioPath(const QString& id) override;
    void setInboxDirectory(const QString& path) { m_inbox = path; }
    QString inboxDirectory() const override { return m_inbox; }
    void receivedAudio(const QString& path) override { emit audioArrived(path); }
signals:
    void audioArrived(const QString& path);
private:
    struct LocalTrack {
        qsizetype sourceRow;
        QString handle;
    };
    void ensureCatalog(qsizetype required, const QString& stopAtId = {});

    quint64 m_indexedRevision = 0;
    qsizetype m_nextSourceRow = 0;
    QVector<LocalTrack> m_local;
    QHash<QString, int> m_position;
    QString m_inbox;
    MusicList& m_songs;
    PlaybackCoordinator* m_player;
};

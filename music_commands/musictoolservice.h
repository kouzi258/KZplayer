#pragma once
#include "lan_connection/lanconnectiontypes.h"
#include "library_core/librarytypes.h"
#include "musiccommandexecutor.h"
#include "playbackcoordinator.h"
#include <QHash>
#include <QNetworkAccessManager>
#include <memory>

class LibraryCore;
class QUrlQuery;
struct MusicToolIdentity
{
    QString accountId;
    QString scope = QStringLiteral("local");
    QUrl baseUrl;
    LanRequestContext request;
};
struct MusicToolContext
{
    LibraryCore *library = nullptr;
    std::function<MusicToolIdentity()> identity;
    std::function<PlaybackSnapshot()> playback;
    std::function<PlaybackQueueSnapshot()> queue;
    std::function<void(int)> playIndex;
    std::function<bool(const PlaybackQueueItem &, bool)> favorite;
    std::function<void(const QString &, const QVector<PlaybackQueueItem> &)> control;
    std::function<void(const QString &, const QJsonObject &)> configurePlayback;
    std::function<bool(const QString &)> openPage;
    std::function<QJsonObject()> serverStatus;
    std::function<void(QObject *, std::function<void()>)> observePlayback;
    std::function<void()> playlistsChanged;
    int timeoutMs = 15000;
};
class MusicToolService final : public MusicCommandExecutor
{
    Q_OBJECT
  public:
    MusicToolService(MusicToolContext context, QObject *parent = nullptr,
                     QNetworkAccessManager *network = nullptr);
    QString contextKey() const override;
    qint64 controlRevision() const override;
    void execute(QObject *owner, QObject *operation, const MusicCommandRequest &,
                 Completion) override;
    void releaseOwner(QObject *owner) override;
    void refreshIdentity();

  private:
    struct Session
    {
        QString context;
        QHash<QString, LibraryTrack> tracks;
        QHash<QString, QString> tags;
        QHash<QString, QString> playlists;
        QHash<QString, QList<LibraryTrack>> selections;
        QStringList selectionOrder;
    };
    Session &session(QObject *owner);
    MusicToolIdentity identity() const;
    QString trackRef(Session &, const LibraryTrack &);
    QString namedRef(QHash<QString, QString> &, const QString &value, const QString &prefix);
    QJsonObject trackData(Session &, const LibraryTrack &);
    QJsonObject statusData() const;
    void readServer(QObject *operation, const QString &path, const QUrlQuery &query,
                    std::function<void(QString, QJsonArray)> accept);
    void search(QObject *, QObject *, const MusicCommandRequest &, Completion);
    void selectTracks(QObject *, QObject *, const MusicCommandRequest &, Completion);
    void playlist(QObject *, const MusicCommandRequest &, Completion);
    void transport(QObject *, QObject *, const MusicCommandRequest &, Completion);
    void configure(QObject *, const MusicCommandRequest &, Completion);
    void seek(QObject *, const MusicCommandRequest &, Completion);
    void queueList(const MusicCommandRequest &, Completion);
    MusicToolContext m_context;
    QNetworkAccessManager *m_network;
    QHash<QObject *, Session> m_sessions;
    QString m_identityKey;
    quint64 m_identityGeneration = 0;
};

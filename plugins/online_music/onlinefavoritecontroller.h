#ifndef ONLINEFAVORITECONTROLLER_H
#define ONLINEFAVORITECONTROLLER_H

#include "interface/HostMediaTrack.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>

class IHttpClientManager;
class IHostMediaActions;
class IUserSessionService;

class OnlineFavoriteController final
    : public QObject
{
    Q_OBJECT

public:
    OnlineFavoriteController(
        IHttpClientManager* http,
        IUserSessionService* session,
        IHostMediaActions* hostActions,
        QObject* parent = nullptr);

    QSet<QString> favoriteIds() const;
    void loadRemote();
    void setFavorite(
        const HostMediaTrack& track,
        bool liked);
    void retryPending();
    void invalidate();

signals:
    void favoriteIdsChanged(
        const QSet<QString>& ids);
    void synchronizationFailed(
        const QString& message);

private:
    struct PendingMutation
    {
        HostMediaTrack track;
        bool liked = false;
    };

    QString endpoint(const QString& suffix) const;
    QJsonObject trackPayload(
        const PendingMutation& mutation) const;
    void submit(
        const PendingMutation& mutation);
    void applyProjection(
        const HostMediaTrack& track,
        bool liked);
    void loadPending();
    void savePending() const;
    QString pendingFilePath() const;

    IHttpClientManager* m_http;
    IUserSessionService* m_session;
    IHostMediaActions* m_hostActions;
    QSet<QString> m_favoriteIds;
    QHash<QString, PendingMutation> m_pending;
    quint64 m_generation = 0;
};

#endif // ONLINEFAVORITECONTROLLER_H

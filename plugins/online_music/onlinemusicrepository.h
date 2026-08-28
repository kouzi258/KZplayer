#ifndef ONLINEMUSICREPOSITORY_H
#define ONLINEMUSICREPOSITORY_H

#include "interface/HostMediaTrack.h"

#include <QJsonObject>
#include <QObject>
#include <QPointer>

class IHttpClientManager;

class OnlineMusicRepository final : public QObject
{
    Q_OBJECT

public:
    explicit OnlineMusicRepository(
        IHttpClientManager* http,
        QObject* parent = nullptr);

    quint64 loadList(int limit = 50,
                     int offset = 0);
    quint64 search(const QString& keyword,
                   int limit = 50,
                   int offset = 0);
    void invalidate();

signals:
    void tracksReady(
        quint64 generation,
        const QList<HostMediaTrack>& tracks);
    void requestFailed(
        quint64 generation,
        const QString& message);

private:
    QString endpoint(const QString& suffix) const;
    QList<HostMediaTrack> parseTracks(
        const QJsonObject& response) const;
    HostMediaTrack parseTrack(
        const QJsonObject& object) const;
    QUrl absoluteMediaUrl(
        const QString& value) const;
    void handleResponse(
        quint64 generation,
        const QJsonObject& response);

    IHttpClientManager* m_http;
    quint64 m_generation = 0;
};

#endif // ONLINEMUSICREPOSITORY_H

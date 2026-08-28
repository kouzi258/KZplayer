#ifndef REMOTERANGEFETCHER_H
#define REMOTERANGEFETCHER_H

#include "media_cache/mediacachetypes.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QtGlobal>

class QNetworkAccessManager;
class QNetworkReply;

enum class RemoteRangeErrorCode
{
    Cancelled,
    NetworkUnavailable,
    NetworkFailure,
    AuthenticationRequired,
    ServerFailure,
    RangeRejected,
    OriginVersionChanged,
    InvalidResponse
};

struct RemoteRangeRequest
{
    quint64 requestId = 0;
    QUrl originUrl;
    ByteSpan range;
    qint64 expectedTotalSize = -1;
    QString strongEtag;
    QString lastModified;
    LanRequestContext requestContext;

    bool isValid() const;
};

struct RemoteRangeError
{
    RemoteRangeErrorCode code =
        RemoteRangeErrorCode::NetworkFailure;
    QString message;
    bool recoverable = true;
};

Q_DECLARE_METATYPE(RemoteRangeRequest)
Q_DECLARE_METATYPE(RemoteRangeError)

class RemoteRangeFetcher final : public QObject
{
    Q_OBJECT

public:
    explicit RemoteRangeFetcher(
        qint64 maximumRequestBytes,
        QObject* parent = nullptr);
    ~RemoteRangeFetcher() override;

public slots:
    void fetch(const RemoteRangeRequest& request);
    void cancel(quint64 requestId);
    void cancelAll();

signals:
    void fetchSucceeded(quint64 requestId,
                        const ByteSpan& range,
                        const QByteArray& bytes);
    void fetchFailed(quint64 requestId,
                     const RemoteRangeError& error);

private:
    struct Context
    {
        RemoteRangeRequest request;
        QByteArray bytes;
        bool forcedFailure = false;
        RemoteRangeError forcedError;
    };

    void readAvailable(QNetworkReply* reply);
    void finish(QNetworkReply* reply);
    void failAndDispose(
        QNetworkReply* reply,
        const RemoteRangeError& error);
    RemoteRangeError classifyFailure(
        QNetworkReply* reply,
        int httpStatus) const;

    qint64 m_maximumRequestBytes = 0;
    QNetworkAccessManager* m_manager = nullptr;
    QHash<QNetworkReply*, Context> m_requests;
};

#endif // REMOTERANGEFETCHER_H

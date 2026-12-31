#ifndef LANCATALOGCLIENT_H
#define LANCATALOGCLIENT_H

#include "library_core/remotecatalogtypes.h"

#include <QObject>
#include <QSharedPointer>
#include <QHash>
#include <functional>

class ILanConnectionService;
class QNetworkAccessManager;
class QNetworkReply;
class QUrl;

struct LanCatalogSnapshotPage
{
    qint64 revision = 0;
    qint64 total = 0;
    QList<RemoteCatalogEntry> entries;
};

struct LanCatalogChangesPage
{
    qint64 fromRevision = 0;
    qint64 toRevision = 0;
    qint64 currentRevision = 0;
    bool hasMore = false;
    QList<RemoteCatalogChange> changes;
};

class LanCatalogClient final : public QObject
{
    Q_OBJECT

public:
    explicit LanCatalogClient(
        ILanConnectionService* connectionService,
        int protocolVersion = 1,
        QObject* parent = nullptr);

    void fetchSnapshot(const QString& serverId, int pageSize = 500);
    int pendingOperationCount() const;
    void cancelPendingOperations(const QString& serverId = {});
    void fetchChanges(
        const QString& serverId,
        qint64 sinceRevision,
        int pageSize = 500);

    static bool decodeSnapshotPage(
        const QByteArray& body,
        LanCatalogSnapshotPage* page,
        QString* errorMessage = nullptr);
    static bool decodeChangesPage(
        const QByteArray& body,
        LanCatalogChangesPage* page,
        QString* errorMessage = nullptr);

signals:
    void snapshotReady(const RemoteCatalogSnapshot& snapshot);
    void revisionReady(const RemoteCatalogRevision& revision);
    void failed(const QString& serverId, const QString& message);

private:
    struct CatalogOperation;
    struct SnapshotOperation;
    struct ChangesOperation;

    bool prepareOperation(CatalogOperation& operation, const QString& serverId, int pageSize);
    void requestPage(const CatalogOperation& operation,
                     const QUrl& url,
                     std::function<void(const QByteArray&)> onPage);
    bool resolveServer(
        const QString& serverId,
        QUrl* baseUrl,
        QString* displayName,
        QString* errorMessage) const;
    void requestSnapshotPage(
        const QSharedPointer<SnapshotOperation>& operation);
    void requestChangesPage(
        const QSharedPointer<ChangesOperation>& operation);

    ILanConnectionService* m_connectionService = nullptr;
    QNetworkAccessManager* m_network = nullptr;
    int m_protocolVersion = 1;
    QHash<QNetworkReply*, QString> m_replies;
    bool m_cancelling = false;
};

Q_DECLARE_METATYPE(LanCatalogSnapshotPage)
Q_DECLARE_METATYPE(LanCatalogChangesPage)

#endif // LANCATALOGCLIENT_H

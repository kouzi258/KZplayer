#ifndef LANLIBRARYRUNTIME_H
#define LANLIBRARYRUNTIME_H

#include "interface/ILanLibraryService.h"

#include <QHash>
#include <QObject>
#include <QSet>

class ILanConnectionService;
class LanCatalogClient;
class LibraryCore;

class LanLibraryRuntime final : public QObject,
                                public ILanLibraryService
{
    Q_OBJECT
    Q_INTERFACES(ILanLibraryService)

public:
    explicit LanLibraryRuntime(
        ILanConnectionService* connectionService,
        LibraryCore* libraryCore,
        QObject* parent = nullptr);

    LanLibrarySnapshot lanLibrarySnapshot() const override;
    void startDiscovery() override;
    void addManualAddress(const QString& address) override;
    void setActiveServer(const QString& serverId) override;
    void connectToServer(const QString& serverId) override;
    void pair(const QString& serverId,
              const QString& code,
              bool acceptObservedFingerprint) override;
    void forget(const QString& serverId) override;
    void synchronize(const QString& serverId) override;
    QMetaObject::Connection observeLanLibrary(
        QObject* context,
        std::function<void(const LanLibrarySnapshot&)> observer) override;

signals:
    void snapshotChanged(const LanLibrarySnapshot& snapshot);

private:
    void onConnectionChanged();
    void publishSnapshot();
    void setStatus(const QString& serverId,
                   const QString& message);
    static LanLibraryServerState presentationState(
        int connectionState);

    ILanConnectionService* m_connections = nullptr;
    LibraryCore* m_library = nullptr;
    LanCatalogClient* m_catalog = nullptr;
    QString m_activeServerId;
    QSet<QString> m_syncingServers;
    QHash<QString, QString> m_statusMessages;
};

#endif // LANLIBRARYRUNTIME_H

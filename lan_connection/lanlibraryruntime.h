#ifndef LANLIBRARYRUNTIME_H
#define LANLIBRARYRUNTIME_H

#include "interface/ILanLibraryService.h"

#include <QHash>
#include <QObject>
#include <QSet>

#include <functional>

enum class LanConnectionState;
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
        const QString& preferredQualityProfile = QStringLiteral("auto"),
        std::function<bool(const QString&)> preferenceWriter = {},
        QObject* parent = nullptr);

    LanLibrarySnapshot lanLibrarySnapshot() const override;
    bool acceptingRequests() const override;
    bool suspendRequests(QObject* owner) override;
    void resumeRequests(QObject* owner) override;
    int pendingOperationCount() const override;
    void cancelPendingOperations() override;
    void startDiscovery() override;
    void addManualAddress(const QString& address) override;
    void setActiveServer(const QString& serverId) override;
    void connectToServer(const QString& serverId) override;
    void pair(const QString& serverId,
              const QString& code,
              bool acceptObservedFingerprint) override;
    void forget(const QString& serverId) override;
    void synchronize(const QString& serverId) override;
    void setPreferredQualityProfile(const QString& profile) override;
    QMetaObject::Connection observeLanLibrary(
        QObject* context,
        std::function<void(const LanLibrarySnapshot&)> observer) override;

signals:
    void snapshotChanged(const LanLibrarySnapshot& snapshot);

private:
    void onConnectionChanged();
    void clearServerSync(const QString& serverId);
    void publishSnapshot();
    void setStatus(const QString& serverId,
                   const QString& message);
    static LanLibraryServerState presentationState(
        int connectionState);

    ILanConnectionService* m_connections = nullptr;
    LibraryCore* m_library = nullptr;
    LanCatalogClient* m_catalog = nullptr;
    QString m_activeServerId;
    QHash<QString, LanConnectionState> m_lastStates;
    QSet<QString> m_syncingServers;
    QHash<QString, QString> m_statusMessages;
    QString m_preferredQualityProfile;
    std::function<bool(const QString&)> m_preferenceWriter;
    QHash<QObject*, QMetaObject::Connection> m_suspensions;
};

#endif // LANLIBRARYRUNTIME_H

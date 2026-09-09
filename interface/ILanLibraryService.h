#ifndef ILANLIBRARYSERVICE_H
#define ILANLIBRARYSERVICE_H

#include "HostMediaTrack.h"

#include <QList>
#include <QMetaObject>
#include <QString>
#include <QStringList>
#include <QtPlugin>

#include <functional>

class QObject;

enum class LanLibraryServerState
{
    Disabled,
    Discovering,
    Discovered,
    Connecting,
    PairingRequired,
    PairingCodeRejected,
    Online,
    Offline,
    ProtocolMismatch,
    CertificateMismatch,
    DeviceRevoked,
    ServerUnavailable
};

struct LanLibraryServer
{
    QString serverId;
    QString displayName;
    QStringList addresses;
    LanLibraryServerState state = LanLibraryServerState::Discovered;
    QString statusMessage;
    QString fingerprint;
    int protocolVersion = 0;
    int trackCount = 0;
};

struct LanLibraryTrack
{
    HostMediaTrack media;
    bool available = false;
    bool favorite = false;
    bool hasLocalSource = false;
    bool hasServerSource = true;
    bool downloadComplete = false;
    QString favoriteSyncState = QStringLiteral("local_only");
};

struct LanLibrarySnapshot
{
    bool enabled = false;
    bool syncing = false;
    QString activeServerId;
    QString statusMessage;
    QString preferredQualityProfile = QStringLiteral("original");
    QList<LanLibraryServer> servers;
    QList<LanLibraryTrack> tracks;
};

class ILanLibraryService
{
public:
    virtual ~ILanLibraryService() = default;

    virtual LanLibrarySnapshot lanLibrarySnapshot() const = 0;
    // Suspensions belong to a plugin instance, not to the shared runtime.
    virtual bool acceptingRequests() const { return false; }
    virtual bool suspendRequests(QObject*) { return false; }
    virtual void resumeRequests(QObject*) {}
    virtual int pendingOperationCount() const { return -1; }
    virtual void cancelPendingOperations() {}
    virtual void startDiscovery() = 0;
    virtual void addManualAddress(const QString& address) = 0;
    virtual void setActiveServer(const QString& serverId) = 0;
    virtual void connectToServer(const QString& serverId) = 0;
    virtual void pair(const QString& serverId,
                      const QString& code,
                      bool acceptObservedFingerprint) = 0;
    virtual void forget(const QString& serverId) = 0;
    virtual void synchronize(const QString& serverId) = 0;
    virtual void setPreferredQualityProfile(const QString& profile) = 0;
    virtual QMetaObject::Connection observeLanLibrary(
        QObject* context,
        std::function<void(const LanLibrarySnapshot&)> observer) = 0;
};

#define ILANLIBRARYSERVICE_IID \
    "com.qtmusic.ILanLibraryService/2.0"
Q_DECLARE_INTERFACE(ILanLibraryService,
                    ILANLIBRARYSERVICE_IID)

Q_DECLARE_METATYPE(LanLibraryServer)
Q_DECLARE_METATYPE(LanLibraryTrack)
Q_DECLARE_METATYPE(LanLibrarySnapshot)

#endif // ILANLIBRARYSERVICE_H

#include "lanlibraryruntime.h"

#include "interface/ILanConnectionService.h"
#include "lancatalogclient.h"
#include "library_core/librarycore.h"

#include <QUrl>
#include <QThread>

#include <algorithm>

namespace
{
QString fingerprintText(const QByteArray& digest)
{
    const QByteArray hex = digest.toHex().toUpper();
    QStringList groups;
    groups.reserve(hex.size() / 2);
    for (qsizetype index = 0; index + 1 < hex.size(); index += 2)
    {
        groups.append(QString::fromLatin1(hex.mid(index, 2)));
    }
    return groups.join(QLatin1Char(':'));
}

QString normalizedQuality(const QString& value)
{
    const QString normalized = value.trimmed().toLower();
    return normalized == QStringLiteral("high")
            || normalized == QStringLiteral("data-saver")
            || normalized == QStringLiteral("original")
            || normalized == QStringLiteral("auto")
        ? normalized
        : QStringLiteral("auto");
}

HostMediaTrack hostTrack(const LibraryTrack& track,
                         const QString& requestedQuality)
{
    HostMediaTrack media;
    media.mediaId = track.assetId;
    media.title = track.title;
    media.artist = track.artist;
    media.album = track.album;
    media.streamUrl = track.sourceUrl;
    media.downloadUrl = track.downloadUrl;
    media.coverUrl = track.coverUrl;
    media.lyricUrl = track.lyricUrl;
    media.quality = track.quality;
    media.requestedQualityProfile = requestedQuality;
    media.durationMs = track.durationMs;
    media.fileSize = track.fileSize;
    media.contentType = track.contentType;
    media.acceptsRanges = track.acceptsRanges;
    media.etag = track.etag;
    media.lastModified = track.lastModified;
    media.versionTag = track.versionTag;
    media.requestContextId = track.requestContextId;
    return media;
}
}

LanLibraryRuntime::LanLibraryRuntime(
    ILanConnectionService* connectionService,
    LibraryCore* libraryCore,
    const QString& preferredQualityProfile,
    std::function<bool(const QString&)> preferenceWriter,
    QObject* parent)
    : QObject(parent)
    , m_connections(connectionService)
    , m_library(libraryCore)
    , m_catalog(connectionService
                    ? new LanCatalogClient(connectionService, 1, this)
                    : nullptr)
    , m_preferredQualityProfile(
          normalizedQuality(preferredQualityProfile))
    , m_preferenceWriter(std::move(preferenceWriter))
{
    qRegisterMetaType<LanLibrarySnapshot>();
    if (m_connections)
    {
        m_connections->observe(this, [this]() {
            onConnectionChanged();
        });
    }
    if (m_catalog)
    {
        connect(m_catalog, &LanCatalogClient::snapshotReady,
                this, [this](const RemoteCatalogSnapshot& snapshot) {
            if (!m_syncingServers.remove(snapshot.serverId)) return;
            QString error;
            const bool applied = m_library
                && m_library->applyRemoteSnapshot(snapshot, &error);
            setStatus(snapshot.serverId,
                      applied
                          ? tr("已同步 %1 首歌曲").arg(snapshot.entries.size())
                          : error);
            publishSnapshot();
        });
        connect(m_catalog, &LanCatalogClient::revisionReady,
                this, [this](const RemoteCatalogRevision& revision) {
            if (!m_syncingServers.remove(revision.serverId)) return;
            QString error;
            const bool applied = m_library
                && m_library->applyRemoteRevision(revision, &error);
            setStatus(revision.serverId,
                      applied
                          ? tr("目录已更新到 revision %1")
                                .arg(revision.targetRevision)
                          : error);
            publishSnapshot();
        });
        connect(m_catalog, &LanCatalogClient::failed,
                this, [this](const QString& serverId,
                             const QString& message) {
            if (!m_syncingServers.remove(serverId)) return;
            setStatus(serverId, message);
            publishSnapshot();
        });
    }
}

LanLibrarySnapshot LanLibraryRuntime::lanLibrarySnapshot() const
{
    LanLibrarySnapshot snapshot;
    snapshot.enabled = m_connections
        && m_library
        && m_library->isReady();
    snapshot.activeServerId = m_activeServerId;
    snapshot.preferredQualityProfile = m_preferredQualityProfile;

    QList<LibraryTrack> projected;
    QString libraryError;
    if (snapshot.enabled)
    {
        projected = m_library->tracks(
            LibraryView::Remote,
            &libraryError);
    }

    QHash<QString, int> trackCounts;
    for (const LibraryTrack& track : projected)
    {
        LanLibraryTrack item;
        item.media = hostTrack(track, m_preferredQualityProfile);
        item.available = track.available;
        item.favorite = track.favorite;
        item.hasLocalSource = track.hasLocalSource;
        item.hasServerSource = track.hasServerSource;
        item.downloadComplete = track.downloadComplete;
        item.favoriteSyncState = track.favoriteSyncState;
        snapshot.tracks.append(item);
        ++trackCounts[track.requestContextId];
    }

    if (m_connections)
    {
        const QList<LanServerCandidate> candidates =
            m_connections->candidates();
        for (const LanServerCandidate& candidate : candidates)
        {
            LanLibraryServer server;
            server.serverId = candidate.serverId;
            server.displayName = candidate.displayName.isEmpty()
                ? candidate.serverId
                : candidate.displayName;
            for (const QUrl& address : candidate.addresses)
            {
                server.addresses.append(
                    address.toString(QUrl::RemovePassword));
            }
            server.state = presentationState(
                static_cast<int>(m_connections->state(candidate.serverId)));
            server.statusMessage = m_statusMessages.value(
                candidate.serverId,
                m_connections->statusMessage(candidate.serverId));
            server.fingerprint = fingerprintText(
                m_connections->observedFingerprint(candidate.serverId));
            server.protocolVersion = candidate.protocolVersion;
            server.trackCount = trackCounts.value(candidate.serverId);
            snapshot.servers.append(server);
        }
    }

    std::sort(snapshot.servers.begin(), snapshot.servers.end(),
              [](const LanLibraryServer& left,
                 const LanLibraryServer& right) {
        if (left.state == LanLibraryServerState::Online
            && right.state != LanLibraryServerState::Online)
        {
            return true;
        }
        if (right.state == LanLibraryServerState::Online
            && left.state != LanLibraryServerState::Online)
        {
            return false;
        }
        return left.displayName.localeAwareCompare(right.displayName) < 0;
    });

    if (snapshot.activeServerId.isEmpty() && !snapshot.servers.isEmpty())
        snapshot.activeServerId = snapshot.servers.first().serverId;
    snapshot.syncing = m_syncingServers.contains(snapshot.activeServerId);
    snapshot.statusMessage = libraryError.isEmpty()
        ? m_statusMessages.value(snapshot.activeServerId)
        : libraryError;
    return snapshot;
}

bool LanLibraryRuntime::acceptingRequests() const
{
    return m_suspensions.isEmpty();
}

bool LanLibraryRuntime::suspendRequests(QObject* owner)
{
    if (!owner || QThread::currentThread() != thread() || owner->thread() != thread()) return false;
    if (!m_suspensions.contains(owner)) {
        m_suspensions.insert(owner, connect(owner, &QObject::destroyed, this, [this, owner] {
            resumeRequests(owner);
        }));
    }
    return true;
}

void LanLibraryRuntime::resumeRequests(QObject* owner)
{
    const auto found = m_suspensions.find(owner);
    if (found == m_suspensions.end()) return;
    disconnect(found.value());
    m_suspensions.erase(found);
    if (acceptingRequests()) onConnectionChanged();
}

int LanLibraryRuntime::pendingOperationCount() const
{
    const int connections = m_connections ? m_connections->pendingOperationCount() : 0;
    if (connections < 0) return -1;
    return connections + (m_catalog ? m_catalog->pendingOperationCount() : 0);
}

void LanLibraryRuntime::cancelPendingOperations()
{
    // Playback and media-cache requests use other clients and are not cancelled.
    if (m_catalog) m_catalog->cancelPendingOperations();
    if (m_connections) m_connections->cancelPendingOperations();
}

void LanLibraryRuntime::startDiscovery()
{
    if (!acceptingRequests()) return;
    if (m_connections)
    {
        m_connections->startDiscovery();
        publishSnapshot();
    }
}

void LanLibraryRuntime::addManualAddress(const QString& address)
{
    if (!acceptingRequests()) return;
    if (m_connections)
    {
        m_connections->addManualAddress(address);
    }
}

void LanLibraryRuntime::setActiveServer(const QString& serverId)
{
    if (!acceptingRequests()) return;
    if (m_activeServerId == serverId)
    {
        return;
    }
    m_activeServerId = serverId;
    publishSnapshot();
}

void LanLibraryRuntime::connectToServer(const QString& serverId)
{
    if (!acceptingRequests()) return;
    if (!m_connections)
    {
        return;
    }
    m_activeServerId = serverId;
    m_connections->connectToServer(serverId);
}

void LanLibraryRuntime::pair(
    const QString& serverId,
    const QString& code,
    bool acceptObservedFingerprint)
{
    if (!acceptingRequests()) return;
    if (m_connections)
    {
        m_activeServerId = serverId;
        m_connections->pair(serverId,
                            code,
                            acceptObservedFingerprint);
    }
}

void LanLibraryRuntime::forget(const QString& serverId)
{
    if (!acceptingRequests()) return;
    if (!m_connections)
    {
        return;
    }
    clearServerSync(serverId);
    m_connections->forget(serverId);
    if (m_library)
    {
        m_library->markRemoteServerOffline(serverId);
    }
    publishSnapshot();
}

void LanLibraryRuntime::clearServerSync(const QString& serverId)
{
    m_statusMessages.remove(serverId);
    if (m_syncingServers.remove(serverId) && m_catalog)
        m_catalog->cancelPendingOperations(serverId);
}

void LanLibraryRuntime::synchronize(const QString& serverId)
{
    if (!acceptingRequests()) return;
    if (!m_catalog || !m_library || !m_library->isReady())
    {
        setStatus(serverId, tr("本地资料库尚未就绪"));
        publishSnapshot();
        return;
    }
    if (!m_connections
        || m_connections->state(serverId) != LanConnectionState::Online)
    {
        setStatus(serverId, tr("服务器尚未可信上线"));
        publishSnapshot();
        return;
    }
    if (m_syncingServers.contains(serverId))
    {
        return;
    }

    m_syncingServers.insert(serverId);
    setStatus(serverId, tr("正在同步远端目录…"));
    QString error;
    const qint64 revision = m_library->remoteCatalogRevision(
        serverId, &error);
    if (!error.isEmpty() || revision <= 0)
    {
        m_catalog->fetchSnapshot(serverId);
    }
    else
    {
        m_catalog->fetchChanges(serverId, revision);
    }
    if (m_syncingServers.contains(serverId)) publishSnapshot();
}

void LanLibraryRuntime::setPreferredQualityProfile(
    const QString& profile)
{
    if (!acceptingRequests()) return;
    const QString normalized = normalizedQuality(profile);
    if (normalized == m_preferredQualityProfile)
    {
        return;
    }
    if (m_preferenceWriter && !m_preferenceWriter(normalized))
    {
        setStatus(m_activeServerId,
                  tr("无法保存局域网播放音质设置"));
        publishSnapshot();
        return;
    }
    m_preferredQualityProfile = normalized;
    publishSnapshot();
}

QMetaObject::Connection LanLibraryRuntime::observeLanLibrary(
    QObject* context,
    std::function<void(const LanLibrarySnapshot&)> observer)
{
    if (!context || !observer)
    {
        return {};
    }
    return connect(this, &LanLibraryRuntime::snapshotChanged,
                   context, std::move(observer));
}

void LanLibraryRuntime::onConnectionChanged()
{
    if (!m_connections)
    {
        publishSnapshot();
        return;
    }
    const QList<LanServerCandidate> candidates =
        m_connections->candidates();
    // A manually added address can be replaced with the server's real ID
    // during discovery. Only retire the old selection when candidates change.
    if (!m_activeServerId.isEmpty() && std::none_of(candidates.cbegin(), candidates.cend(),
            [this](const auto& server) { return server.serverId == m_activeServerId; }))
        m_activeServerId.clear();
    QSet<QString> removed(m_lastStates.keyBegin(), m_lastStates.keyEnd());
    for (const LanServerCandidate& candidate : candidates)
    {
        const QString& id = candidate.serverId;
        removed.remove(id);
        const auto state = m_connections->state(id);
        // Discovery also notifies us when a different server changes.
        if (m_lastStates.contains(id) && m_lastStates.value(id) == state) continue;
        if (state == LanConnectionState::Online && !acceptingRequests()) continue;
        m_lastStates.insert(id, state);
        if (state != LanConnectionState::Online) clearServerSync(id);
        if (state == LanConnectionState::Online)
        {
            if (m_activeServerId.isEmpty())
            {
                m_activeServerId = candidate.serverId;
            }
            synchronize(id);
        }
        else if (state == LanConnectionState::Offline
                 || state == LanConnectionState::ServerUnavailable
                 || state == LanConnectionState::DeviceRevoked
                 || state == LanConnectionState::CertificateMismatch)
        {
            if (m_library)
            {
                m_library->markRemoteServerOffline(candidate.serverId);
            }
        }
    }
    for (const auto& id : removed)
    {
        m_lastStates.remove(id);
        clearServerSync(id);
    }
    publishSnapshot();
}

void LanLibraryRuntime::publishSnapshot()
{
    emit snapshotChanged(lanLibrarySnapshot());
}

void LanLibraryRuntime::setStatus(
    const QString& serverId,
    const QString& message)
{
    if (!serverId.trimmed().isEmpty())
    {
        m_statusMessages.insert(serverId, message);
    }
}

LanLibraryServerState LanLibraryRuntime::presentationState(
    int connectionState)
{
    switch (static_cast<LanConnectionState>(connectionState))
    {
    case LanConnectionState::Disabled:
        return LanLibraryServerState::Disabled;
    case LanConnectionState::Discovering:
        return LanLibraryServerState::Discovering;
    case LanConnectionState::Discovered:
        return LanLibraryServerState::Discovered;
    case LanConnectionState::Connecting:
        return LanLibraryServerState::Connecting;
    case LanConnectionState::PairingRequired:
        return LanLibraryServerState::PairingRequired;
    case LanConnectionState::PairingCodeRejected:
        return LanLibraryServerState::PairingCodeRejected;
    case LanConnectionState::Paired:
    case LanConnectionState::Online:
        return LanLibraryServerState::Online;
    case LanConnectionState::Offline:
        return LanLibraryServerState::Offline;
    case LanConnectionState::ProtocolMismatch:
        return LanLibraryServerState::ProtocolMismatch;
    case LanConnectionState::CertificateMismatch:
        return LanLibraryServerState::CertificateMismatch;
    case LanConnectionState::DeviceRevoked:
        return LanLibraryServerState::DeviceRevoked;
    case LanConnectionState::ServerUnavailable:
        return LanLibraryServerState::ServerUnavailable;
    }
    return LanLibraryServerState::ServerUnavailable;
}

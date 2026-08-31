#include "lanlibrarymodel.h"

#include <algorithm>

void LanLibraryModel::setSnapshot(
    const LanLibrarySnapshot& snapshot)
{
    m_snapshot = snapshot;
    if (m_activeServer.isEmpty())
    {
        m_activeServer = snapshot.activeServerId;
    }
    const bool activeStillExists = std::any_of(
        snapshot.servers.cbegin(), snapshot.servers.cend(),
        [this](const LanLibraryServer& server) {
        return server.serverId == m_activeServer;
    });
    if (!activeStillExists)
    {
        m_activeServer = snapshot.activeServerId;
    }
}

LanLibrarySnapshot LanLibraryModel::snapshot() const
{
    return m_snapshot;
}

void LanLibraryModel::setActiveServer(
    const QString& serverId)
{
    m_activeServer = serverId.trimmed();
}

QString LanLibraryModel::activeServer() const
{
    return m_activeServer;
}

void LanLibraryModel::setSearchText(
    const QString& text)
{
    m_searchText = text.trimmed();
}

QString LanLibraryModel::searchText() const
{
    return m_searchText;
}

void LanLibraryModel::setFavorite(
    const QString& mediaId,
    bool favorite)
{
    for (LanLibraryTrack& track : m_snapshot.tracks)
    {
        if (track.media.mediaId == mediaId)
        {
            track.favorite = favorite;
        }
    }
}

QList<LanLibraryServer> LanLibraryModel::serverRows() const
{
    QList<LanLibraryServer> rows = m_snapshot.servers;
    std::sort(rows.begin(), rows.end(),
              [](const LanLibraryServer& left,
                 const LanLibraryServer& right) {
        const int leftGroup = stateGroup(left.state);
        const int rightGroup = stateGroup(right.state);
        if (leftGroup != rightGroup)
        {
            return leftGroup < rightGroup;
        }
        return left.displayName.localeAwareCompare(right.displayName) < 0;
    });
    return rows;
}

QList<LanLibraryTrack> LanLibraryModel::visibleTracks() const
{
    QList<LanLibraryTrack> tracks;
    const QString needle = m_searchText.toCaseFolded();
    for (const LanLibraryTrack& track : m_snapshot.tracks)
    {
        if (!m_activeServer.isEmpty()
            && track.media.requestContextId != m_activeServer)
        {
            continue;
        }
        const QString searchable = QStringLiteral("%1\n%2\n%3")
            .arg(track.media.title,
                 track.media.artist,
                 track.media.album)
            .toCaseFolded();
        if (!needle.isEmpty() && !searchable.contains(needle))
        {
            continue;
        }
        tracks.append(track);
    }
    return tracks;
}

QString LanLibraryModel::stateText(
    LanLibraryServerState state)
{
    switch (state)
    {
    case LanLibraryServerState::Disabled:
        return QStringLiteral("已禁用");
    case LanLibraryServerState::Discovering:
        return QStringLiteral("正在发现");
    case LanLibraryServerState::Discovered:
        return QStringLiteral("已发现");
    case LanLibraryServerState::Connecting:
        return QStringLiteral("正在连接");
    case LanLibraryServerState::PairingRequired:
        return QStringLiteral("需要配对");
    case LanLibraryServerState::PairingCodeRejected:
        return QStringLiteral("配对码无效");
    case LanLibraryServerState::Online:
        return QStringLiteral("在线");
    case LanLibraryServerState::Offline:
        return QStringLiteral("离线");
    case LanLibraryServerState::ProtocolMismatch:
        return QStringLiteral("协议不兼容");
    case LanLibraryServerState::CertificateMismatch:
        return QStringLiteral("证书已变化");
    case LanLibraryServerState::DeviceRevoked:
        return QStringLiteral("设备已撤销");
    case LanLibraryServerState::ServerUnavailable:
        return QStringLiteral("服务器不可用");
    }
    return QStringLiteral("未知");
}

int LanLibraryModel::stateGroup(
    LanLibraryServerState state)
{
    switch (state)
    {
    case LanLibraryServerState::Online:
        return 0;
    case LanLibraryServerState::PairingRequired:
    case LanLibraryServerState::Connecting:
    case LanLibraryServerState::Discovered:
    case LanLibraryServerState::Discovering:
        return 1;
    case LanLibraryServerState::Offline:
    case LanLibraryServerState::ServerUnavailable:
        return 2;
    default:
        return 3;
    }
}

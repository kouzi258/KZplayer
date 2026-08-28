#include "remotecatalogprojection.h"

#include "librarycore.h"

RemoteCatalogProjection::RemoteCatalogProjection(LibraryCore* library)
    : m_library(library)
{
}

bool RemoteCatalogProjection::applySnapshot(
    const RemoteCatalogSnapshot& snapshot,
    QString* errorMessage) const
{
    if (!m_library)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("远端曲库投影未绑定 LibraryCore");
        }
        return false;
    }
    return m_library->applyRemoteSnapshot(snapshot, errorMessage);
}

bool RemoteCatalogProjection::applyRevision(
    const RemoteCatalogRevision& revision,
    QString* errorMessage) const
{
    if (!m_library)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("远端曲库投影未绑定 LibraryCore");
        }
        return false;
    }
    return m_library->applyRemoteRevision(revision, errorMessage);
}

bool RemoteCatalogProjection::markServerOffline(
    const QString& serverId,
    QString* errorMessage) const
{
    if (!m_library)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("远端曲库投影未绑定 LibraryCore");
        }
        return false;
    }
    return m_library->markRemoteServerOffline(serverId, errorMessage);
}

qint64 RemoteCatalogProjection::storedRevision(
    const QString& serverId,
    QString* errorMessage) const
{
    if (!m_library)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("远端曲库投影未绑定 LibraryCore");
        }
        return -1;
    }
    return m_library->remoteCatalogRevision(serverId, errorMessage);
}

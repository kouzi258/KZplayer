#ifndef REMOTECATALOGPROJECTION_H
#define REMOTECATALOGPROJECTION_H

#include "remotecatalogtypes.h"

class LibraryCore;

class RemoteCatalogProjection final
{
public:
    explicit RemoteCatalogProjection(LibraryCore* library);

    bool applySnapshot(
        const RemoteCatalogSnapshot& snapshot,
        QString* errorMessage = nullptr) const;
    bool applyRevision(
        const RemoteCatalogRevision& revision,
        QString* errorMessage = nullptr) const;
    bool markServerOffline(
        const QString& serverId,
        QString* errorMessage = nullptr) const;
    qint64 storedRevision(
        const QString& serverId,
        QString* errorMessage = nullptr) const;

private:
    LibraryCore* m_library = nullptr;
};

#endif // REMOTECATALOGPROJECTION_H

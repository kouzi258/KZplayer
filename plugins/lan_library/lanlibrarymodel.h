#ifndef LANLIBRARYMODEL_H
#define LANLIBRARYMODEL_H

#include "interface/ILanLibraryService.h"

class LanLibraryModel final
{
public:
    void setSnapshot(const LanLibrarySnapshot& snapshot);
    LanLibrarySnapshot snapshot() const;

    void setActiveServer(const QString& serverId);
    QString activeServer() const;
    void setSearchText(const QString& text);
    QString searchText() const;
    void setFavorite(const QString& mediaId, bool favorite);

    QList<LanLibraryServer> serverRows() const;
    QList<LanLibraryTrack> visibleTracks() const;

    static QString stateText(LanLibraryServerState state);
    static int stateGroup(LanLibraryServerState state);

private:
    LanLibrarySnapshot m_snapshot;
    QString m_activeServer;
    QString m_searchText;
};

#endif // LANLIBRARYMODEL_H

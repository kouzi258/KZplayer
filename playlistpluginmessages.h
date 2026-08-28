#ifndef PLAYLISTPLUGINMESSAGES_H
#define PLAYLISTPLUGINMESSAGES_H

#include "music.h"
#include "playlist_module/playliststore.h"

#include <QList>
#include <QStringList>
#include <QVariantMap>

namespace PlaylistPluginMessages
{

QVariantMap selectMusicPayload(const Music& music);
Music musicFromSelectPayload(const QVariantMap& payload);

QVariantMap importFilesRequestedPayload(const QStringList& paths, int playlistId);
QVariantMap importedFilesPayload(const QStringList& paths, int playlistId);
QStringList pathsFromImportPayload(const QVariantMap& payload);
int playlistIdFromPayload(const QVariantMap& payload);

QVariantMap playRequestedPayload(const QList<PlaylistSong>& songs, int index);
QList<PlaylistSong> songsFromPlayPayload(const QVariantMap& payload);
int playIndexFromPayload(const QVariantMap& payload);

QVariantMap songPayload(const PlaylistSong& song);
PlaylistSong songFromPayload(const QVariantMap& payload);

}

#endif // PLAYLISTPLUGINMESSAGES_H

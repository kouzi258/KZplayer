#ifndef PLUGINEVENTS_H
#define PLUGINEVENTS_H

#include <QString>

namespace PluginEvents {

inline const QString PlaylistSelectMusic = QStringLiteral("playlist.selectMusic");
inline const QString PlaylistImportFilesRequested = QStringLiteral("playlist.importFilesRequested");
inline const QString PlaylistImportedFiles = QStringLiteral("playlist.importedFiles");
inline const QString PlaylistPlayRequested = QStringLiteral("playlist.playRequested");

inline const QString ThemeChanged = QStringLiteral("theme.changed");
inline const QString UserSessionChanged = QStringLiteral("user.session.changed");
inline const QString MusicUploadCompleted = QStringLiteral("music.upload.completed");
inline const QString PluginWidgetCloseRequested = QStringLiteral("plugin.widget.closeRequested");
inline const QString PluginWidgetOpenRequested = QStringLiteral("plugin.widget.openRequested");
inline const QString OnlineSearchRequested = QStringLiteral("online.search.requested");
inline const QString OnlineSearchAccepted = QStringLiteral("online.search.accepted");
inline const QString OnlineFavoriteRequested = QStringLiteral("online.favorite.requested");

}

#endif // PLUGINEVENTS_H

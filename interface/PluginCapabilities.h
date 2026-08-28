#ifndef PLUGINCAPABILITIES_H
#define PLUGINCAPABILITIES_H

#include <QString>

namespace PluginCapabilities {

inline const QString PlaylistManagement =
    QStringLiteral("music.playlist");
inline const QString ThemeSelector =
    QStringLiteral("ui.theme-selector");
inline const QString OnlineMusicSource =
    QStringLiteral("music.online-source");
inline const QString AudioOutput =
    QStringLiteral("media.audio-output");
inline const QString PlaylistLibrary =
    QStringLiteral("library.playlists");

}

#endif // PLUGINCAPABILITIES_H

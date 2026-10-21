#ifndef PLUGINCAPABILITIES_H
#define PLUGINCAPABILITIES_H

#include <QString>

namespace PluginCapabilities {
inline const QString AssistantChat = QStringLiteral("host.assistant-chat");
inline const QString AssistantVoice = QStringLiteral("host.assistant-voice");
inline const QString MusicCommands = QStringLiteral("host.music-commands");
inline const QString MvPlayer = QStringLiteral("media.mv-player");
inline const QString MvLibrary = QStringLiteral("library.mv-videos");
inline const QString HostMediaActions = QStringLiteral("host.media-actions");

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
inline const QString LanLibrary =
    QStringLiteral("network.lan-connection");
inline const QString AccountSession =
    QStringLiteral("network.account-session");
inline const QString UserDataSync =
    QStringLiteral("user-data.sync");
inline const QString ServerAdministration =
    QStringLiteral("server.administration");
inline const QString MusicUpload =
    QStringLiteral("music.upload");
inline const QString MusicTags =
    QStringLiteral("music.tags");

}

#endif // PLUGINCAPABILITIES_H

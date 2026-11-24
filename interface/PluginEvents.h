#ifndef PLUGINEVENTS_H
#define PLUGINEVENTS_H

#include <QString>

namespace PluginEvents {

inline const QString PlaylistSelectMusic = QStringLiteral("playlist.selectMusic");
inline const QString PlaylistImportFilesRequested = QStringLiteral("playlist.importFilesRequested");
inline const QString PlaylistImportedFiles = QStringLiteral("playlist.importedFiles");
inline const QString PlaylistPlayRequested = QStringLiteral("playlist.playRequested");

inline const QString ThemeChanged = QStringLiteral("theme.changed");
// Host-owned reply speech. Speak: ownerId/requestId/text/volume (0..1).
// Cancel/query: ownerId. Status: ownerId/requestId/state/error/pendingCount.
// Only final reply prose is submitted; all synthesis and PCM playback live in the host.
inline const QString AssistantVoiceSpeak = QStringLiteral("assistant.voice.speak");
inline const QString AssistantVoiceCancel = QStringLiteral("assistant.voice.cancel");
inline const QString AssistantVoiceQuery = QStringLiteral("assistant.voice.query");
inline const QString AssistantVoiceStatus = QStringLiteral("assistant.voice.status");
// Pet-owned speech preferences. Configure: enabled/active (bool); settings query
// asks the running pet to publish its current configuration synchronously.
inline const QString AssistantVoiceConfigure = QStringLiteral("assistant.voice.configure");
inline const QString AssistantVoiceSettingsQuery = QStringLiteral("assistant.voice.settings.query");
// Snapshot: sessionId (quint64), playing/seeking (bool), positionMs/durationMs
// (qint64), currentIndex/queueSize (int), title/artist/album (QString).
// Audio: sessionId, rms, peak, bass, beat, confidence (normalized 0..1),
// bands (QVariantList of 8 normalized frequency-band energies, low to high).
// visualBands: optional 32 log-spaced visual energies, soft-compressed 0..1.
// Command: command = toggle | previous | next. All delivered on the GUI thread.
inline const QString MusicPlaybackSnapshot = QStringLiteral("music.playback.snapshot");
inline const QString MusicAudioFrame = QStringLiteral("music.audio.frame");
inline const QString MusicPlaybackCommand = QStringLiteral("music.playback.command");
inline const QString UserSessionChanged = QStringLiteral("user.session.changed");
inline const QString MusicUploadCompleted = QStringLiteral("music.upload.completed");
inline const QString PluginWidgetCloseRequested = QStringLiteral("plugin.widget.closeRequested");
inline const QString PluginWidgetOpenRequested = QStringLiteral("plugin.widget.openRequested");
inline const QString OnlineSearchRequested = QStringLiteral("online.search.requested");
inline const QString OnlineSearchAccepted = QStringLiteral("online.search.accepted");
inline const QString AccountRegistrationRequested = QStringLiteral("account.registration.requested");
inline const QString OnlineFavoriteRequested = QStringLiteral("online.favorite.requested");
inline const QString MvPlaybackRequested = QStringLiteral("mv.playback.requested");
inline const QString MvPlaybackActivated = QStringLiteral("mv.playback.activated");
inline const QString MvAudioRequested = QStringLiteral("mv.audio.requested");

}

#endif // PLUGINEVENTS_H

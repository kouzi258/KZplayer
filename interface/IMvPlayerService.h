#pragma once

#include <QJsonObject>
#include <QMetaObject>
#include <QString>
#include <QtPlugin>
#include <functional>

class QObject;

// GUI-thread service exposed by the MV plugin. Callers must not keep this
// pointer after the plugin is unloaded. Copy snapshots into host-owned
// storage (for example a QJsonDocument serialize/parse round-trip) before unload.
class IMvPlayerService
{
public:
    virtual ~IMvPlayerService() = default;

    // No source URL or filesystem path is exposed. state is lowercase:
    // unavailable/idle/opening/buffering/playing/paused/stopped/ended/error.
    // controlRevision is a decimal string; playbackSessionId is a UUID string
    // for the current source attempt, or empty before a source has been opened.
    // A new admitted control advances the revision; position polling does not.
    // Other keys: title (basename/display label), positionMs/durationMs (number),
    // seekable/muted (bool), volume (0..100), available/hasMedia/fileDialogOpen
    // (bool), and errorCode (VIDEO_PLAYBACK_FAILED in error state, else empty).
    virtual QJsonObject videoState() const = 0;

    // Commands: video.play ({source: string}), video.seek ({positionMs: number}), video.open (file chooser),
    // video.pause, video.resume, video.stop. true means submitted, not played.
    // Observe state after submission to confirm the actual result. error holds
    // a machine code, never a source URL/path. Query status with videoState().
    // play accepts source (nonempty, at most 4096 characters) and optional title (<=256).
    // seek accepts positionMs; other commands require an empty object. Validation failures do not
    // advance controlRevision; a failed VLC source attempt may advance it.
    // pause/resume/stop require an existing media source.
    virtual bool executeVideoCommand(const QString& command,
                                     const QJsonObject& arguments,
                                     QString* error = nullptr) = 0;

    // No initial callback. Notifications are synchronous on the GUI thread;
    // context destruction or plugin destruction disconnects the subscription.
    // Read videoState() in callback. Keep context alive until disconnect/unload.
    virtual QMetaObject::Connection observeVideo(
        QObject* context, std::function<void()> callback) = 0;
};

#define IMVPLAYERSERVICE_IID "org.qtmusic.IMvPlayerService/1.0"
Q_DECLARE_INTERFACE(IMvPlayerService, IMVPLAYERSERVICE_IID)

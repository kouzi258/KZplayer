#ifndef MVVIDEOBACKEND_H
#define MVVIDEOBACKEND_H

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtGui/qwindowdefs.h>

#include <memory>

// All methods, including destruction, must run on the owning GUI thread.
class MvVideoBackend final : public QObject
{
    Q_OBJECT

public:
    enum class State
    {
        Idle,
        Opening,
        Buffering,
        Playing,
        Paused,
        Stopped,
        Ended,
        Error
    };
    Q_ENUM(State)

    explicit MvVideoBackend(QObject* parent = nullptr);
    ~MvVideoBackend() override;

    // Preparing a source does not start playback. Bind a native window first.
    bool open(const QUrl& source);
    void play();
    void pause();
    void stop();
    void seek(qint64 positionMs);
    void setVolume(int volume);
    void setMuted(bool muted);

    // Stops synchronously before rebinding. Call with 0 BEFORE the previous
    // native window is destroyed or reparented, then bind its new winId().
    // The caller restores playback after rebinding, if desired.
    void setVideoOutput(WId windowId);
    void shutdown();

    State state() const;
    QUrl source() const;
    qint64 position() const;
    qint64 duration() const;
    bool isSeekable() const;
    bool isMuted() const;
    bool hasMedia() const;
    int volume() const;
    QString errorString() const;

    static QUrl normalizedSource(const QString& text,
                                 QString* error = nullptr);
    static bool validateSource(const QUrl& source,
                               QString* error = nullptr);

signals:
    void stateChanged(MvVideoBackend::State state);
    void sourceChanged(const QUrl& source);
    void positionChanged(qint64 positionMs);
    void durationChanged(qint64 durationMs);
    void seekableChanged(bool seekable);
    void volumeChanged(int volume);
    void mutedChanged(bool muted);
    void errorOccurred(const QString& message);
    void ended();

private:
    bool ensureInstance();
    void bindVideoOutput();
    void applyAudioPreferences();
    void releasePlayer();
    void poll();
    void publishSnapshot(State state, qint64 positionMs,
                         qint64 durationMs, bool seekable);
    void publishError(const QString& message);

    class Impl;
    std::unique_ptr<Impl> d;
};

#endif // MVVIDEOBACKEND_H

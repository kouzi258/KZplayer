#include "mvvideobackend.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPointer>
#include <QThread>
#include <QTimer>

#include <vlc/vlc.h>

#include <iterator>

namespace
{
struct InstanceDeleter
{
    void operator()(libvlc_instance_t* instance) const
    {
        libvlc_release(instance);
    }
};

struct PlayerDeleter
{
    void operator()(libvlc_media_player_t* player) const
    {
        libvlc_media_player_release(player);
    }
};

struct MediaDeleter
{
    void operator()(libvlc_media_t* media) const
    {
        libvlc_media_release(media);
    }
};

bool failValidation(QString* error, const QString& message)
{
    if (error)
        *error = message;
    return false;
}
}

class MvVideoBackend::Impl
{
public:
    // Declaration order also guarantees the player is released first.
    std::unique_ptr<libvlc_instance_t, InstanceDeleter> instance;
    std::unique_ptr<libvlc_media_player_t, PlayerDeleter> player;
    QTimer* timer = nullptr;
    WId windowId = 0;
    QUrl source;
    State state = State::Idle;
    QString error;
    qint64 position = 0;
    qint64 duration = 0;
    qint64 pendingSeek = -1;
    QElapsedTimer seekClock;
    bool seekSubmitted = false;
    quint64 generation = 0;
    int volume = 70;
    bool muted = false;
    bool seekable = false;
    bool pauseRequested = false;
};

MvVideoBackend::MvVideoBackend(QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Impl>())
{
    d->timer = new QTimer(this);
    d->timer->setInterval(200);
    d->timer->setTimerType(Qt::CoarseTimer);
    connect(d->timer, &QTimer::timeout, this, &MvVideoBackend::poll);
}

MvVideoBackend::~MvVideoBackend()
{
    releasePlayer();
    d->instance.reset();
}

QUrl MvVideoBackend::normalizedSource(const QString& text, QString* error)
{
    if (error)
        error->clear();
    const QString input = text.trimmed();
    if (input.isEmpty())
    {
        failValidation(error, QStringLiteral("请选择本地视频或输入视频流地址。"));
        return {};
    }

    // Treat drive paths and UNC paths as files rather than URL schemes.
    const bool drivePath = input.size() >= 3 && input.at(0).isLetter()
                           && input.at(1) == QLatin1Char(':')
                           && (input.at(2) == QLatin1Char('/')
                               || input.at(2) == QLatin1Char('\\'));
    const QUrl parsed(input, QUrl::StrictMode);
    QUrl source;
    if (drivePath || input.startsWith(QStringLiteral("\\\\"))
        || parsed.scheme().isEmpty())
    {
        source = QUrl::fromLocalFile(QFileInfo(input).absoluteFilePath());
    }
    else
    {
        source = parsed;
    }
    return validateSource(source, error) ? source : QUrl();
}

bool MvVideoBackend::validateSource(const QUrl& source, QString* error)
{
    if (error)
        error->clear();
    if (source.isEmpty() || !source.isValid())
        return failValidation(error, QStringLiteral("视频地址无效。"));

    if (source.isLocalFile())
    {
        const QFileInfo file(source.toLocalFile());
        if (!file.exists() || !file.isFile())
            return failValidation(error, QStringLiteral("本地视频文件不存在。"));
        if (!file.isReadable())
            return failValidation(error, QStringLiteral("无法读取本地视频文件。"));
        return true;
    }

    const QString scheme = source.scheme().toLower();
    const bool datagram = scheme == QStringLiteral("udp")
                          || scheme == QStringLiteral("rtp");
    const bool supported = datagram
        || scheme == QStringLiteral("http") || scheme == QStringLiteral("https")
        || scheme == QStringLiteral("rtsp") || scheme == QStringLiteral("rtsps")
        || scheme == QStringLiteral("rtmp") || scheme == QStringLiteral("rtmps")
        || scheme == QStringLiteral("srt") || scheme == QStringLiteral("tcp");
    if (!supported)
    {
        return failValidation(error, QStringLiteral(
            "不支持此地址协议，请使用 HTTP(S)、RTSP、RTMP、UDP、RTP 或 SRT 视频流。"));
    }
    // VLC accepts udp://@:port and rtp://@:port for a listening socket.
    if (source.host().isEmpty() && !(datagram && source.port() > 0))
        return failValidation(error, QStringLiteral("视频流地址缺少服务器地址。"));
    return true;
}

bool MvVideoBackend::ensureInstance()
{
    if (d->instance)
        return true;
    if (qEnvironmentVariableIsSet("QtMusic_DISABLE_VLC")
        || qEnvironmentVariableIsSet("QT_MUSIC_DISABLE_VLC"))
    {
        publishError(QStringLiteral("VLC 播放内核已禁用。"));
        return false;
    }
    const char* arguments[] = { "--quiet", "--verbose=0", "--no-video-title-show" };
    d->instance.reset(libvlc_new(static_cast<int>(std::size(arguments)), arguments));
    if (!d->instance)
    {
        publishError(QStringLiteral("无法初始化 VLC，请检查 VLC 运行库及 plugins 目录。"));
        return false;
    }
    return true;
}

bool MvVideoBackend::open(const QUrl& source)
{
    Q_ASSERT(QThread::currentThread() == thread());
    QString validationError;
    if (!validateSource(source, &validationError))
    {
        publishError(validationError);
        return false;
    }

    releasePlayer();
    if (!ensureInstance())
        return false;
    const QByteArray location = source.isLocalFile()
        ? QDir::toNativeSeparators(source.toLocalFile()).toUtf8()
        : source.toEncoded(QUrl::FullyEncoded);
    std::unique_ptr<libvlc_media_t, MediaDeleter> media(
        source.isLocalFile()
            ? libvlc_media_new_path(d->instance.get(), location.constData())
            : libvlc_media_new_location(d->instance.get(), location.constData()));
    if (!media)
    {
        publishError(QStringLiteral("VLC 无法打开当前视频资源。"));
        return false;
    }
    if (!source.isLocalFile())
        libvlc_media_add_option(media.get(), ":network-caching=1000");
    d->player.reset(libvlc_media_player_new_from_media(media.get()));
    if (!d->player)
    {
        publishError(QStringLiteral("无法创建 VLC 视频播放器。"));
        return false;
    }
    libvlc_video_set_mouse_input(d->player.get(), 0);
    libvlc_video_set_key_input(d->player.get(), 0);
    bindVideoOutput();
    applyAudioPreferences();
    d->source = source;
    d->error.clear();
    QPointer<MvVideoBackend> guard(this);
    const quint64 generation = d->generation;
    emit sourceChanged(source);
    if (!guard || d->generation != generation)
        return false;
    publishSnapshot(State::Stopped, 0, 0, false);
    return true;
}

void MvVideoBackend::play()
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (!d->player)
    {
        publishError(QStringLiteral("请先打开本地视频或视频流。"));
        return;
    }
    if (!d->windowId)
    {
        publishError(QStringLiteral("视频显示区域尚未就绪。"));
        return;
    }
    d->pauseRequested = false;
    d->error.clear();
    // VLC 3 needs a stopped player before replaying an ended input.
    if (d->state == State::Ended || d->state == State::Error)
        libvlc_media_player_stop(d->player.get());
    if (libvlc_media_player_play(d->player.get()) != 0)
    {
        publishError(QStringLiteral("VLC 无法开始播放，请检查文件或服务器连接。"));
        return;
    }
    d->timer->start();
    publishSnapshot(State::Opening, d->position, d->duration, d->seekable);
}

void MvVideoBackend::pause()
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (!d->player || d->state == State::Idle || d->state == State::Stopped
        || d->state == State::Ended || d->state == State::Error)
        return;
    d->pauseRequested = true;
    // A freshly opened input must start its clock before VLC can seek it.
    // Fullscreen restoration requests play(), seek(), pause() consecutively;
    // pausing immediately here can freeze that input at time zero forever.
    if (d->pendingSeek < 0 && d->state != State::Opening
        && libvlc_media_player_get_state(d->player.get()) == libvlc_Playing)
        libvlc_media_player_set_pause(d->player.get(), 1);
    d->timer->start();
}

void MvVideoBackend::stop()
{
    Q_ASSERT(QThread::currentThread() == thread());
    ++d->generation;
    d->timer->stop();
    d->timer->setInterval(200);
    d->pendingSeek = -1;
    d->pauseRequested = false;
    if (d->player)
        libvlc_media_player_stop(d->player.get());
    publishSnapshot(d->player ? State::Stopped : State::Idle,
                    0, d->duration, false);
}

void MvVideoBackend::seek(qint64 positionMs)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (!d->player)
        return;
    positionMs = qMax<qint64>(0, positionMs);
    if (d->duration > 0)
        positionMs = qMin(positionMs, d->duration);
    d->pendingSeek = positionMs;
    d->seekSubmitted = false;
    d->seekClock.invalidate();
    const libvlc_state_t vlcState = libvlc_media_player_get_state(d->player.get());
    if ((vlcState == libvlc_Playing || vlcState == libvlc_Paused)
        && libvlc_media_player_is_seekable(d->player.get()))
    {
        libvlc_media_player_set_time(d->player.get(), positionMs);
        d->seekSubmitted = true;
        d->seekClock.start();
    }
    // Briefly sample faster so a deferred pause is applied close to the
    // requested position, after VLC's asynchronous seek has actually landed.
    d->timer->setInterval(50);
    publishSnapshot(d->state, positionMs, d->duration, d->seekable);
}

void MvVideoBackend::setVolume(int volume)
{
    Q_ASSERT(QThread::currentThread() == thread());
    volume = qBound(0, volume, 100);
    if (d->volume == volume)
        return;
    d->volume = volume;
    applyAudioPreferences();
    emit volumeChanged(volume);
}

void MvVideoBackend::setMuted(bool muted)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (d->muted == muted)
        return;
    d->muted = muted;
    applyAudioPreferences();
    emit mutedChanged(muted);
}

void MvVideoBackend::applyAudioPreferences()
{
    if (!d->player)
        return;
    // VLC may ignore mute before an audio output exists. Keep its effective
    // volume at zero as well, without losing the user's preferred volume.
    libvlc_audio_set_volume(d->player.get(), d->muted ? 0 : d->volume);
    libvlc_audio_set_mute(d->player.get(), d->muted ? 1 : 0);
}

void MvVideoBackend::bindVideoOutput()
{
    if (!d->player)
        return;
#if defined(Q_OS_WIN)
    libvlc_media_player_set_hwnd(d->player.get(), reinterpret_cast<void*>(d->windowId));
#elif defined(Q_OS_MACOS)
    libvlc_media_player_set_nsobject(d->player.get(), reinterpret_cast<void*>(d->windowId));
#else
    libvlc_media_player_set_xwindow(d->player.get(), static_cast<uint32_t>(d->windowId));
#endif
}

void MvVideoBackend::setVideoOutput(WId windowId)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (d->windowId == windowId)
        return;
    // No asynchronous stop: callers may destroy the old native window as soon
    // as this returns. Avoid VLC callbacks into plugin code during unloading.
    ++d->generation;
    d->timer->stop();
    d->timer->setInterval(200);
    d->pendingSeek = -1;
    d->pauseRequested = false;
    if (d->player)
        libvlc_media_player_stop(d->player.get());
    d->windowId = windowId;
    bindVideoOutput();
    publishSnapshot(d->player ? State::Stopped : State::Idle,
                    0, d->duration, false);
}

void MvVideoBackend::releasePlayer()
{
    ++d->generation;
    d->timer->stop();
    d->timer->setInterval(200);
    d->pendingSeek = -1;
    d->pauseRequested = false;
    if (d->player)
    {
        libvlc_media_player_stop(d->player.get());
        d->player.reset();
    }
}

void MvVideoBackend::shutdown()
{
    Q_ASSERT(QThread::currentThread() == thread());
    releasePlayer();
    d->instance.reset();
    d->windowId = 0;
    d->source = {};
    d->error.clear();
    QPointer<MvVideoBackend> guard(this);
    const quint64 generation = d->generation;
    emit sourceChanged({});
    if (!guard || d->generation != generation)
        return;
    publishSnapshot(State::Idle, 0, 0, false);
}

void MvVideoBackend::poll()
{
    if (!d->player)
        return;
    libvlc_media_player_t* const player = d->player.get();
    libvlc_state_t vlcState = libvlc_media_player_get_state(player);
    bool seekable = libvlc_media_player_is_seekable(player) != 0;
    const qint64 durationMs = qMax<qint64>(0, libvlc_media_player_get_length(player));
    qint64 positionMs = qMax<qint64>(0, libvlc_media_player_get_time(player));
    const bool inputActive = vlcState == libvlc_Playing || vlcState == libvlc_Paused;
    if (d->pendingSeek >= 0 && inputActive)
    {
        if (!seekable)
        {
            // Live inputs can have a clock without allowing a saved position
            // to be restored. Allow a newly started demuxer time to publish
            // its seekability before treating the input as a live stream.
            if (!d->seekClock.isValid())
                d->seekClock.start();
            else if (d->seekClock.elapsed() >= 1000)
                d->pendingSeek = -1;
        }
        else if (!d->seekSubmitted)
        {
            if (durationMs > 0)
                d->pendingSeek = qMin(d->pendingSeek, durationMs);
            libvlc_media_player_set_time(player, d->pendingSeek);
            d->seekSubmitted = true;
            d->seekClock.start();
        }
        else if (qAbs(positionMs - d->pendingSeek) <= 250
                 || d->seekClock.elapsed() >= 5000)
        {
            // A seek is a request, not an acknowledgement. Wait for the real
            // playback clock before applying a pending pause; bound the wait
            // because some demuxers cannot reach every requested timestamp.
            d->pendingSeek = -1;
        }
        if (d->pendingSeek < 0)
            d->timer->setInterval(200);
    }
    if (vlcState == libvlc_Playing && d->state != State::Playing)
        applyAudioPreferences();
    if (d->pauseRequested && d->pendingSeek < 0 && vlcState == libvlc_Playing)
    {
        libvlc_media_player_set_pause(player, 1);
        vlcState = libvlc_media_player_get_state(player);
    }

    State state = d->state;
    switch (vlcState)
    {
    case libvlc_Opening: state = State::Opening; break;
    case libvlc_Buffering: state = State::Buffering; break;
    case libvlc_Playing: state = State::Playing; break;
    case libvlc_Paused: state = State::Paused; break;
    case libvlc_Stopped: state = State::Stopped; break;
    case libvlc_Ended: state = State::Ended; break;
    case libvlc_Error:
        publishError(QStringLiteral("视频播放失败，请检查文件格式、服务器连接或访问权限。"));
        return;
    case libvlc_NothingSpecial: break;
    }
    const bool justEnded = state == State::Ended && d->state != State::Ended;
    if (state == State::Ended || state == State::Stopped)
    {
        d->timer->stop();
        seekable = false;
    }
    QPointer<MvVideoBackend> guard(this);
    const quint64 generation = d->generation;
    publishSnapshot(state, positionMs, durationMs, seekable);
    if (guard && d->generation == generation && justEnded)
        emit ended();
}

void MvVideoBackend::publishSnapshot(State state, qint64 positionMs,
                                   qint64 durationMs, bool seekable)
{
    const bool stateChangedNow = d->state != state;
    const bool positionChangedNow = d->position != positionMs;
    const bool durationChangedNow = d->duration != durationMs;
    const bool seekableChangedNow = d->seekable != seekable;
    d->state = state;
    d->position = positionMs;
    d->duration = durationMs;
    d->seekable = seekable;
    QPointer<MvVideoBackend> guard(this);
    const quint64 generation = d->generation;
    if (stateChangedNow)
        emit stateChanged(state);
    if (!guard || d->generation != generation)
        return;
    if (durationChangedNow)
        emit durationChanged(durationMs);
    if (!guard || d->generation != generation)
        return;
    if (positionChangedNow)
        emit positionChanged(positionMs);
    if (!guard || d->generation != generation)
        return;
    if (seekableChangedNow)
        emit seekableChanged(seekable);
}

void MvVideoBackend::publishError(const QString& message)
{
    d->timer->stop();
    d->timer->setInterval(200);
    d->pendingSeek = -1;
    d->pauseRequested = false;
    if (d->player)
        libvlc_media_player_stop(d->player.get());
    d->error = message;
    QPointer<MvVideoBackend> guard(this);
    const quint64 generation = d->generation;
    publishSnapshot(State::Error, d->position, d->duration, false);
    // Do not include libvlc_errmsg() or source URLs: they can contain tokens.
    if (guard && d->generation == generation)
        emit errorOccurred(message);
}

MvVideoBackend::State MvVideoBackend::state() const { return d->state; }
QUrl MvVideoBackend::source() const { return d->source; }
qint64 MvVideoBackend::position() const { return d->position; }
qint64 MvVideoBackend::duration() const { return d->duration; }
bool MvVideoBackend::isSeekable() const { return d->seekable; }
bool MvVideoBackend::isMuted() const { return d->muted; }
bool MvVideoBackend::hasMedia() const { return d->player != nullptr; }
int MvVideoBackend::volume() const { return d->volume; }
QString MvVideoBackend::errorString() const { return d->error; }

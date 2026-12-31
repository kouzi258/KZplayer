#include "petclipplayer.h"

#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

namespace {
// QMovie's per-frame timer can round ~42 ms up to ~47 ms on Windows.
// Keep its streaming WebP decoder, but schedule the idle frames against one
// clock per loop. Delays come from the same export as the WebP and blink.
void useIdleClock(QMovie* movie)
{
    static const QList<int> delays = [] {
        QFile manifest(QStringLiteral(":/desktop_pet/anim/manifest.json"));
        if (!manifest.open(QIODevice::ReadOnly)) return QList<int>{};
        const auto json = QJsonDocument::fromJson(manifest.readAll()).object();
        const auto idle = json.value("resources").toObject().value("anim/idle.webp").toObject();
        QList<int> result;
        for (const auto value : idle.value("frameDelaysMs").toArray()) {
            const int ms = value.toInt();
            if (ms < 1 || ms > 1000) return QList<int>{};
            result.append(ms);
        }
        return result;
    }();
    if (delays.isEmpty() || delays.size() != movie->frameCount()) return;

    auto* timer = new QTimer(movie);
    timer->setSingleShot(true);
    timer->setTimerType(Qt::PreciseTimer);
    movie->setSpeed(0);
    QObject::connect(timer, &QTimer::timeout, movie, [movie] {
        if (movie->state() == QMovie::Running) movie->jumpToNextFrame();
    });
    QObject::connect(movie, &QMovie::frameChanged, timer,
                     [timer, clock = QElapsedTimer{}, deadline = qint64{0}](int frame) mutable {
        if (!clock.isValid() || frame == 0) {
            clock.start();
            deadline = 0;
        }
        const qint64 now = clock.elapsed();
        const int ms = delays.at(frame);
        // After suspension, restart from this drawing instead of racing
        // through the remaining poses to catch up.
        if (now - deadline > ms / 3) deadline = now;
        deadline += ms;
        timer->start(int(deadline - now));
    });
}
}

namespace DesktopPet {

void PetClipPlayer::dropMovie()
{
    if (auto* previous = m_movie.data()) {
        m_movie = nullptr;
        previous->stop();
        // A transition can be triggered by the old decoder's own last frame.
        previous->deleteLater();
    }
}

void PetClipPlayer::clear()
{
    dropMovie();
    m_settled = false;
    m_danceFile.clear();
}

void PetClipPlayer::play(Action action, bool bottomPeek, const QString& danceFile)
{
    if (m_movie && m_action == action && m_bottomPeek == bottomPeek && m_danceFile == danceFile)
        return;
    clear();
    m_action = action;
    m_bottomPeek = bottomPeek;
    m_danceFile = danceFile;
    if (action == Action::Dance && !danceFile.isEmpty() && startPart(Part::Custom, danceFile))
        return;
    if (startPart(Part::Entry, Animation::clipEntryName(action))) return;
    startPart(Part::Body, bottomPeek ? QStringLiteral("peek-top") : Animation::clipName(action));
}

bool PetClipPlayer::startPart(Part part, const QString& name)
{
    if (name.isEmpty() || m_failed.contains(name)) return false;
    const bool custom = part == Part::Custom;
    const QString path = custom ? name : QStringLiteral(":/desktop_pet/anim/%1.webp").arg(name);
    auto* next = new QMovie(path, custom ? QByteArray() : QByteArray("webp"), this);
    next->setCacheMode(QMovie::CacheNone);
    next->setObjectName(custom ? QStringLiteral("petPreviewDance") : QStringLiteral("petClip-") + name);
    if (!next->isValid()) {
        delete next;
        if (!custom) m_failed.insert(name);
        return false;
    }
    if (name == QStringLiteral("idle")) useIdleClock(next);
    if (custom && !path.startsWith(QStringLiteral(":/desktop_pet/"))) next->setSpeed(75);

    dropMovie();
    m_movie = next;
    m_part = part;
    const bool once = part == Part::Entry || part == Part::Return ||
        (part == Part::Body && !m_bottomPeek && Animation::clipPlaysOnce(m_action));
    connect(next, &QMovie::frameChanged, this, [this, next, once](int frame) {
        if (m_movie != next) return;
        emit frameChanged();
        // Park on the real last frame. Some handlers rewind before finished().
        if (once && next->frameCount() > 1 && frame == next->frameCount() - 1 && m_movie == next)
            finishPart();
    });
    connect(next, &QMovie::finished, this, [this, next] {
        if (m_movie == next) finishPart();
    });
    connect(next, &QMovie::error, this, [this, next, name, custom](QImageReader::ImageReaderError) {
        if (m_movie != next) return;
        // A damaged later frame can emit both error and finished. Detach the
        // failed decoder first so finished cannot restart it indefinitely.
        dropMovie();
        if (custom && startPart(Part::Body, Animation::clipName(m_action))) return;
        if (!custom) m_failed.insert(name);
        m_settled = true;
        emit landed();
    });
    // Starting a pre-seeked movie skips frame zero.
    next->start();
    return true;
}

void PetClipPlayer::finishPart()
{
    if (!m_movie || m_settled) return;
    if (m_part == Part::Entry) {
        if (startPart(Part::Body, Animation::clipName(m_action))) return;
    } else if (m_part == Part::Body && !m_bottomPeek && Animation::clipPlaysOnce(m_action)) {
        if (startPart(Part::Return, Animation::clipReturnName(m_action))) return;
    } else if (m_part != Part::Return) {
        if (m_part == Part::Body && startPart(Part::Loop, Animation::clipLoopName(m_action)))
            return;
        m_movie->start();
        return;
    }
    // Stay on the final standing pose, including the end of a recovery.
    m_settled = true;
    m_movie->setPaused(true);
    emit landed();
}

}

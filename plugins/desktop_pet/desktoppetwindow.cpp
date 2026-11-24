#include "desktoppetwindow.h"
#include "stickerpopup.h"
#include "petchatpopup.h"
#include "interface/PetReplyActions.h"

#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QMenu>
#include <QMouseEvent>
#include <QMovie>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QSignalBlocker>
#include <QWheelEvent>
#include <cmath>

using DesktopPet::Action;
using DesktopPet::Sticker;

namespace {
/// Which face an action puts on, if any. Actions left out keep their spoken
/// line, so the expressions read as a reaction to something rather than as a
/// wall of pictures every time the pet does anything at all.
/// `Cry` has no automatic trigger on purpose: there is no event in this app that
/// would honestly make her cry, so it stays a deliberate choice from the menu.
bool stickerForAction(Action action, Sticker* out)
{
    switch (action) {
    case Action::Pet:  *out = Sticker::Happy;     return true;
    case Action::Feed: *out = Sticker::Joy;       return true;
    case Action::Play: *out = Sticker::Surprised; return true;
    case Action::Sing: *out = Sticker::Happy;     return true;
    case Action::Sleep: *out = Sticker::Sad;      return true;
    case Action::Wake: *out = Sticker::Surprised; return true;
    case Action::Drag: *out = Sticker::Angry;     return true;
    default: return false;
    }
}

/// How long the pause reaction owns the pet. The wind-down is 43 frames of 24 fps
/// footage, which nominally reads as 1.79 s, but measured playback runs about 15%
/// long: QMovie advances an animated WebP on a timer that rounds up to the system
/// timer tick, so it lands near 48 ms a frame instead of 42 (measured at 3895 ms
/// for 81 frames). Sizing this from frames / fps would cut the ending off. The
/// remaining ~0.6 s is a beat of stillness on the landing pose before it is handed
/// back, which is also what makes the landing readable rather than a frame that
/// flies past on the way to idle.
///
/// The clip itself no longer carries trailing still frames -- the generator kept
/// rendering for 76 frames after the motion stopped, and those have been cut. The
/// hold is what keeps her on the landing, so the frames would only have cost bytes.
constexpr double kDanceEndSeconds = 2.7;

/// How long an idle gesture owns the pet. All of them are 121 frames played
/// once, so the same measured-playback arithmetic applies: at ~48 ms a frame
/// that is 5.81 s, and the remaining ~0.6 s is the beat she spends parked on the
/// last drawing before it is handed back.
///
/// Parking is safe here in a way it was not for the dance: every gesture settles
/// before its last frame (measured: the final 12 frames of each clip are already
/// still), so the hold is looking at a pose she came to rest in, not at a frame
/// that happened to be last.
///
constexpr double kGestureSeconds = 6.4;

}

DesktopPetWindow::DesktopPetWindow(QWidget* parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
    setObjectName(QStringLiteral("desktopPetWindow"));
    setWindowTitle(QStringLiteral("鲸鱼娘 · QtMusic 桌宠"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_QuitOnClose, false);
    setCursor(Qt::OpenHandCursor);
    setToolTip(QStringLiteral("单击摸摸 · 双击聊天 · 拖到左/右/下边缘收起 · 点击探头返回 · 右键菜单"));
    for (const auto action : {Action::Idle, Action::Dance, Action::Pet, Action::Feed,
                             Action::Play, Action::Drag, Action::Sleep, Action::Wake, Action::Welcome}) {
        const QString sheet = DesktopPet::Animation::sheetName(action);
        m_sheets.insert(sheet, QPixmap(QStringLiteral(":/desktop_pet/%1.png").arg(sheet)));
    }
    setPetSize(m_size);
    m_sticker = new StickerPopup(this);
    m_chat = new PetChatPopup(this);
    qApp->installEventFilter(this);
    connect(m_chat, &PetChatPopup::actionRequested, this, [this](const QString& name, bool heartbeat) {
        if (!isVisible() || m_pressed || m_dockEdge != DockEdge::None ||
            (heartbeat && m_animation.playing()) || !petReplyActions().contains(name) || name == "none") return;
        if (name == "welcome") { perform(Action::Welcome, -1, false, true); return; }
        if (name == "pet") { perform(Action::Pet, -1, false, true); return; }
        if (name == "dance") { perform(Action::Dance, -1, false, true); return; }
        if (name == "sing") { perform(Action::Sing, -1, false, true); return; }
        for (const auto gesture : DesktopPet::allGestures())
            if (DesktopPet::Animation::clipName(gesture) == name) { perform(gesture, -1, false, true); return; }
    });
    m_timer.setInterval(33);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &DesktopPetWindow::tick);
    m_clickTimer.setSingleShot(true);
    connect(&m_clickTimer, &QTimer::timeout, this, [this] {
        perform(action() == Action::Sleep ? Action::Wake : Action::Pet);
    });
    connect(qApp, &QGuiApplication::screenAdded, this, [this](QScreen* screen) {
        watchScreen(screen);
        keepOnScreen();
    });
    connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen* removed) {
        if (m_dockScreen == removed) m_dockScreen = nullptr;
        keepOnScreen();
    });
    for (auto* screen : QGuiApplication::screens()) watchScreen(screen);
    resetPosition();
}

void DesktopPetWindow::watchScreen(QScreen* screen)
{
    connect(screen, &QScreen::availableGeometryChanged, this, [this] { keepOnScreen(); });
}

void DesktopPetWindow::setPlayback(quint64 session, bool playing, const QString& title)
{
    if (playing) m_chat->cancelIdleHeartbeat();
    // Read before the state change: afterwards `action()` no longer reports the
    // dance, so this is the only chance to tell "stopped dancing" from "was
    // doing something else when the music stopped".
    const Action before = action();
    const bool wasPlaying = m_animation.playing();
    if (playing && m_autonomousGesture && m_dockEdge == DockEdge::None) {
        m_animation.cancelInteract();
        m_autonomousGesture = false;
    }
    m_animation.setPlayback(session, playing);
    syncWalkDirection();
    m_title = title;
    if (m_dockEdge != DockEdge::None) return; // Stay tucked away even when music changes.
    // Only the host knows whether the transport actually moved -- a menu
    // command can land on a player that refuses. So the reaction
    // is driven by the state change reported here, not by the gesture.
    const bool changed = playing != wasPlaying;
    // Stopping the music while she is dancing gets the wind-down instead of a
    // mood sticker: the movement is the reaction, and popping "哀" on top of it
    // would be the same event said twice. She has to have been dancing for that
    // to be the honest answer -- pausing while she is being petted is not a
    // dance ending. A dance animation the user supplied is left out too: the
    // bundled wind-down is drawn in the built-in character's style and would be
    // a jarring art swap.
    const bool windDown = changed && !playing && before == Action::Dance && m_movie.isNull();
    if (windDown) m_animation.interact(Action::DanceEnd, kDanceEndSeconds);
    syncMovie();
    syncClip();
    update();
    if (!changed || windDown) return;
    showSticker(playing ? Sticker::Joy : Sticker::Sad);
}

void DesktopPetWindow::setAudio(quint64 session, double rms, double bass, double beat, double confidence)
{
    m_animation.setAudio(session, rms, bass, beat, confidence);
}

void DesktopPetWindow::setDanceEnabled(bool enabled)
{
    m_danceEnabled = enabled;
    m_animation.setDanceEnabled(enabled);
    syncMovie();
    syncClip();
    emit danceEnabledChanged(enabled);
}

void DesktopPetWindow::setPetSize(int size)
{
    const QPoint bottom = geometry().bottomRight();
    m_size = qBound(120, size, 360);
    setFixedSize(m_size + 80, m_size + 112);
    if (isVisible()) move(bottom - QPoint(width() - 1, height() - 1));
    keepOnScreen();
    emit sizeChanged(m_size);
}

void DesktopPetWindow::setVoiceEnabled(bool enabled)
{
    if (m_voiceEnabled == enabled) return;
    m_voiceEnabled = enabled;
    emit voiceEnabledChanged(enabled);
}

void DesktopPetWindow::setAutoWalkEnabled(bool enabled)
{
    if (m_autoWalkEnabled == enabled) return;
    m_autoWalkEnabled = enabled;
    if (!enabled) stopAutonomousWalk();
    emit autoWalkEnabledChanged(enabled);
}

void DesktopPetWindow::setPointerInteractionEnabled(bool enabled)
{
    if (m_pointerInteractionEnabled == enabled) return;
    m_pointerInteractionEnabled = enabled;
    emit pointerInteractionEnabledChanged(enabled);
}

void DesktopPetWindow::setAlwaysOnTop(bool enabled)
{
    const bool visible = isVisible();
    setWindowFlag(Qt::WindowStaysOnTopHint, enabled);
    if (m_chat) m_chat->setWindowFlag(Qt::WindowStaysOnTopHint, enabled);
    if (visible) show();
}

void DesktopPetWindow::setChatCapabilityObject(QObject* capability)
{
    m_chat->setCapabilityObject(capability);
}

bool DesktopPetWindow::loadDanceClip(const QString& path, QString* error)
{
    if (path.isEmpty()) {
        delete m_movie.data();
        m_movie = nullptr;
        update();
        return true;
    }
    QImageReader reader(path);
    const QSize dimensions = reader.size();
    const QByteArray fmt = reader.format().toLower();
    const bool supported = fmt == "gif" || fmt == "webp";
    if (!QFileInfo(path).isFile() || QFileInfo(path).size() > 20 * 1024 * 1024
        || !supported || !dimensions.isValid()
        || dimensions.width() > 2048 || dimensions.height() > 2048) {
        if (error) *error = QStringLiteral("请选择不超过 20 MB、2048 × 2048 的有效 GIF 或 WebP 动图。");
        return false;
    }
    auto* movie = new QMovie(path, fmt, this);
    movie->setObjectName(QStringLiteral("petDanceMovie"));
    movie->setCacheMode(QMovie::CacheNone);
    if (!movie->isValid() || !movie->jumpToFrame(0)) {
        delete movie;
        if (error) *error = QStringLiteral("无法读取这张 GIF，请选择其他文件。");
        return false;
    }
    delete m_movie.data();
    m_movie = movie;
    connect(movie, &QMovie::frameChanged, this, qOverload<>(&QWidget::update));
    connect(movie, &QMovie::finished, this, [this] {
        if (m_movie && isVisible() && action() == Action::Dance) m_movie->start();
    });
    connect(movie, &QMovie::error, this, [this](QImageReader::ImageReaderError) {
        if (!m_movie) return;
        m_movie->stop();
        m_movie->deleteLater();
        m_movie = nullptr;
        say(QStringLiteral("动图读取失败，已恢复鲸鱼娘动作"));
    });
    syncMovie();
    syncClip();
    return true;
}

void DesktopPetWindow::resetPosition()
{
    if (m_dockEdge != DockEdge::None) undock();
    auto* screen = QGuiApplication::primaryScreen();
    if (!screen) return;
    const QRect area = screen->availableGeometry();
    move(area.right() - width() - 24, area.bottom() - height() - 12);
    keepOnScreen();
    emit placementChanged();
}

void DesktopPetWindow::keepOnScreen()
{
    if (m_dockEdge != DockEdge::None) { placeDocked(); return; }
    QScreen* screen = QGuiApplication::screenAt(geometry().center());
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;
    const QRect area = screen->availableGeometry();
    move(qBound(area.left(), x(), qMax(area.left(), area.right() - width() + 1)),
         qBound(area.top(), y(), qMax(area.top(), area.bottom() - height() + 1)));
}

void DesktopPetWindow::dockToEdge(DockEdge edge)
{
    if (edge == DockEdge::None) { undock(); return; }
    if (m_dockEdge == DockEdge::None) m_positionBeforeDock = pos();
    m_dockScreen = QGuiApplication::screenAt(geometry().center());
    if (!m_dockScreen) m_dockScreen = QGuiApplication::primaryScreen();
    if (!m_dockScreen) return;
    m_dockEdge = edge;
    m_autonomousGesture = false;
    m_transitionFrame = {};
    m_transitionRemaining = 0;
    m_clickTimer.stop();
    hideSticker();
    m_chat->cancelIdleHeartbeat();
    m_chat->close();
    m_messageSeconds = 0;
    releaseClips();
    m_animation.interact(edge == DockEdge::Left ? Action::PeekSideLeft
                         : edge == DockEdge::Right ? Action::PeekSideRight : Action::Peek, 3600);
    syncWalkDirection();
    placeDocked();
    syncMovie();
    syncClip();
    update();
    emit placementChanged();
}

void DesktopPetWindow::placeDocked()
{
    if (!m_dockScreen) m_dockScreen = QGuiApplication::primaryScreen();
    if (!m_dockScreen) return;
    const QRect area = m_dockScreen->availableGeometry();
    // The window becomes only the visible peek. There is no transparent full-size hitbox
    // over the user's work, and the cut side of the art sits exactly on the screen edge.
    const QString stem = m_dockEdge == DockEdge::Bottom ? QStringLiteral("peek-top")
        : DesktopPet::Animation::clipName(action());
    const QSize canvas = QImageReader(QStringLiteral(":/desktop_pet/anim/%1.webp").arg(stem)).size();
    if (canvas.isValid())
        setFixedSize(qMax(1, qRound(m_size * canvas.width() / 320.0)),
                     qMax(1, qRound(m_size * canvas.height() / 320.0)));
    const int xPos = m_dockEdge == DockEdge::Left ? area.left()
                     : m_dockEdge == DockEdge::Right ? area.right() - width() + 1
                     : qBound(area.left(), x(), qMax(area.left(), area.right()-width()+1));
    const int yPos = m_dockEdge == DockEdge::Bottom ? area.bottom() - height() + 1
        : qBound(area.top(), y(), qMax(area.top(), area.bottom()-height()+1));
    move(xPos,yPos);
}

void DesktopPetWindow::undock()
{
    if (m_dockEdge == DockEdge::None) return;
    m_dockEdge = DockEdge::None;
    releaseClips();
    setFixedSize(m_size+80,m_size+112);
    move(m_positionBeforeDock);
    keepOnScreen();
    m_animation.interact(Action::Welcome,1.4);
    m_idleSchedule.reset();
    syncClip();
    update();
    emit placementChanged();
}

void DesktopPetWindow::dockAfterDrag()
{
    const QRect area = walkArea();
    if (!area.isValid()) return;
    constexpr int snap = 18;
    if (geometry().bottom() >= area.bottom()-snap) dockToEdge(DockEdge::Bottom);
    else if (x() <= area.left()+snap) dockToEdge(DockEdge::Left);
    else if (geometry().right() >= area.right()-snap) dockToEdge(DockEdge::Right);
}

void DesktopPetWindow::say(const QString& message)
{
    // One picture or one line, never both. The sticker is drawn over exactly the
    // corner of the window the bubble occupies, so leaving both on screen is
    // simply unreadable.
    hideSticker();
    m_message = message;
    m_messageSeconds = 3.5;
    update();
}

bool DesktopPetWindow::showSticker(Sticker sticker)
{
    const QString name = DesktopPet::stickerName(sticker);
    if (name.isEmpty() || !m_sticker) return false;
    auto it = m_stickers.find(name);
    if (it == m_stickers.end())
        it = m_stickers.insert(
            name, QPixmap(QStringLiteral(":/desktop_pet/stickers/%1.png").arg(name)));
    if (it->isNull()) return false;

    // The bubble yields to the sticker rather than the other way round: this is
    // called as a reaction, so the picture is the thing the user just asked for.
    m_message.clear();
    m_messageSeconds = 0.0;

    // Sized against the pet so an enlarged companion gets an enlarged reaction,
    // capped so a 360 px pet does not put a 380 px head on screen.
    const int side = qBound(140, int(m_size * 1.05), 360);
    // Anchor just above the crown of her head, not above the window: the window
    // carries a permanent band above the sprite that belongs to the speech
    // bubble, and a sticker placed against the window edge would float away.
    const QPoint anchor = mapToGlobal(
        QPoint(width() / 2, qMax(6, height() - 25 - m_size - 6)));
    m_sticker->showSticker(*it, side, anchor);
    update();
    return true;
}

void DesktopPetWindow::hideSticker()
{
    if (m_sticker && m_sticker->active()) m_sticker->hideSticker();
}

bool DesktopPetWindow::stickerVisible() const
{
    return m_sticker && m_sticker->active();
}

void DesktopPetWindow::perform(Action action, double seconds, bool userInitiated, bool replyReaction)
{
    if (action == Action::PeekSideLeft) { dockToEdge(DockEdge::Left); return; }
    if (action == Action::PeekSideRight) { dockToEdge(DockEdge::Right); return; }
    if (m_dockEdge != DockEdge::None) undock();
    if (action == this->action()) releaseClips();
    m_autonomousGesture = !userInitiated && !replyReaction;
    if (userInitiated) m_idleSchedule.reset();
    // Every hold below is sized against *measured playback*, not against frames
    // divided by frame rate: QMovie advances an animated WebP on the system timer
    // tick and runs about 15% slow. The wind-down is the one where that matters,
    // because it is the only clip here that stops on a specific drawing -- a hold
    // that ends before the clip does hands back to the idle sheet mid-settle.
    double hold = 2.5;
    switch (action) {
    case Action::Sleep: hold = 3600; break;
    case Action::Dance: hold = 6.0; break;
    // One pass of the settle (3.9 s measured, 3.38 s nominal) plus the beat it
    // stands on afterwards. It is a reaction, not a state, so asking for it again
    // replays the unwind rather than holding anything.
    case Action::DanceEnd: hold = kDanceEndSeconds; break;
    // The walking and singing clips run 3.4 s, so the reaction is held for two
    // passes instead of stopping mid-stride.
    case Action::WalkLeft: case Action::WalkRight: case Action::Sing: hold = 6.8; break;
    // Seated/prone gestures include a separate drawn recovery before returning to idle.
    case Action::Peek: case Action::SitIdle: case Action::Nod: case Action::Stretch:
    case Action::Yawn: case Action::Think: case Action::Startled: case Action::Cheer:
    case Action::Stomp: case Action::Tumble:
    case Action::PeekSideLeft: case Action::PeekSideRight: hold = kGestureSeconds; break;
    default: break;
    }
    if (action == Action::SitIdle || action == Action::Tumble || action == Action::Peek) hold = 10.0;
    m_animation.interact(action, seconds > 0.0 ? seconds : hold, userInitiated, replyReaction);
    syncWalkDirection();
    Sticker face = Sticker::Happy;
    const bool hasSticker = stickerForAction(action, &face);
    if (!hasSticker && userInitiated) {
    switch (action) {
    case Action::Dance: say(QStringLiteral("舞蹈试玩 · 一起摇摆！")); break;
    case Action::WalkLeft: case Action::WalkRight: say(QStringLiteral("走两步给你看～")); break;
    // The wind-down is the answer to the music stopping, so it is the one thing
    // she does without announcing it -- a line here would talk over the pause.
    case Action::DanceEnd: break;
    // Idle gestures are her own business, not a reaction to anything the user
    // did. A greeting line on top of them would be the pet talking over herself.
    case Action::Peek: case Action::SitIdle: case Action::Nod: case Action::Stretch:
    case Action::Yawn: case Action::Think: case Action::Startled: case Action::Cheer:
    case Action::Stomp: case Action::Tumble:
    case Action::PeekSideLeft: case Action::PeekSideRight: break;
    default: say(QStringLiteral("你好呀，我是你的小鲸鱼～")); break;
    }
    }
    syncMovie();
    syncClip();
    if (hasSticker && userInitiated) showSticker(face);
}

void DesktopPetWindow::syncMovie()
{
    if (!m_movie) return;
    if (isVisible() && action() == Action::Dance) {
        if (m_movie->state() != QMovie::Running) m_movie->start();
        m_movie->setSpeed(75);
    } else {
        m_movie->stop();
    }
}

QPixmap DesktopPetWindow::spriteFor(int frame) const
{
    const QPixmap sheet = m_sheets.value(DesktopPet::Animation::sheetName(action()));
    const int frames = DesktopPet::Animation::frameCount(action());
    if (sheet.isNull() || frames <= 0) return {};
    const int frameWidth = sheet.width() / frames;
    return sheet.copy(qBound(0, frame, frames - 1) * frameWidth, 0, frameWidth, sheet.height());
}

QPixmap DesktopPetWindow::currentSprite() const
{
    if (m_movie && action() == Action::Dance && !m_movie->currentPixmap().isNull())
        return m_movie->currentPixmap();
    if (const QMovie* clip = activeClip(); clip && !clip->currentPixmap().isNull())
        return clip->currentPixmap();
    return spriteFor(m_animation.pose().to);
}

QMovie* DesktopPetWindow::activeClip() const
{
    const Action current = action();
    // A dance animation the user picked by hand replaces the bundled clip.
    if (current == Action::Dance && m_movie) return m_movie.data();
    if (m_clipEntry) return m_clipEntry.data();
    if (m_clipReturn) return m_clipReturn.data();
    if (m_clipInLoop) return m_clipLoop.data();
    return m_clips.value(int(current)).data();
}

QMovie* DesktopPetWindow::createClip(const QString& stem)
{
    if (stem.isEmpty()) return nullptr;
    if (m_clipFailed.contains(stem)) return nullptr;
    auto* movie = new QMovie(QStringLiteral(":/desktop_pet/anim/%1.webp").arg(stem),
                             QByteArray("webp"), this);
    movie->setObjectName(QStringLiteral("petClip-") + stem);
    // Do not pre-seek frame 0: QMovie::start() advances from that decoded frame
    // directly to frame 1. Let start() decode/present the first frame itself so
    // a one-shot reaction preserves the complete source timeline.
    if (!movie->isValid()) {
        delete movie;
        m_clipFailed.insert(stem);
        return nullptr;
    }
    connect(movie, &QMovie::frameChanged, this, qOverload<>(&QWidget::update));
    return movie;
}

void DesktopPetWindow::releaseClips()
{
    releaseRecoveryClips();
    for (auto it = m_clips.begin(); it != m_clips.end();) {
        if (auto* clip = it->data()) { clip->stop(); clip->deleteLater(); }
        it = m_clips.erase(it);
    }
    if (auto* loop = m_clipLoop.data()) { loop->stop(); loop->deleteLater(); }
    m_clipLoop = nullptr;
    m_clipInLoop = false;
    m_clipSettled = false;
}

void DesktopPetWindow::releaseRecoveryClips()
{
    for (auto* movie : {m_clipEntry.data(), m_clipReturn.data()}) {
        if (movie) { movie->stop(); movie->deleteLater(); }
    }
    m_clipEntry = nullptr;
    m_clipReturn = nullptr;
}

void DesktopPetWindow::startEntryClip()
{
    const Action owner = action();
    QMovie* entry = createClip(DesktopPet::Animation::clipEntryName(owner));
    if (!entry) return; // Optional artwork failure still permits the main action.
    m_clipEntry = entry;
    auto finish = [this, owner, entry] {
        if (action() != owner || entry != m_clipEntry.data()) return;
        entry->stop();
        m_clipEntry = nullptr;
        entry->deleteLater();
        syncClip();
    };
    connect(entry, &QMovie::frameChanged, this, [entry, finish] {
        if (entry->frameCount() > 1 && entry->currentFrameNumber() == entry->frameCount() - 1)
            finish();
    });
    connect(entry, &QMovie::finished, this, finish);
}

void DesktopPetWindow::finishBodyClip()
{
    if (m_clipReturn || m_clipSettled) return;
    const Action owner = action();
    if (auto* body = m_clips.value(int(owner)).data()) body->setPaused(true);
    QMovie* recovery = createClip(DesktopPet::Animation::clipReturnName(owner));
    if (!recovery) { m_clipSettled = true; return; }
    m_clipReturn = recovery;
    auto finish = [this, owner, recovery] {
        if (action() != owner || recovery != m_clipReturn.data()) return;
        recovery->setPaused(true);
        m_clipSettled = true;
    };
    connect(recovery, &QMovie::frameChanged, this, [recovery, finish] {
        if (recovery->frameCount() > 1 && recovery->currentFrameNumber() == recovery->frameCount() - 1)
            finish();
    });
    connect(recovery, &QMovie::finished, this, finish);
    if (isVisible()) recovery->start();
}

void DesktopPetWindow::startLoopClip()
{
    const Action current = action();
    m_clipInLoop = true;
    m_clipSettled = false;
    if (auto* entrance = m_clips.value(int(current)).data()) entrance->stop();
    QMovie* loop = m_clipLoop.data();
    if (!loop) {
        loop = createClip(DesktopPet::Animation::clipLoopName(current));
        if (!loop) { m_clipInLoop = false; return; }
        connect(loop, &QMovie::finished, this, [this, loop] {
            if (isVisible() && loop == m_clipLoop.data() && m_clipInLoop) loop->start();
        });
        m_clipLoop = loop;
    }
    if (isVisible()) loop->start();
}

void DesktopPetWindow::syncClip()
{
    const Action current = action();
    const int key = int(current);
    const QString stem = m_dockEdge == DockEdge::Bottom ? QStringLiteral("peek-top")
                                                      : DesktopPet::Animation::clipName(current);
    const bool hasClip = !stem.isEmpty()
                      && !m_clipFailed.contains(stem)
                      && !(current == Action::Dance && m_movie);

    // Release clips belonging to any other action. A decoded clip holds its
    // whole frame set, so keeping all eight resident would cost hundreds of
    // megabytes for a pet that only ever plays one at a time.
    for (auto it = m_clips.begin(); it != m_clips.end();) {
        if (it.key() != key) {
            if (auto* clip = it->data()) { clip->stop(); clip->deleteLater(); }
            it = m_clips.erase(it);
        } else {
            ++it;
        }
    }
    if (!hasClip) {
        releaseClips();
        return;
    }
    if (!m_clips.value(key).data()) {
        releaseRecoveryClips();
        // The action changed, so any loop from the previous one is meaningless.
        if (m_clipLoop) { m_clipLoop->stop(); m_clipLoop->deleteLater(); m_clipLoop = nullptr; }
        m_clipInLoop = false;
        m_clipSettled = false;
        QMovie* entrance = createClip(stem);
        if (!entrance) return;
        const int owner = key;
        if (DesktopPet::Animation::clipPlaysOnce(current)) {
            // Stop it *on* the last drawing. Letting it run out and trusting
            // whatever the movie shows afterwards is not safe: what a finished
            // movie reports as its current frame is the handler's business, and
            // for a wind-down that ends on a landing pose a rewind to frame 0
            // would snap her straight back into the move she is leaving.
            connect(entrance, &QMovie::frameChanged, this, [this, owner, entrance] {
                if (!isVisible() || int(action()) != owner) return;
                if (entrance != m_clips.value(owner).data()) return;
                // A single-drawing clip has no last frame to stop on; the
                // finished() fallback below covers that case.
                if (entrance->frameCount() <= 1) return;
                if (entrance->currentFrameNumber() < entrance->frameCount() - 1) return;
                finishBodyClip();
            });
        }
        connect(entrance, &QMovie::finished, this, [this, owner, entrance] {
            if (!isVisible() || int(action()) != owner) return;
            if (entrance != m_clips.value(owner).data()) return;
            // A one-shot clip has already said what it had to say: restarting it
            // would make the wind-down loop like dancing. The handler above
            // normally stops it a frame earlier, so this is the fallback for a
            // clip whose last frame never gets reported as current.
            if (DesktopPet::Animation::clipPlaysOnce(action())) {
                finishBodyClip();
                return;
            }
            if (DesktopPet::Animation::clipLoopName(action()).isEmpty()) entrance->start();
            else startLoopClip();
        });
        m_clips.insert(key, entrance);
        startEntryClip();
    }
    QMovie* shown = activeClip();
    if (!shown) return;
    if (isVisible()) {
        if (shown->state() != QMovie::Running && !m_clipSettled) shown->start();
    } else {
        shown->stop();
    }
}

void DesktopPetWindow::tick()
{
    const double dt = qMin(0.15, m_elapsed.restart() / 1000.0);
    if (m_dockEdge != DockEdge::None) {
        // QMovie has its own clock. Freeze the behaviour override while tucked away so
        // a long work session cannot expire it and expose a full body in the tiny window.
        syncClip();
        update();
        return;
    }
    const bool occupied = m_pressed || m_chat->isVisible() || m_chat->replyBusy() ||
                          (m_menu && m_menu->isVisible());
    if (occupied || m_pointerInside) stopAutonomousWalk();
    const Action before = action();
    const bool wasGesture = DesktopPet::allGestures().contains(before);
    const bool finiteClip = DesktopPet::Animation::clipPlaysOnce(before);
    const bool wasWalking = before == Action::WalkLeft || before == Action::WalkRight;
    const QPixmap lastFrame = (wasGesture || finiteClip || wasWalking) ? currentSprite() : QPixmap();
    // Decoder/timer delays must not cut a one-shot action off before its recovery.
    // Leave a short rest after the actual last frame, keeping inactivity intact.
    if (finiteClip && activeClip() && !m_clipSettled)
        m_animation.holdInteraction(dt + 0.6);
    m_animation.advance(dt);
    m_transitionRemaining = qMax(0.0,m_transitionRemaining-dt);
    if ((wasGesture || finiteClip || wasWalking) && action() != before) {
        m_transitionFrame = lastFrame;
        m_transitionRemaining = 0.4;
        m_autonomousGesture = false;
    }
    const bool available = !occupied && !stickerVisible() && !m_animation.playing();
    if (m_pointerAttention.advance(dt, m_pointerInside,
            available && m_pointerInteractionEnabled && action() == Action::Idle))
        perform(Action::Nod, -1.0, false);
    const Action gesture = m_idleSchedule.advance(dt,m_animation,
        !available || m_pointerInside, m_autoWalkEnabled);
    if (gesture != Action::Idle) startAutonomousAction(gesture);
    if (!m_pressed && !(m_menu && m_menu->isVisible()) && m_animation.heartbeatDue() &&
        !m_chat->replyBusy() && m_animation.takeHeartbeat())
        m_chat->requestIdleHeartbeat();
    m_messageSeconds = qMax(0.0, m_messageSeconds - dt);
    advanceWalk(dt);
    syncMovie();
    syncClip();
    update();
}

void DesktopPetWindow::noteUserActivity()
{
    m_animation.noteInteraction();
    // Activity elsewhere in the player postpones sleep, but must not keep restarting
    // her own gesture timer. Direct pet interactions reset it in perform()/press.
    m_chat->cancelIdleHeartbeat();
}

void DesktopPetWindow::enterEvent(QEnterEvent* event)
{
    m_pointerInside = true;
    stopAutonomousWalk();
    QWidget::enterEvent(event);
}

void DesktopPetWindow::leaveEvent(QEvent* event)
{
    m_pointerInside = false;
    QWidget::leaveEvent(event);
}

void DesktopPetWindow::stopAutonomousWalk()
{
    if (!m_autonomousGesture || !walking()) return;
    m_transitionFrame = currentSprite();
    m_transitionRemaining = 0.4;
    m_animation.cancelInteract();
    m_autonomousGesture = false;
    syncWalkDirection();
    syncClip();
    update();
}

void DesktopPetWindow::startAutonomousAction(Action action)
{
    if (action != Action::WalkLeft && action != Action::WalkRight) {
        perform(action, -1.0, false);
        return;
    }
    const QRect area = walkArea();
    if (!area.isValid()) return;
    const int leftRoom = qMax(0, x() - area.left());
    const int rightRoom = qMax(0, area.right() - width() + 1 - x());
    // One short walk, with space to finish it. Turn inward at an edge; never dock
    // automatically or take the pet to a different screen.
    const double speed = kWalkSpeedPerSize * m_size;
    int room = action == Action::WalkLeft ? leftRoom : rightRoom;
    if (room < speed * 3.4) {
        action = leftRoom > rightRoom ? Action::WalkLeft : Action::WalkRight;
        room = qMax(leftRoom, rightRoom);
    }
    if (room < speed) { perform(Action::Stretch, -1.0, false); return; }
    perform(action, qMin(3.4, room / speed), false);
}

bool DesktopPetWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (isVisible()) {
        switch (event->type()) {
        case QEvent::MouseButtonPress: case QEvent::MouseButtonDblClick:
        case QEvent::KeyPress: case QEvent::Wheel: case QEvent::TouchBegin:
        case QEvent::InputMethod:
            noteUserActivity();
            break;
        case QEvent::MouseMove: {
            auto* mouse = static_cast<QMouseEvent*>(event);
            const QPoint position = mouse->globalPosition().toPoint();
            if (position != m_lastPointerPosition && mouse->source() == Qt::MouseEventNotSynthesized)
                noteUserActivity();
            m_lastPointerPosition = position;
            break;
        }
        default: break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

QRect DesktopPetWindow::walkArea() const
{
    QScreen* screen = QGuiApplication::screenAt(geometry().center());
    if (!screen) screen = QGuiApplication::primaryScreen();
    return screen ? screen->availableGeometry() : QRect();
}

bool DesktopPetWindow::syncWalkDirection()
{
    const int direction = action() == Action::WalkLeft ? -1
                          : action() == Action::WalkRight ? 1 : 0;
    if (direction == m_walkDirection) return m_walkDirection != 0;
    const bool wasWalking = m_walkDirection != 0;
    m_walkDirection = direction;
    m_walkRemainder = 0.0;
    // Persisting on every tick would hammer the settings file, so the position
    // is only announced once the walk is over.
    if (wasWalking) emit placementChanged();
    return m_walkDirection != 0;
}

void DesktopPetWindow::advanceWalk(double dt)
{
    if (!syncWalkDirection()) return;

    const double speed = kWalkSpeedPerSize * m_size;
    m_walkRemainder += speed * dt * m_walkDirection;
    const int whole = int(m_walkRemainder);
    if (!whole) return;
    m_walkRemainder -= whole;

    const QRect area = walkArea();
    if (!area.isValid()) return;
    const int minX = area.left();
    const int maxX = qMax(minX, area.right() - width() + 1);
    const int target = x() + whole;
    const int clamped = qBound(minX, target, maxX);
    if (clamped == x()) {
        // Out of desktop. Stopping reads better than grinding against the edge
        // with the walk cycle still running.
        m_walkDirection = 0;
        m_walkRemainder = 0.0;
        m_animation.cancelInteract();
        emit placementChanged();
        return;
    }
    move(clamped, y());
}

void DesktopPetWindow::drawSprite(QPainter& painter, double shearPx, double opacity)
{
    // A user-supplied dance animation replaces every sprite while it plays.
    if (m_movie && action() == Action::Dance && !m_movie->currentPixmap().isNull()) {
        drawFrame(painter, m_movie->currentPixmap(), shearPx, opacity);
        return;
    }

    // A bundled clip is already a finished animation, so it is drawn as-is and
    // only the continuous motion layer above it is applied.
    if (const QMovie* clip = activeClip(); clip && !clip->currentPixmap().isNull()) {
        drawFrame(painter, clip->currentPixmap(), shearPx, opacity);
        return;
    }

    const DesktopPet::Pose pose = m_animation.pose();
    const QPixmap frame = spriteFor(pose.to);
    if (frame.isNull()) return;
    if (pose.blend < 0.999) {
        const QPixmap previous = spriteFor(pose.from);
        if (!previous.isNull() && previous.size() == frame.size()) {
            // Two drawings at partial opacity read as an in-between pose and
            // lift the one-to-three frame sheets to a continuous animation.
            drawFrame(painter, previous, shearPx, opacity * (1.0 - pose.blend));
            drawFrame(painter, frame, shearPx, opacity * pose.blend);
            return;
        }
    }
    drawFrame(painter, frame, shearPx, opacity);
}

QImage DesktopPetWindow::followThrough(const QPixmap& frame, double shearPx) const
{
    QImage source = frame.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int height = source.height();
    const int width = source.width();
    if (height < 4 || width < 4 || std::abs(shearPx) < 0.16) return source;

    // Follow-through is applied one scanline at a time so the horizontal
    // offset is continuous from waist to tail. Cutting the sheet into a handful
    // of bands instead leaves a seam at every band edge where two different
    // offsets overlap with their own vertical resampling; once the pet is
    // scaled up and the offset keeps moving, that seam reads as flicker.
    QImage warped(width, height, QImage::Format_ARGB32_Premultiplied);
    warped.fill(Qt::transparent);
    QPainter painter(&warped);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    for (int y = 0; y < height; ++y) {
        const double r = double(y) / double(height - 1);
        const double weight = std::pow(qBound(0.0, (r - 0.58) / 0.42, 1.0), 1.5);
        // Integer rows with a one pixel source height keep the vertical axis
        // exact, so only the horizontal axis is ever resampled.
        painter.drawImage(QPointF(weight * shearPx, y), source, QRectF(0.0, y, width, 1.0));
    }
    return warped;
}

void DesktopPetWindow::drawFrame(QPainter& painter, const QPixmap& frame,
                                 double shearPx, double opacity)
{
    if (frame.isNull() || opacity <= 0.004) return;
    const QImage warped = followThrough(frame, shearPx);
    if (warped.isNull()) return;
    const QSizeF fitted = QSizeF(warped.size()).scaled(QSize(m_size, m_size), Qt::KeepAspectRatio);
    const QRectF target(-fitted.width() / 2.0, -fitted.height(), fitted.width(), fitted.height());
    painter.setOpacity(qBound(0.0, opacity, 1.0));
    painter.drawImage(target, warped, QRectF(warped.rect()));
    painter.setOpacity(1.0);
}

void DesktopPetWindow::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    if (m_dockEdge != DockEdge::None) {
        const QPixmap frame = currentSprite();
        if (!frame.isNull()) p.drawPixmap(rect(),frame);
        return;
    }
    const DesktopPet::Motion& motion = m_animation.motion();
    const double phase = m_animation.phase();
    const bool dancing = action() == Action::Dance;
    const double wave = std::sin(phase);
    // Motion is normalised, so one unit of lift or shear scales with the pet.
    const double unit = m_size / 110.0;
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(39, 71, 111, 30));
    p.drawEllipse(QRectF(width() * 0.27, height() - 25, width() * 0.46, 12));

    p.save();
    p.translate(width() / 2.0, height() - 25 - motion.lift * unit);
    p.rotate(motion.rotateDeg);
    p.scale(motion.scaleX, motion.scaleY);
    const double blend = 1.0 - m_transitionRemaining / 0.4;
    if (m_transitionRemaining > 0 && !m_transitionFrame.isNull())
        drawFrame(p,m_transitionFrame,0,1.0-blend);
    drawSprite(p, motion.shear * unit,blend);
    p.restore();

    if (dancing) {
        p.setPen(QColor(73, 128, 211, 200));
        QFont noteFont = font(); noteFont.setPixelSize(20); p.setFont(noteFont);
        p.drawText(QPointF(23, height() * 0.48 + wave * 9), QStringLiteral("♪"));
        p.drawText(QPointF(width() - 37, height() * 0.62 - wave * 12), QStringLiteral("♫"));
    }
    QString bubble = m_messageSeconds > 0 ? m_message : QString();
    // The dance caption is a fallback, so a sticker on screen outranks it: the
    // sticker window is on top, and text underneath it is just clutter.
    if (bubble.isEmpty() && dancing && !stickerVisible())
        bubble = m_title.isEmpty() ? QStringLiteral("一起听歌，一起摇摆 ♪") : QStringLiteral("♪  %1").arg(m_title);
    if (bubble.isEmpty()) return;
    const QRectF box(12, 9, width() - 24, 52);
    p.setPen(QPen(QColor(169, 202, 243, 220), 1));
    p.setBrush(QColor(247, 251, 255, 242));
    p.drawRoundedRect(box, 16, 16);
    QFont bubbleFont = font(); bubbleFont.setPixelSize(13); p.setFont(bubbleFont);
    p.setPen(QColor(46, 66, 98));
    p.drawText(box.adjusted(12, 4, -12, -4), Qt::AlignCenter,
               p.fontMetrics().elidedText(bubble, Qt::ElideRight, int(box.width()) - 24));
}

void DesktopPetWindow::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    m_elapsed.start();
    m_timer.start();
    syncMovie();
    syncClip();
    emit visibilityChanged(true);
}

void DesktopPetWindow::hideEvent(QHideEvent* event)
{
    stopAutonomousWalk();
    m_pointerInside = false;
    m_pointerAttention = {};
    m_timer.stop();
    m_clickTimer.stop();
    m_pressed = m_dragged = false;
    if (m_dockEdge == DockEdge::None) m_animation.setDragging(false);
    setCursor(Qt::OpenHandCursor);
    if (m_movie) m_movie->stop();
    releaseClips();
    if (m_menu) m_menu->close();
    hideSticker();
    m_chat->shutdown();
    m_messageSeconds = 0.0;
    QWidget::hideEvent(event);
    emit visibilityChanged(false);
}

void DesktopPetWindow::closeEvent(QCloseEvent* event) { hide(); event->ignore(); }

void DesktopPetWindow::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) return;
    stopAutonomousWalk();
    if (m_dockEdge != DockEdge::None) undock();
    m_animation.noteInteraction();
    m_idleSchedule.reset();
    m_pressed = true;
    m_dragged = m_doubleClick = false;
    m_pressGlobal = event->globalPosition().toPoint();
    m_pressPosition = pos();
    setCursor(Qt::ClosedHandCursor);
}

void DesktopPetWindow::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_pressed) return;
    const QPoint delta = event->globalPosition().toPoint() - m_pressGlobal;
    if (!m_dragged && delta.manhattanLength() < QApplication::startDragDistance()) return;
    m_dragged = true;
    m_clickTimer.stop();
    m_animation.setDragging(true);
    syncWalkDirection();
    move(m_pressPosition + delta);
    keepOnScreen();
}

void DesktopPetWindow::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) return;
    m_pressed = false;
    setCursor(Qt::OpenHandCursor);
    if (m_dragged) {
        m_animation.setDragging(false);
        syncWalkDirection();
        m_dragged = false;
        dockAfterDrag();
        emit placementChanged();
        // The protest is shown once she is back on the ground. Popping it while
        // the window is travelling would leave the sticker behind.
        if (m_dockEdge == DockEdge::None) showSticker(Sticker::Angry);
    } else if (!m_doubleClick) {
        m_clickTimer.start(QApplication::doubleClickInterval());
    }
}

void DesktopPetWindow::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) return;
    stopAutonomousWalk();
    if (m_dockEdge != DockEdge::None) undock();
    m_animation.noteInteraction();
    m_clickTimer.stop();
    m_doubleClick = true;
    m_pressed = false;
    setCursor(Qt::OpenHandCursor);
    hideSticker();
    m_messageSeconds = 0;
    m_chat->openNear(geometry());
    event->accept();
}

void DesktopPetWindow::contextMenuEvent(QContextMenuEvent* event)
{
    stopAutonomousWalk();
    m_animation.noteInteraction();
    m_clickTimer.stop();
    if (m_menu) delete m_menu.data();
    m_menu = new QMenu(this);
    buildMenu(*m_menu);
    m_menu->popup(event->globalPos());
}

void DesktopPetWindow::buildMenu(QMenu& menu)
{
    if (m_dockEdge != DockEdge::None)
        menu.addAction(QStringLiteral("回到桌面"),this,&DesktopPetWindow::undock);
    auto* gestures = menu.addMenu(QStringLiteral("小动作"));
    for (const auto gesture : DesktopPet::allGestures())
        gestures->addAction(DesktopPet::gestureLabel(gesture),this,[this,gesture] { perform(gesture); });
    gestures->addAction(QStringLiteral("藏到下边缘"),this,[this] { dockToEdge(DockEdge::Bottom); });
    menu.addAction(QStringLiteral("摸摸头"), this, [this] { perform(Action::Pet); });
    menu.addAction(QStringLiteral("喂小鱼干"), this, [this] { perform(Action::Feed); });
    menu.addAction(QStringLiteral("玩球"), this, [this] { perform(Action::Play); });
    menu.addAction(QStringLiteral("唱首歌"), this, [this] { perform(Action::Sing); });
    menu.addAction(QStringLiteral("向左走两步"), this, [this] { perform(Action::WalkLeft); });
    menu.addAction(QStringLiteral("向右走两步"), this, [this] { perform(Action::WalkRight); });
    menu.addAction(QStringLiteral("睡觉 / 唤醒"), this, [this] {
        perform(action() == Action::Sleep ? Action::Wake : Action::Sleep);
    });
    QMenu* stickers = menu.addMenu(QStringLiteral("表情"));
    for (const Sticker sticker : DesktopPet::allStickers()) {
        stickers->addAction(DesktopPet::stickerLabel(sticker), this,
                            [this, sticker] { showSticker(sticker); });
    }
    menu.addSeparator();
    menu.addAction(QStringLiteral("播放 / 暂停"), this, [this] { emit playbackCommand(QStringLiteral("toggle")); });
    menu.addAction(QStringLiteral("上一首"), this, [this] { emit playbackCommand(QStringLiteral("previous")); });
    menu.addAction(QStringLiteral("下一首"), this, [this] { emit playbackCommand(QStringLiteral("next")); });
    auto* dance = menu.addAction(QStringLiteral("随音乐跳舞"));
    dance->setCheckable(true); dance->setChecked(m_danceEnabled);
    connect(dance, &QAction::toggled, this, &DesktopPetWindow::setDanceEnabled);
    auto* walk = menu.addAction(QStringLiteral("自由走动"));
    walk->setObjectName(QStringLiteral("petAutoWalk"));
    walk->setCheckable(true);
    walk->setChecked(m_autoWalkEnabled);
    connect(walk, &QAction::toggled, this, &DesktopPetWindow::setAutoWalkEnabled);
    connect(this, &DesktopPetWindow::autoWalkEnabledChanged, walk, [walk](bool enabled) {
        const QSignalBlocker guard(walk); walk->setChecked(enabled);
    });
    auto* pointer = menu.addAction(QStringLiteral("鼠标停留时回应"));
    pointer->setObjectName(QStringLiteral("petPointerInteraction"));
    pointer->setCheckable(true);
    pointer->setChecked(m_pointerInteractionEnabled);
    connect(pointer, &QAction::toggled, this, &DesktopPetWindow::setPointerInteractionEnabled);
    connect(this, &DesktopPetWindow::pointerInteractionEnabledChanged, pointer, [pointer](bool enabled) {
        const QSignalBlocker guard(pointer); pointer->setChecked(enabled);
    });
    menu.addSeparator();
    menu.addAction(QStringLiteral("桌宠设置"), this, &DesktopPetWindow::settingsRequested);
    auto* voice = menu.addAction(QStringLiteral("开启语音助手"));
    voice->setObjectName(QStringLiteral("petVoiceEnabled"));
    voice->setCheckable(true); voice->setChecked(m_voiceEnabled);
    connect(voice, &QAction::toggled, this, &DesktopPetWindow::setVoiceEnabled);
    connect(this, &DesktopPetWindow::voiceEnabledChanged, voice, [voice](bool enabled) {
        const QSignalBlocker guard(voice);
        voice->setChecked(enabled);
    });
    menu.addAction(QStringLiteral("隐藏桌宠"), this, &QWidget::hide);
}

void DesktopPetWindow::wheelEvent(QWheelEvent* event)
{
    m_animation.noteInteraction();
    if (!event->angleDelta().y()) return;
    setPetSize(m_size + (event->angleDelta().y() > 0 ? 10 : -10));
    event->accept();
}

#include "desktoppetwindow.h"
#include "stickerpopup.h"
#include "petchatpopup.h"
#include "interface/PetReplyActions.h"

#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QMenu>
#include <QMouseEvent>
#include <QMovie>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QScreen>
#include <QSignalBlocker>
#include <QTimer>
#include <QWheelEvent>
#include <cmath>

using DesktopPet::Action;
using DesktopPet::Sticker;

namespace {
// Keep the dancing notes legible even when the selected UI font has no music symbols.
void paintMusicNote(QPainter& painter, QPointF origin, bool beamed, qreal tilt)
{
    painter.save();
    painter.translate(origin);
    painter.rotate(tilt);
    QPainterPath note;
    note.setFillRule(Qt::WindingFill);
    const auto addStem = [&note](qreal x, qreal y) {
        note.addEllipse(QRectF(x - 5.8, y - 2.5, 7.5, 5.4));
        note.addRect(QRectF(x, y - 12, 1.7, 12.5));
    };
    addStem(0, 0);
    note.moveTo(0, -12);
    if (beamed) {
        note.lineTo(10.7, -14);
        note.lineTo(10.7, -10.6);
        note.lineTo(0, -8.6);
        note.closeSubpath();
        addStem(9, -2);
    } else {
        note.cubicTo(3, -12, 8, -8.5, 5.5, -4.6);
        note.quadTo(4.7, -7.2, 0, -8);
        note.closeSubpath();
    }
    painter.fillPath(note, QColor(73, 128, 211, 220));
    painter.restore();
}

// One-shots extend their hold until the actual last frame has been shown.
constexpr double kDanceEndSeconds = 2.4;
constexpr double kGestureSeconds = 1.0;

// A common floor for every grounded drawing. Keep the shadow on that floor
// during jumps, rather than gluing it to the lowest pixel of a raised foot.
constexpr double kSoleInset = 12.0 / 320.0;
void paintGround(QPainter& painter, Action action, QPointF contact, double size)
{
    const bool carried = action == Action::Drag;
    const double center = action == Action::WalkLeft ? -0.09
                        : action == Action::WalkRight ? 0.09 : -0.024;
    painter.save();
    painter.translate(contact.x() + center * size, contact.y() - 0.003 * size);
    painter.scale(size * (carried ? 0.22 : 0.33), size * 0.038);
    QRadialGradient shade(0, 0, 1);
    shade.setColorAt(0.0, QColor(24, 48, 86, carried ? 23 : 65));
    shade.setColorAt(0.34, QColor(37, 64, 104, carried ? 17 : 48));
    shade.setColorAt(0.72, QColor(47, 76, 115, carried ? 8 : 21));
    shade.setColorAt(1.0, QColor(47, 76, 115, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(shade);
    painter.drawEllipse(QRectF(-1, -1, 2, 2));
    painter.restore();
}

}

DesktopPetWindow::DesktopPetWindow(QWidget* parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
    setObjectName(QStringLiteral("desktopPetWindow"));
    connect(&m_clips, &DesktopPet::PetClipPlayer::frameChanged, this, &DesktopPetWindow::spriteChanged);
    connect(this, &DesktopPetWindow::spriteChanged, this, qOverload<>(&QWidget::update));
    setWindowTitle(QStringLiteral("鲸鱼娘 · QtMusic 桌宠"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_QuitOnClose, false);
    setCursor(Qt::OpenHandCursor);
    setToolTip(QStringLiteral("单击摸摸 · 双击聊天 · 拖到左/右/下边缘收起 · 点击探头返回 · 右键菜单"));
    for (const auto action : {Action::Idle, Action::Dance, Action::Pet, Action::Feed,
                             Action::Play, Action::Drag, Action::Protest, Action::Sleep, Action::Wake, Action::Welcome}) {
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
    m_timer.setInterval(16);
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
    if (!isVisible() || !changed || windDown) return;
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
    if (stickerVisible()) m_sticker->moveToAnchor(stickerAnchor(stickerSize()), stickerSize());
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
        syncClip();
        update();
        return true;
    }
    QString source = path;
    // Existing settings can still refer to the original two GIF presets.
    if (source == QStringLiteral(":/desktop_pet/dance-hand-wave.gif") ||
        source == QStringLiteral(":/desktop_pet/dance-side-step.gif"))
        source = source.chopped(3) + QStringLiteral("webp");
    QImageReader reader(source);
    const QSize dimensions = reader.size();
    const QByteArray fmt = reader.format().toLower();
    const bool supported = fmt == "gif" || fmt == "webp";
    if (!QFileInfo(source).isFile() || QFileInfo(source).size() > 20 * 1024 * 1024
        || !supported || !dimensions.isValid()
        || dimensions.width() > 2048 || dimensions.height() > 2048) {
        if (error) *error = QStringLiteral("请选择不超过 20 MB、2048 × 2048 的有效 GIF 或 WebP 动图。");
        return false;
    }
    auto* movie = new QMovie(source, fmt, this);
    movie->setObjectName(QStringLiteral("petDanceMovie"));
    movie->setCacheMode(QMovie::CacheNone);
    if (!movie->isValid() || !movie->jumpToFrame(0)) {
        delete movie;
        if (error) *error = QStringLiteral("无法读取这张动图，请选择其他文件。");
        return false;
    }
    delete m_movie.data();
    m_movie = movie;
    connect(movie, &QMovie::frameChanged, this, &DesktopPetWindow::spriteChanged);
    connect(movie, &QMovie::finished, this, [this] {
        if (m_movie && isVisible() && action() == Action::Dance) m_movie->start();
    });
    connect(movie, &QMovie::error, this, [this, movie](QImageReader::ImageReaderError) {
        if (m_movie != movie) return;
        m_movie->stop();
        m_movie->deleteLater();
        m_movie = nullptr;
        syncClip();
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
    m_presented = {};
    m_clickTimer.stop();
    hideSticker();
    m_chat->cancelIdleHeartbeat();
    m_chat->close();
    m_messageSeconds = 0;
    m_clips.clear();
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
    m_clips.clear();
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
    hideSticker();
    m_message = message;
    m_messageSeconds = 3.5;
    update();
}

bool DesktopPetWindow::showSticker(Sticker sticker)
{
    const int side = stickerSize();
    if (!m_sticker || !m_sticker->showExpression(sticker, side, stickerAnchor(side))) return false;

    // The bubble yields to the sticker rather than the other way round: this is
    // called as a reaction, so the picture is the thing the user just asked for.
    m_message.clear();
    m_messageSeconds = 0.0;

    emit stickerShown(sticker);
    update();
    return true;
}

int DesktopPetWindow::stickerSize() const
{
    return qBound(96, qRound(m_size * 0.60), 196);
}

QPoint DesktopPetWindow::stickerAnchor(int side) const
{
    // Leave the whole face free, even at the top of the desktop. Prefer the
    // outer shoulder and switch sides when the portrait would cross a screen.
    const QRect area = walkArea();
    const int cx = geometry().center().x();
    const int shoulder = qRound(m_size * 0.38);
    const bool onRight = cx + shoulder + side <= area.right()
                         || area.right() - cx >= cx - area.left();
    const int x = cx + (onRight ? 1 : -1) * (shoulder + side / 2);
    const int y = geometry().bottom() - 24 - qRound(m_size * 0.55);
    if (!area.isValid()) return QPoint(x, y);
    return QPoint(qBound(area.left(), x, area.right()), y);
}

void DesktopPetWindow::moveEvent(QMoveEvent* event)
{
    QWidget::moveEvent(event);
    if (stickerVisible()) m_sticker->moveToAnchor(stickerAnchor(stickerSize()), stickerSize());
}

void DesktopPetWindow::hideSticker()
{
    if (m_sticker && m_sticker->active()) {
        m_sticker->hideSticker();
        emit stickerDismissed();
    }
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
    if (action == this->action()) m_clips.clear();
    m_autonomousGesture = !userInitiated && !replyReaction;
    if (userInitiated) {
        m_idleSchedule.reset();
        if (m_pointerInside) m_pointerAttention.consumeVisit();
    }
    double hold = 2.5;
    switch (action) {
    case Action::Sleep: hold = 3600; break;
    case Action::Dance: hold = 6.0; break;
    case Action::Welcome: hold = 1.4; break;
    case Action::Protest: hold = 1.6; break;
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
    m_animation.interact(action, seconds > 0.0 ? seconds : hold, userInitiated, replyReaction);
    syncWalkDirection();
    syncMovie();
    syncClip();
    if (userInitiated && isVisible()) {
        Sticker face;
        if (stickerForAction(action, &face)) showSticker(face);
        else if (action == Action::Welcome) say(QStringLiteral("你好呀，我是你的小鲸鱼～"));
    }
}

void DesktopPetWindow::syncMovie()
{
    if (!m_movie) return;
    if (isVisible() && action() == Action::Dance) {
        const int speed = m_movie->fileName().startsWith(QStringLiteral(":/desktop_pet/")) ? 100 : 75;
        if (m_movie->speed() != speed) m_movie->setSpeed(speed);
        if (m_movie->state() != QMovie::Running) m_movie->start();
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
    return m_clips.movie();
}

void DesktopPetWindow::syncClip()
{
    if (!isVisible() || (action() == Action::Dance && m_movie)) {
        m_clips.clear();
        return;
    }
    m_clips.play(action(), m_dockEdge == DockEdge::Bottom);
}

void DesktopPetWindow::tick()
{
    const double dt = qMin(0.15, m_elapsed.restart() / 1000.0);
    if (m_dockEdge != DockEdge::None) {
        // QMovie has its own clock. Freeze the behaviour override while tucked away so
        // a long work session cannot expire it and expose a full body in the tiny window.
        syncClip();
        return;
    }
    const bool occupied = m_pressed || m_chat->isVisible() || m_chat->replyBusy() ||
                          (m_menu && m_menu->isVisible());
    if (occupied || m_pointerInside) stopAutonomousWalk();
    const Action before = action();
    const bool wasGesture = DesktopPet::allGestures().contains(before);
    const bool finiteClip = DesktopPet::Animation::clipPlaysOnce(before);
    const bool wasWalking = before == Action::WalkLeft || before == Action::WalkRight;
    // Decoder/timer delays must not cut a one-shot action off before its recovery.
    // Leave a short rest after the actual last frame, keeping inactivity intact.
    if (finiteClip && activeClip() && !m_clips.settled())
        m_animation.holdInteraction(dt + 0.6);
    m_animation.advance(dt);
    if ((wasGesture || finiteClip || wasWalking) && action() != before) {
        m_autonomousGesture = false;
    }
    const bool available = !occupied && !stickerVisible() && !m_animation.playing();
    if (m_pointerAttention.advance(dt, m_pointerInside,
            available && m_pointerInteractionEnabled && action() == Action::Idle)) {
        perform(Action::Nod, -1.0, false);
        showSticker(Sticker::Happy);
    }
    // Automatic gestures have their own long cooldown, independent of the blink clip.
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

void DesktopPetWindow::paintSprite(QPainter& painter)
{
    // Cut on a complete drawing. Overlapping unrelated takes leaves a
    // second face on screen, especially when a gesture is interrupted.
    const QPixmap frame = currentSprite();
    if (!frame.isNull()) m_presented = frame;
    if (m_presented.isNull()) return;
    const QSizeF size = QSizeF(m_presented.size()).scaled(m_size, m_size, Qt::KeepAspectRatio);
    painter.drawPixmap(QRectF(-size.width()/2, -size.height(), size.width(), size.height()),
                       m_presented, QRectF(m_presented.rect()));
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
    const double inset = m_size * kSoleInset;
    const QPointF contact(width() / 2.0, height() - 25.0 - inset);
    paintGround(p, action(), contact, m_size);

    p.save();
    p.translate(contact.x(), contact.y() - motion.lift * unit);
    p.rotate(motion.rotateDeg);
    p.scale(motion.scaleX, motion.scaleY);
    p.translate(0.0, inset);
    paintSprite(p);
    p.restore();

    if (dancing) {
        paintMusicNote(p, QPointF(29, height() * 0.48 + wave * 9), false, -9 + wave * 6);
        paintMusicNote(p, QPointF(width() - 32, height() * 0.62 - wave * 12), true, 7 - wave * 6);
    }
    QString bubble = m_messageSeconds > 0 ? m_message : QString();
    // The dance caption is a fallback, so a sticker on screen outranks it: the
    // sticker window is on top, and text underneath it is just clutter.
    if (bubble.isEmpty() && dancing && !stickerVisible())
        bubble = m_title.isEmpty() ? QStringLiteral("一起听歌，一起摇摆") : QStringLiteral("《%1》").arg(m_title);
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
    m_presented = {};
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
    m_animation.cancelDrag();
    setCursor(Qt::OpenHandCursor);
    if (m_movie) m_movie->stop();
    m_clips.clear();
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
    if (!m_dragged) {
        m_dragged = true;
        m_clickTimer.stop();
        hideSticker();
        m_messageSeconds = 0;
        m_autonomousGesture = false;
        m_animation.setDragging(true);
        syncWalkDirection();
        syncMovie();
        syncClip();
        update();
    }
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
        if (m_dockEdge != DockEdge::None) return; // dockToEdge already announced the placement.
        // setDragging(false) already selected the hands-on-hips clip. Only
        // add the portrait, without restarting the clip or a hover greeting.
        m_pointerAttention.consumeVisit();
        showSticker(Sticker::Angry);
        syncMovie();
        syncClip();
        update();
        emit placementChanged();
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

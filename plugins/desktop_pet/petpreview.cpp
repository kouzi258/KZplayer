#include "petpreview.h"
#include "desktoppetwindow.h"
#include "stickerpopup.h"
#include "widgets/uimotion.h"
#include "widgets/vinyldisc.h"

#include <QApplication>
#include <QDynamicPropertyChangeEvent>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

using DesktopPet::Action;
using DesktopPet::Sticker;

PetPreview::PetPreview(DesktopPetWindow* pet, QWidget* parent)
    : QAbstractButton(parent), m_pet(pet),
      m_bubble(new StickerPopup(this, StickerPopup::Placement::Inline))
{
    setObjectName(QStringLiteral("petPreview"));
    setAccessibleName(QStringLiteral("摸摸小汐，睡觉时叫醒她"));
    setToolTip(QStringLiteral("点一下小汐，摸摸头或叫醒她"));
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumWidth(182);
    setMaximumWidth(330);
    const QPixmap sheet(QStringLiteral(":/desktop_pet/idle.png"));
    m_idle = sheet.copy(0, 0, sheet.width() / 3, sheet.height());
    m_clock.start();
    connect(this, &QAbstractButton::clicked, this, &PetPreview::touch);
    connect(pet, &DesktopPetWindow::visibilityChanged, this, &PetPreview::refresh);
    connect(pet, &DesktopPetWindow::spriteChanged, this, [this] {
        if (m_live && m_mirror) frameReady();
    });
    connect(pet, &DesktopPetWindow::stickerShown, this, [this](Sticker sticker) {
        if (m_live && m_mirror) showMood(sticker);
    });
    connect(pet, &DesktopPetWindow::stickerDismissed, m_bubble, &StickerPopup::hideSticker);

    m_return.setSingleShot(true);
    connect(&m_return, &QTimer::timeout, this, &PetPreview::rest);
    connect(&m_preview, &DesktopPet::PetClipPlayer::frameChanged, this, &PetPreview::frameReady);
    connect(&m_preview, &DesktopPet::PetClipPlayer::landed, this, [this] {
        if (m_requested) m_return.start(480);
    });
    m_hover.setObjectName(QStringLiteral("petPreviewTurn"));
    m_hover.setDuration(1800);
    m_hover.setLoopCount(-1);
    connect(&m_hover, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        m_angle = std::fmod(value.toReal(), 360.);
        update();
    });
    m_greeting.setSingleShot(true);
    m_greeting.setInterval(800);
    connect(&m_greeting, &QTimer::timeout, this, [this] {
        if (m_live && m_pet && m_pet->pointerInteractionEnabled() && !m_bubble->active()
            && currentAction() == Action::Idle) showMood(Sticker::Happy);
    });
}

void PetPreview::setRunning(bool running)
{
    m_running = running;
    refresh();
}

void PetPreview::setInViewport(bool inViewport)
{
    if (m_inViewport == inViewport) return;
    m_inViewport = inViewport;
    refresh();
}

void PetPreview::setSong(bool dancing, const QString& danceFile)
{
    if (m_dancing == dancing && m_danceFile == danceFile) return;
    m_dancing = dancing;
    m_danceFile = danceFile;
    if (!m_requested && m_live && !m_mirror) rest();
}

void PetPreview::stopPreview()
{
    m_live = false;
    m_requested = false;
    m_last = {};
    m_return.stop();
    m_greeting.stop();
    m_hover.stop();
    m_bubble->hideSticker();
    m_preview.clear();
}

void PetPreview::refresh()
{
    stopPreview();
    if (!m_running || !m_pet || !isVisible() || !m_inViewport) {
        update();
        return;
    }
    m_live = true;
    m_mirror = m_pet->isVisible();
    m_motion = UiMotion::enabled(this);
    m_inside = underMouse();
    rest();
    syncTurn();
}

void PetPreview::rest()
{
    m_requested = false;
    m_return.stop();
    if (!m_mirror && m_live && m_motion)
        m_preview.play(m_dancing ? Action::Dance : Action::Idle, false,
                       m_dancing ? m_danceFile : QString());
    else m_preview.clear();
    if (!m_motion)
        m_last = m_live && m_mirror && m_pet ? m_pet->currentSprite() : QPixmap();
    frameReady();
    update();
}

void PetPreview::frameReady()
{
    if (!m_live) return;
    const auto action = currentAction();
    if (action != m_displayed) {
        m_displayed = action;
        if (!m_motion && m_mirror && m_pet) {
            // Retain a single still when the desktop changes pose, even if
            // the playback loop itself is disabled for this page.
            m_last = m_pet->currentSprite();
            if (action == Action::Idle) {
                m_requested = false;
                m_return.stop();
            }
        }
        syncTurn();
        emit actionChanged(action);
        update();
    } else if (m_motion || m_requested) update();
}

void PetPreview::syncTurn()
{
    // Stop on the current groove. Entering or leaving during a dance must
    // not restart the record or its rotation clock.
    const bool spin = m_live && m_motion && (m_inside || m_displayed == Action::Dance);
    if (spin == (m_hover.state() == QAbstractAnimation::Running)) return;
    if (spin) {
        const auto start = m_angle;
        m_hover.setStartValue(start);
        m_hover.setEndValue(start + 360.);
        m_hover.start();
    } else {
        m_hover.stop();
    }
    update();
}

Action PetPreview::currentAction() const
{
    if (m_mirror && m_pet) return m_pet->action();
    return m_preview.movie() ? m_preview.action() : Action::Idle;
}

void PetPreview::touch()
{
    perform(currentAction() == Action::Sleep ? Action::Wake : Action::Pet);
}

void PetPreview::perform(Action action, bool bottomPeek)
{
    if (!m_running || !m_pet) return;
    emit interactionStarted();
    m_greeting.stop();
    if (m_pet->isVisible()) {
        // A deliberate press can demonstrate one action with reduced motion.
        // Keep background dancing and decorative loops disabled.
        if (m_live && !m_motion) {
            m_requested = true;
            m_return.start(6000);
        }
        if (bottomPeek) m_pet->dockToEdge(DesktopPetWindow::DockEdge::Bottom);
        else m_pet->perform(action);
        frameReady();
        return;
    }
    if (!m_live) return;

    // A requested preview always plays to its real landing. Looping previews
    // return to idle on a timer, without ever changing the saved dock/position.
    m_return.stop();
    m_preview.clear();
    m_requested = true;
    m_preview.play(action, bottomPeek, action == Action::Dance ? m_danceFile : QString());
    if (bottomPeek || !DesktopPet::Animation::clipPlaysOnce(action) || !m_preview.movie())
        m_return.start(action == Action::Dance ? 6000 : 3400);
    Sticker sticker;
    if (!bottomPeek && DesktopPet::stickerForAction(action, &sticker)) showMood(sticker);
    else m_bubble->hideSticker();
    update();
}

void PetPreview::sendSticker(Sticker sticker)
{
    if (!m_running || !m_pet) return;
    emit interactionStarted();
    m_greeting.stop();
    if (m_pet->isVisible()) m_pet->showSticker(sticker);
    else if (m_live) showMood(sticker);
}

void PetPreview::showMood(Sticker sticker)
{
    positionBubble(&sticker);
}

void PetPreview::positionBubble(Sticker* sticker)
{
    const int side = qBound(54, width() / 3, 90);
    const QPoint anchor(side / 2 + 3, side + 9);
    if (sticker) m_bubble->showExpression(*sticker, side, anchor);
    else if (m_bubble->active()) m_bubble->moveToAnchor(anchor, side);
}

void PetPreview::resizeEvent(QResizeEvent* event)
{
    QAbstractButton::resizeEvent(event);
    positionBubble();
}

void PetPreview::showEvent(QShowEvent* event)
{
    QAbstractButton::showEvent(event);
    qApp->installEventFilter(this);
    refresh();
}

void PetPreview::hideEvent(QHideEvent* event)
{
    qApp->removeEventFilter(this);
    stopPreview();
    QAbstractButton::hideEvent(event);
}

bool PetPreview::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == qApp && event->type() == QEvent::DynamicPropertyChange &&
        static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName() == "qtMusicReducedMotion")
        refresh();
    return false;
}

void PetPreview::enterEvent(QEnterEvent* event)
{
    QAbstractButton::enterEvent(event);
    m_inside = true;
    if (!m_live) return;
    syncTurn();
    if (!m_bubble->active()) m_greeting.start();
}

void PetPreview::leaveEvent(QEvent* event)
{
    m_inside = false;
    syncTurn();
    m_greeting.stop();
    QAbstractButton::leaveEvent(event);
}

void PetPreview::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const bool spinning = m_hover.state() == QAbstractAnimation::Running;
    const qreal side = qMin(height() - 18., width() * .80);
    const QPointF contact(width() * .59, height() - 25.);
    const qreal diameter = side * .93;
    const auto elapsed = m_clock.elapsed();
    const auto phase = 6.28318530718 * (elapsed % 1450) / 1450.;
    p.save();
    p.translate(contact);
    p.scale(diameter / 100, 0.215 * diameter / 100);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(22, 37, 66, 65));
    p.drawEllipse(QPointF(0, 12), 48, 48);
    drawVinylDisc(p, {}, palette().color(QPalette::Highlight),
                  palette().color(QPalette::HighlightedText), true, m_angle);
    p.restore();

    QPixmap frame;
    if (m_live && m_mirror && (m_motion || m_requested) && m_pet) frame = m_pet->currentSprite();
    else if (m_live && m_preview.movie()) frame = m_preview.movie()->currentPixmap();
    if (!frame.isNull()) m_last = frame;
    const auto& sprite = m_last.isNull() ? m_idle : m_last;
    if (!sprite.isNull()) {
        const auto box = QSizeF(sprite.size()).scaled(side, side, Qt::KeepAspectRatio);
        const qreal x = contact.x() - box.width()/2;
        const qreal y = contact.y() - box.height() + box.height() * 12. / 320.;
        p.drawPixmap(QRectF(x, y, box.width(), box.height()), sprite, QRectF(sprite.rect()));
    }
    if (spinning) {
        for (int i = 0; i < 2; ++i) {
            if (!i && m_bubble->active()) continue;
            const qreal x = contact.x() + (i ? .37 : -.42) * side;
            const qreal y = contact.y() - (i ? .65 : .36) * side + 4. * std::sin(phase + i * 2.1);
            p.save();
            p.translate(x, y);
            p.rotate(i ? 12 : -12);
            p.setBrush(QColor(255, 250, 217));
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(), 4.6, 3.3);
            p.setPen(QPen(p.brush().color(), 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(3, 0, 3, -13);
            p.drawLine(3, -13, 9, -11);
            p.restore();
        }
    }
    if (hasFocus()) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255,255,255,200),1.5,Qt::DashLine));
        p.drawRoundedRect(rect().adjusted(4,4,-4,-4),12,12);
    }
}

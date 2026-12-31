#include "stickerpopup.h"

#include <QGuiApplication>
#include <QPainter>
#include <QScreen>

namespace {
QPixmap portraitBubble(const QPixmap& art, bool pointsLeft)
{
    // Precompose once so the portrait, backing and dots fade as a single
    // sticker. Keep the character facing the same way on either shoulder.
    QPixmap result(400, 400);
    result.fill(Qt::transparent);
    QPainter p(&result);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.scale(4, 4);
    const auto bubble = [&p](QPointF center, qreal radius) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(28, 42, 80, 19));
        p.drawEllipse(center + QPointF(0, 1.4), radius + 0.9, radius + 0.9);
        p.setPen(QPen(QColor(76, 103, 151, 55), 0.7));
        p.setBrush(QColor(255, 255, 255, 246));
        p.drawEllipse(center, radius, radius);
    };
    bubble({50, 46}, 42);
    bubble({pointsLeft ? 15.0 : 85.0, 83}, 5.2);
    bubble({pointsLeft ? 5.0 : 95.0, 92}, 2.7);
    p.drawPixmap(QRectF(9, 5, 82, 82), art, QRectF(art.rect()));
    return result;
}
}

StickerPopup::StickerPopup(QWidget* parent, Placement placement)
    : QWidget(parent, placement == Placement::Inline ? Qt::WindowFlags(Qt::Widget)
        : Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
          | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput),
      m_placement(placement)
{
    setObjectName(placement == Placement::Inline ? QStringLiteral("petInlineSticker")
                                                 : QStringLiteral("desktopPetSticker"));
    hide();
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    // Decoration only: it must never swallow a click, and never take focus away
    // from the player that is actually playing the music.
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_QuitOnClose, false);
    setFocusPolicy(Qt::NoFocus);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &StickerPopup::tick);
}

bool StickerPopup::showExpression(DesktopPet::Sticker sticker, int side, const QPoint& anchor)
{
    const QString name = DesktopPet::stickerName(sticker);
    if (name.isEmpty()) return false;
    const QPixmap art(QStringLiteral(":/desktop_pet/stickers/%1.png").arg(name));
    if (art.isNull()) return false;
    setProperty("expression", name);
    setAccessibleName(DesktopPet::stickerLabel(sticker));
    showSticker(art, side, anchor);
    return true;
}

void StickerPopup::showSticker(const QPixmap& art, int side, const QPoint& anchor)
{
    if (art.isNull()) {
        hideSticker();
        return;
    }
    m_art = art;
    m_bubble = QPixmap();
    moveToAnchor(anchor, side);

    m_elapsed = 0.0;
    m_reducedMotion = qGuiApp->property("qtMusicReducedMotion").toBool();
    m_visible = true;
    show();
    raise();
    m_clock.start();
    m_timer.start(m_reducedMotion ? kTotalMs : 16);
    update();
}

void StickerPopup::moveToAnchor(const QPoint& anchor, int side)
{
    const bool embedded = m_placement == Placement::Inline && parentWidget();
    const int square = qBound(embedded ? 44 : 96, side, 420);
    if (width() != square || height() != square) setFixedSize(square, square);
    QRect area;
    if (embedded) {
        area = parentWidget()->rect();
    } else {
        QScreen* screen = QGuiApplication::screenAt(anchor);
        if (!screen) screen = QGuiApplication::primaryScreen();
        area = screen ? screen->availableGeometry() : QRect(anchor, size());
    }
    move(qBound(area.left(), anchor.x() - width() / 2,
                qMax(area.left(), area.right() - width() + 1)),
         qBound(area.top(), anchor.y() - height(),
                qMax(area.top(), area.bottom() - height() + 1)));
    const bool pointsLeft = !parentWidget() || geometry().center().x() >=
        (embedded ? area : parentWidget()->geometry()).center().x();
    const int pixels = embedded ? qMin(400, qRound(2 * square * devicePixelRatioF())) : 400;
    if (m_bubble.width() != pixels || m_pointsLeft != pointsLeft) {
        m_pointsLeft = pointsLeft;
        m_bubble = portraitBubble(m_art, pointsLeft);
        if (pixels < m_bubble.width())
            m_bubble = m_bubble.scaled(pixels, pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        update();
    }
}

void StickerPopup::hideSticker()
{
    m_timer.stop();
    m_visible = false;
    // Drop the picture rather than only hiding it: six of these at 512 px are
    // cheap, but a hidden pixmap that nothing will ever look at again is not.
    m_art = QPixmap();
    m_bubble = QPixmap();
    hide();
}

double StickerPopup::stickerScale() const
{
    if (!m_visible || m_reducedMotion) return 1.0;
    if (m_elapsed < kPopSeconds)
        return 0.62 + 0.44 * (m_elapsed / kPopSeconds);
    // Overshoot and settle, so the sticker lands instead of merely inflating.
    if (m_elapsed < kPopSeconds + kSettleSeconds)
        return 1.06 - 0.06 * ((m_elapsed - kPopSeconds) / kSettleSeconds);
    return 1.0;
}

double StickerPopup::stickerOpacity() const
{
    if (!m_visible) return 0.0;
    if (m_reducedMotion) return 1.0;
    if (m_elapsed < 0.09) return m_elapsed / 0.09;
    const double fadeStart = kTotalSeconds - kFadeSeconds;
    if (m_elapsed <= fadeStart) return 1.0;
    if (m_elapsed >= kTotalSeconds) return 0.0;
    return 1.0 - (m_elapsed - fadeStart) / kFadeSeconds;
}

void StickerPopup::tick()
{
    m_elapsed = m_clock.nsecsElapsed() / 1e9;
    if (m_elapsed >= kTotalSeconds) {
        hideSticker();
        return;
    }
    // Stop waking every frame during the static hold.
    const double untilFade = kTotalSeconds - kFadeSeconds - m_elapsed;
    if (m_elapsed >= kPopSeconds + kSettleSeconds && untilFade > 0.016)
        m_timer.start(qCeil(untilFade * 1000));
    else if (m_timer.interval() != 16) m_timer.start(16);
    update();
}

void StickerPopup::paintEvent(QPaintEvent*)
{
    if (m_bubble.isNull()) return;
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    painter.setOpacity(stickerOpacity());
    const double scale = stickerScale();
    const QSizeF target(width() * scale, height() * scale);
    // Scaled about the bottom-centre, so the pop reads as growing out of the pet
    // rather than appearing from nowhere in the middle of the square.
    painter.drawPixmap(QRectF((width() - target.width()) / 2.0, height() - target.height(),
                              target.width(), target.height()),
                       m_bubble, QRectF(m_bubble.rect()));
}

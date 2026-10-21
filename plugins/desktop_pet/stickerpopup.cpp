#include "stickerpopup.h"

#include <QGuiApplication>
#include <QPainter>
#include <QScreen>

StickerPopup::StickerPopup(QWidget* parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                       | Qt::WindowDoesNotAcceptFocus)
{
    setObjectName(QStringLiteral("desktopPetSticker"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    // Decoration only: it must never swallow a click, and never take focus away
    // from the player that is actually playing the music.
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_QuitOnClose, false);
    setFocusPolicy(Qt::NoFocus);
    m_timer.setInterval(16);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &StickerPopup::tick);
}

void StickerPopup::showSticker(const QPixmap& art, int side, const QPoint& anchor)
{
    if (art.isNull()) {
        hideSticker();
        return;
    }
    m_art = art;
    const int square = qBound(96, side, 420);
    setFixedSize(square, square);

    QScreen* screen = QGuiApplication::screenAt(anchor);
    if (!screen) screen = QGuiApplication::primaryScreen();
    const QRect area = screen ? screen->availableGeometry()
                              : QRect(anchor, QSize(square, square));
    move(qBound(area.left(), anchor.x() - square / 2,
                qMax(area.left(), area.right() - square + 1)),
         qBound(area.top(), anchor.y() - square,
                qMax(area.top(), area.bottom() - square + 1)));

    m_elapsed = 0.0;
    m_visible = true;
    show();
    raise();
    m_clock.start();
    m_timer.start();
    update();
}

void StickerPopup::hideSticker()
{
    m_timer.stop();
    m_visible = false;
    // Drop the picture rather than only hiding it: six of these at 512 px are
    // cheap, but a hidden pixmap that nothing will ever look at again is not.
    m_art = QPixmap();
    hide();
}

double StickerPopup::stickerScale() const
{
    if (!m_visible) return 1.0;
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
    update();
}

void StickerPopup::paintEvent(QPaintEvent*)
{
    if (m_art.isNull()) return;
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    painter.setOpacity(stickerOpacity());
    const double scale = stickerScale();
    const QSizeF target(width() * scale, height() * scale);
    // Scaled about the bottom-centre, so the pop reads as growing out of the pet
    // rather than appearing from nowhere in the middle of the square.
    painter.drawPixmap(QRectF((width() - target.width()) / 2.0, height() - target.height(),
                              target.width(), target.height()),
                       m_art, QRectF(m_art.rect()));
}

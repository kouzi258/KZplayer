#include "homebuttonmotion.h"

#include "uimotion.h"
#include <QFocusEvent>
#include <QIcon>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include <QWidget>

#include <cmath>

namespace {
constexpr qreal pi = 3.14159265358979323846;
constexpr int hoverDelayMs = 60;
constexpr int vinylPeriodMs = 1800; // 33 1/3 rpm

qreal beat(qreal t, qreal at, qreal duration)
{
    const auto x = qBound(0.0, (t - at) / duration, 1.0);
    const auto wave = std::sin(pi * x);
    return wave * wave;
}

void sparkle(QPainter& painter, QPointF center, qreal radius, const QColor& color)
{
    if (radius < 0.15) return;
    painter.save();
    painter.translate(center);
    painter.scale(radius, radius);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    QPainterPath path;
    path.moveTo(0, -1);
    path.quadTo(0.12, -0.12, 0.88, 0);
    path.quadTo(0.12, 0.12, 0, 1);
    path.quadTo(-0.12, 0.12, -0.88, 0);
    path.quadTo(-0.12, -0.12, 0, -1);
    painter.drawPath(path);
    painter.restore();
}
}

HomeButtonMotion::HomeButtonMotion(QWidget* button)
    : QObject(button), m_button(button), m_gesture(this), m_tap(this)
{
    button->installEventFilter(this);
    m_gesture.setObjectName(QStringLiteral("homeGesture"));
    m_gesture.setDuration(1240);
    m_tap.setObjectName(QStringLiteral("homeTap"));
    m_tap.setDuration(440);
    for (auto* animation : {&m_gesture, &m_tap}) {
        animation->setStartValue(0.0);
        animation->setEndValue(1.0);
        connect(animation, &QVariantAnimation::valueChanged, this, [this] {
            if (!UiMotion::enabled(m_button)) reset();
            m_button->update();
        });
    }
}

void HomeButtonMotion::reset()
{
    m_gesture.stop();
    const QSignalBlocker blocker(&m_gesture);
    m_gesture.setCurrentTime(0);
    m_tap.stop();
    m_keyboardFocus = false;
    m_pointerInside = false;
}

void HomeButtonMotion::start(QVariantAnimation& animation)
{
    if (!UiMotion::enabled(m_button)) {
        reset();
        return;
    }
    // Re-entering before the hover has faded should not make the vinyl blink.
    // Both hosts expose hoverProgress. Clicks always start a fresh ripple.
    const bool resume = &animation == &m_gesture && m_button->property("hoverProgress").toReal() > 0.01;
    const int from = resume && m_pointerInside ? animation.currentTime() : 0;
    animation.stop();
    if (&animation == &m_gesture) animation.setLoopCount(m_pointerInside ? -1 : 1);
    animation.start();
    if (from) animation.setCurrentTime(from);
}

bool HomeButtonMotion::eventFilter(QObject*, QEvent* event)
{
    switch (event->type()) {
    case QEvent::FocusIn: {
        const auto reason = static_cast<QFocusEvent*>(event)->reason();
        m_keyboardFocus = reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason;
        if (m_keyboardFocus && !m_pointerInside) start(m_gesture);
        break;
    }
    case QEvent::FocusOut:
        m_keyboardFocus = false;
        if (!m_pointerInside) m_gesture.stop();
        break;
    case QEvent::Enter:
        m_pointerInside = true;
        start(m_gesture);
        break;
    case QEvent::Leave:
        // Keep this pose and ease it out with the existing hover fade.
        m_pointerInside = false;
        m_gesture.stop();
        break;
    case QEvent::MouseButtonPress: {
        auto* e = static_cast<QMouseEvent*>(event);
        if (e->button() == Qt::LeftButton) {
            m_origin = e->position();
            start(m_tap);
        }
        break;
    }
    case QEvent::KeyPress: {
        auto* e = static_cast<QKeyEvent*>(event);
        if (!e->isAutoRepeat() && (e->key() == Qt::Key_Space || e->key() == Qt::Key_Return
                                   || e->key() == Qt::Key_Enter)) {
            m_origin = QRectF(m_button->rect()).center();
            start(m_tap);
        }
        break;
    }
    case QEvent::Hide:
    case QEvent::EnabledChange:
    case QEvent::WindowDeactivate:
        reset();
        m_button->update();
        break;
    default:
        break;
    }
    return false;
}

qreal HomeButtonMotion::phase() const
{
    if (qApp->property("qtMusicReducedMotion").toBool()) return 0;
    const int elapsed = qMax(0, m_gesture.currentTime() - hoverDelayMs);
    if (m_gesture.loopCount() == 1) return elapsed / qreal(m_gesture.duration() - hoverDelayMs);
    return (elapsed % m_gesture.duration()) / qreal(m_gesture.duration());
}

qreal HomeButtonMotion::reveal() const
{
    // Use elapsed time, not loop-local phase. The record enters just once.
    const auto t = qBound(0., (m_gesture.currentTime() - hoverDelayMs) / 140., 1.);
    return 1 - std::pow(1 - t, 3);
}

void HomeButtonMotion::paintRipple(QPainter& painter, const QRectF& plate, qreal radius,
                                   const QColor& accent) const
{
    if (m_tap.state() != QAbstractAnimation::Running) return;
    const qreal t = m_tap.currentValue().toReal();
    const qreal dx = qMax(m_origin.x() - plate.left(), plate.right() - m_origin.x());
    const qreal dy = qMax(m_origin.y() - plate.top(), plate.bottom() - m_origin.y());
    const qreal size = std::hypot(dx, dy) * (1.0 - 0.96 * std::pow(1.0 - t, 2.3));
    painter.save();
    QPainterPath clip;
    clip.addRoundedRect(plate, radius, radius);
    painter.setClipPath(clip, Qt::IntersectClip);
    painter.setOpacity(0.17 * (1 - t));
    painter.setPen(Qt::NoPen);
    painter.setBrush(accent);
    painter.drawEllipse(m_origin, size, size);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(accent, 1.1));
    painter.setOpacity(0.28 * (1 - t));
    painter.drawEllipse(m_origin, size * 0.84, size * 0.84);
    painter.restore();
}

void HomeButtonMotion::paintRecord(QPainter& painter, const QPointF& center, qreal reveal,
                                   const QColor& ink, const QColor& paper, const QColor& accent) const
{
    const qreal t = phase();
    reveal *= this->reveal();
    if (reveal < 0.005 || !UiMotion::enabled(m_button)) return;
    const qreal swell = beat(t, 0.02, 0.43) + 0.70 * beat(t, 0.51, 0.42);
    painter.save();
    painter.translate(center + QPointF(12 * (1 - reveal), -1.5 * swell));
    painter.setOpacity(reveal);
    painter.setPen(Qt::NoPen);
    painter.setBrush(ink);
    painter.scale(0.75 + 0.25 * reveal + 0.08 * swell, 0.75 + 0.25 * reveal + 0.08 * swell);
    painter.drawEllipse(QPointF(), 9.5, 9.5);

    painter.save();
    const int elapsed = qMax(0, m_gesture.currentTime() - hoverDelayMs);
    painter.rotate(360.0 * (elapsed % vinylPeriodMs) / vinylPeriodMs);
    painter.setOpacity(reveal * 0.38);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(paper, 0.65));
    for (qreal r : {5.6, 7.6}) painter.drawEllipse(QPointF(), r, r);
    painter.setPen(Qt::NoPen);
    painter.setBrush(paper);
    for (int angle : {42, 222})
        painter.drawPie(QRectF(-9, -9, 18, 18), angle * 16, 23 * 16);
    painter.restore();

    painter.setBrush(accent);
    painter.drawEllipse(QPointF(), 4.25, 4.25);
    painter.setBrush(paper);
    painter.drawEllipse(QPointF(), 1.2, 1.2);
    painter.setPen(QPen(accent, 1.65, Qt::SolidLine, Qt::RoundCap));
    for (int i = 0; i < 5; ++i) {
        const auto pulse = 0.5 - 0.5 * std::cos(4 * pi * t - i * 0.88);
        const auto wave = pulse * (0.8 + 0.2 * std::sin(2 * pi * t + i));
        const qreal h = (i % 2 == 0 ? 0.85 : 2.1) + wave * (i == 2 ? 7.0 : 5.0);
        const qreal x = -29.0 + i * 3.5;
        painter.drawLine(QPointF(x, -h), QPointF(x, h));
    }
    painter.restore();
}

void HomeButtonMotion::paintReaction(QPainter& painter, const QPointF& center, const QIcon& icon,
                                     qreal hover, const QColor& accent) const
{
    if (hover <= 0 && !tapping()) return;
    const bool animate = UiMotion::enabled(m_button);
    const qreal progress = animate ? qMax(hover * reveal(), tapping() ? 1.0 : 0.0) : hover;
    if (progress < 0.005) return;
    const qreal t = animate ? phase() : 0.0;
    const qreal bounce = beat(t, 0.09, 0.42) + 0.65 * beat(t, 0.58, 0.36);
    const qreal size = 30 * (0.7 + 0.3 * progress) + 2 * bounce;
    const auto face = icon.pixmap(QSize(34, 34), m_button->devicePixelRatioF(), QIcon::Active,
                                  tapping() ? QIcon::On : QIcon::Off);
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setOpacity(progress);
    painter.translate(center + QPointF(-8 * (1 - progress), 1 - 2 * bounce));
    painter.rotate(5 * std::sin(2 * pi * t));
    painter.drawPixmap(QRectF(-size / 2, -size / 2, size, size), face, face.rect());
    sparkle(painter, QPointF(-16, -7), 1.5 + 1.5 * bounce, accent);
    painter.restore();
}

void HomeButtonMotion::transformIcon(QPainter& painter, const QPointF& center, const QString& stem,
                                     qreal hover, const QColor& accent) const
{
    if (hover <= 0 && m_tap.state() == QAbstractAnimation::Stopped) return;
    if (!UiMotion::enabled(m_button)) return;
    const qreal t = phase();
    const qreal tap = m_tap.state() == QAbstractAnimation::Running ? m_tap.currentValue().toReal() : 1.0;
    const qreal pop = beat(t, 0, 0.43);
    const qreal echo = beat(t, 0.27, 0.44);
    const qreal wobble = std::sin(4.0 * pi * t) * std::pow(1.0 - t, 1.65);
    qreal scale = 1 + 0.06 * hover - 0.13 * beat(tap, 0, 0.29) + 0.10 * beat(tap, 0.21, 0.56);
    qreal rotation = 0;
    qreal y = 0;
    if (stem == "settings") {
        // Eight identical teeth make 45 degrees a seamless visual period.
        rotation = std::remainder(90.0 * t, 45.0);
    } else if (stem == "Email" || stem == "skin") {
        rotation = (stem == "skin" ? 14 : -11) * wobble;
        y = -1.9 * pop;
        sparkle(painter, center + QPointF(10, -9), hover * 3.6 * beat(t, 0.18, 0.50), accent);
    } else if (stem == "upload" || stem == "download") {
        y = (stem == "upload" ? -1 : 1) * (1.7 * pop - 0.8 * echo);
    } else if (stem == "like" || stem == "like_2") {
        scale += hover * (0.23 * beat(t, 0, 0.32) + 0.17 * beat(t, 0.27, 0.38));
    } else if (stem == "phone") {
        rotation = 10 * std::sin(12 * pi * t) * beat(t, 0, 0.52);
    } else if (stem == "music" || stem == "rec" || stem == "radio" || stem.isEmpty()) {
        rotation = -16 * wobble;
        y = -2.8 * pop - 1.4 * beat(t, 0.4, 0.35);
        if (stem.isEmpty()) {
            scale += 0.22 * hover;
            sparkle(painter, center + QPointF(10, -9), hover * 3.5 * beat(t, 0.16, 0.46), accent);
        }
    } else {
        y = -1.4 * pop;
    }
    painter.translate(center + QPointF(0, y * hover));
    painter.rotate(rotation * hover);
    painter.scale(scale, scale);
    painter.translate(-center);
}

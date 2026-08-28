#include "vinylrecordwidget.h"

#include <QConicalGradient>
#include <QHideEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QEasingCurve>
#include <QShowEvent>
#include <QSizePolicy>
#include <QTimer>
#include <QVariantAnimation>

#include <cmath>

VinylRecordWidget::VinylRecordWidget(QWidget* parent)
    : ThemeAwareWidget(parent)
    , m_rotationTimer(new QTimer(this))
    , m_stopAnimation(new QVariantAnimation(this))
    , m_coverTransition(new QVariantAnimation(this))
{
    setMinimumSize(220, 220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_rotationTimer->setTimerType(Qt::PreciseTimer);
    m_rotationTimer->setInterval(33);
    connect(m_rotationTimer, &QTimer::timeout, this, [this]() {
        const qint64 elapsedMs = qMax<qint64>(0, m_elapsed.restart());
        m_angle = std::fmod(m_angle + elapsedMs * 0.015, 360.0);
        update();
    });
    m_stopAnimation->setDuration(280);
    m_stopAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_stopAnimation,
            &QVariantAnimation::valueChanged,
            this,
            [this](const QVariant& value) {
        m_angle = std::fmod(value.toReal(), 360.0);
        update();
    });
    m_coverTransition->setDuration(220);
    m_coverTransition->setEasingCurve(QEasingCurve::InOutCubic);
    connect(m_coverTransition,
            &QVariantAnimation::valueChanged,
            this,
            [this](const QVariant& value) {
        m_coverTransitionProgress = value.toReal();
        update();
    });
    connect(m_coverTransition,
            &QVariantAnimation::finished,
            this,
            [this]() {
        m_previousCover = QPixmap();
    });
}

void VinylRecordWidget::setCoverPixmap(const QPixmap& cover)
{
    if (m_cover.cacheKey() == cover.cacheKey())
    {
        return;
    }

    m_coverTransition->stop();
    if (isVisible() && !m_cover.isNull() && !cover.isNull())
    {
        m_previousCover = m_cover;
        m_cover = cover;
        m_coverTransitionProgress = 0.0;
        m_coverTransition->setStartValue(0.0);
        m_coverTransition->setEndValue(1.0);
        m_coverTransition->start();
        return;
    }

    m_cover = cover;
    m_previousCover = QPixmap();
    m_coverTransitionProgress = 1.0;
    update();
}

void VinylRecordWidget::setPlaying(bool playing)
{
    if (m_playing == playing)
    {
        return;
    }
    const bool wasPlaying = m_playing;
    m_playing = playing;
    if (!playing && wasPlaying && m_animationEnabled && isVisible())
    {
        m_rotationTimer->stop();
        m_stopAnimation->stop();
        m_stopAnimation->setStartValue(m_angle);
        m_stopAnimation->setEndValue(m_angle + 9.0);
        m_stopAnimation->start();
        return;
    }
    updateAnimationState();
}

void VinylRecordWidget::setAnimationEnabled(bool enabled)
{
    if (m_animationEnabled == enabled)
    {
        return;
    }
    m_animationEnabled = enabled;
    if (!enabled)
    {
        m_rotationTimer->stop();
        m_stopAnimation->stop();
        m_coverTransition->stop();
        m_previousCover = QPixmap();
        m_coverTransitionProgress = 1.0;
        update();
        return;
    }
    updateAnimationState();
}

void VinylRecordWidget::setAudioEnergy(qreal rms, qreal peak)
{
    const qreal boundedRms = qBound<qreal>(0.0, rms, 1.0);
    const qreal boundedPeak = qBound<qreal>(0.0, peak, 1.0);
    if (qAbs(m_audioRms - boundedRms) < 0.006
        && qAbs(m_audioPeak - boundedPeak) < 0.008)
    {
        return;
    }
    m_audioRms = boundedRms;
    m_audioPeak = boundedPeak;
    update();
}

QSize VinylRecordWidget::sizeHint() const
{
    return QSize(390, 390);
}

void VinylRecordWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    const qreal diameter = qMax<qreal>(
        0.0,
        qMin(width(), height()) - 28.0);
    const QRectF discRect(
        (width() - diameter) / 2.0,
        (height() - diameter) / 2.0,
        diameter,
        diameter);
    if (discRect.isEmpty())
    {
        return;
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    QColor shadow = themeColor(
        QStringLiteral("color.textPrimary"),
        palette().color(QPalette::Shadow));
    shadow.setAlpha(42);
    painter.setPen(Qt::NoPen);
    painter.setBrush(shadow);
    painter.drawEllipse(discRect.translated(0, 10));

    if (m_audioPeak > 0.02)
    {
        QColor pulse = themeColor(
            QStringLiteral("color.accent"),
            palette().color(QPalette::Highlight));
        pulse.setAlphaF(qBound(
            0.0,
            m_audioPeak * 0.28,
            0.28));
        painter.setPen(QPen(pulse,
                            2.0 + m_audioPeak * 4.0));
        painter.setBrush(Qt::NoBrush);
        const qreal glowInset =
            4.0 - m_audioPeak * 3.0;
        painter.drawEllipse(
            discRect.adjusted(glowInset,
                              glowInset,
                              -glowInset,
                              -glowInset));
    }

    painter.save();
    painter.translate(discRect.center());
    const qreal pulseScale =
        1.0 + m_audioRms * 0.018 + m_audioPeak * 0.008;
    painter.scale(pulseScale, pulseScale);
    painter.rotate(m_angle);
    painter.translate(-discRect.center());

    const QColor accent = themeColor(
        QStringLiteral("color.accent"),
        palette().color(QPalette::Highlight));
    const QColor secondary = themeColor(
        QStringLiteral("color.accentSecondary"),
        palette().color(QPalette::LinkVisited));
    const QColor recordBase = themeColor(
        QStringLiteral("color.playerRecordBase"),
        QColor(QStringLiteral("#0A0E13")));
    const QColor recordHighlight = themeColor(
        QStringLiteral("color.playerRecordHighlight"),
        QColor(QStringLiteral("#283440")));
    const QColor spindle = themeColor(
        QStringLiteral("color.playerRecordSpindle"),
        QColor(QStringLiteral("#EEF3F7")));

    QConicalGradient sheen(discRect.center(), 20);
    sheen.setColorAt(0.0, recordBase);
    sheen.setColorAt(0.18, recordHighlight);
    sheen.setColorAt(0.36, recordBase.darker(112));
    sheen.setColorAt(0.62, accent.darker(320));
    sheen.setColorAt(0.82, recordHighlight.darker(120));
    sheen.setColorAt(1.0, recordBase);
    painter.setBrush(sheen);
    painter.setPen(QPen(QColor(255, 255, 255, 34), 1.0));
    painter.drawEllipse(discRect);

    for (int ring = 1; ring <= 14; ++ring)
    {
        const qreal inset = diameter * (0.035 + ring * 0.022);
        QColor groove = ring % 3 == 0 ? secondary : QColor(Qt::white);
        groove.setAlpha(ring % 3 == 0 ? 30 : 18);
        painter.setPen(QPen(groove, 0.8));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(discRect.adjusted(inset, inset, -inset, -inset));
    }

    const qreal labelDiameter = diameter * 0.42;
    const QRectF labelRect(
        discRect.center().x() - labelDiameter / 2.0,
        discRect.center().y() - labelDiameter / 2.0,
        labelDiameter,
        labelDiameter);
    QPainterPath clip;
    clip.addEllipse(labelRect);
    painter.setClipPath(clip);
    if (!m_cover.isNull())
    {
        const auto drawCover = [&painter, &labelRect](
                                   const QPixmap& pixmap,
                                   qreal opacity) {
            if (pixmap.isNull() || opacity <= 0.0)
            {
                return;
            }
            const QPixmap scaled = pixmap.scaled(
                labelRect.size().toSize(),
                Qt::KeepAspectRatioByExpanding,
                Qt::SmoothTransformation);
            const QPointF topLeft(
                labelRect.center().x() - scaled.width() / 2.0,
                labelRect.center().y() - scaled.height() / 2.0);
            painter.save();
            painter.setOpacity(opacity);
            painter.drawPixmap(topLeft, scaled);
            painter.restore();
        };
        drawCover(m_previousCover,
                  1.0 - m_coverTransitionProgress);
        drawCover(m_cover, m_coverTransitionProgress);
    }
    else
    {
        QRadialGradient labelGradient(labelRect.center(),
                                      labelDiameter / 2.0);
        labelGradient.setColorAt(0.0, secondary.lighter(145));
        labelGradient.setColorAt(0.58, accent);
        labelGradient.setColorAt(1.0, accent.darker(160));
        painter.fillPath(clip, labelGradient);
    }
    painter.setClipping(false);

    painter.setPen(QPen(QColor(255, 255, 255, 92), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(labelRect);
    painter.setPen(Qt::NoPen);
    painter.setBrush(spindle);
    painter.drawEllipse(discRect.center(), diameter * 0.016, diameter * 0.016);
    painter.restore();
}

void VinylRecordWidget::showEvent(QShowEvent* event)
{
    ThemeAwareWidget::showEvent(event);
    updateAnimationState();
}

void VinylRecordWidget::hideEvent(QHideEvent* event)
{
    m_rotationTimer->stop();
    m_stopAnimation->stop();
    m_coverTransition->stop();
    m_previousCover = QPixmap();
    m_coverTransitionProgress = 1.0;
    ThemeAwareWidget::hideEvent(event);
}

void VinylRecordWidget::updateAnimationState()
{
    if (m_playing && m_animationEnabled && isVisible())
    {
        m_stopAnimation->stop();
        m_elapsed.restart();
        m_rotationTimer->start();
    }
    else
    {
        m_rotationTimer->stop();
    }
}

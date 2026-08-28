#include "ambientbackgroundwidget.h"

#include <QHideEvent>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QEasingCurve>
#include <QVariantAnimation>

namespace
{
QColor mixedColor(const QColor& from, const QColor& to, qreal amount)
{
    const qreal bounded = qBound<qreal>(0.0, amount, 1.0);
    return QColor::fromRgbF(
        from.redF() + (to.redF() - from.redF()) * bounded,
        from.greenF() + (to.greenF() - from.greenF()) * bounded,
        from.blueF() + (to.blueF() - from.blueF()) * bounded,
        1.0);
}

QColor averageColor(const QImage& image, int firstX, int lastX)
{
    quint64 red = 0;
    quint64 green = 0;
    quint64 blue = 0;
    quint64 count = 0;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = firstX; x < lastX; ++x)
        {
            const QColor color = image.pixelColor(x, y);
            if (color.alpha() < 32)
            {
                continue;
            }
            red += color.red();
            green += color.green();
            blue += color.blue();
            ++count;
        }
    }

    if (count == 0)
    {
        return {};
    }
    return QColor(static_cast<int>(red / count),
                  static_cast<int>(green / count),
                  static_cast<int>(blue / count));
}
}

AmbientBackgroundWidget::AmbientBackgroundWidget(QWidget* parent)
    : ThemeAwareWidget(parent)
    , m_transition(new QVariantAnimation(this))
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_transition->setDuration(520);
    m_transition->setEasingCurve(QEasingCurve::InOutCubic);
    connect(m_transition,
            &QVariantAnimation::valueChanged,
            this,
            [this](const QVariant& value) {
        const qreal progress = value.toReal();
        m_primary = mixedColor(m_fromPrimary, m_targetPrimary, progress);
        m_secondary = mixedColor(m_fromSecondary, m_targetSecondary, progress);
        m_tertiary = mixedColor(m_fromTertiary, m_targetTertiary, progress);
        update();
    });
    updateTargetColors(false);
}

void AmbientBackgroundWidget::setCoverPixmap(const QPixmap& cover)
{
    m_cover = cover;
    updateTargetColors(isVisible() && m_animationEnabled);
}

void AmbientBackgroundWidget::setAnimationEnabled(bool enabled)
{
    if (m_animationEnabled == enabled)
    {
        return;
    }

    m_animationEnabled = enabled;
    if (!enabled)
    {
        m_transition->stop();
        m_primary = m_targetPrimary;
        m_secondary = m_targetSecondary;
        m_tertiary = m_targetTertiary;
        update();
    }
}

void AmbientBackgroundWidget::setAudioEnergy(
    qreal rms,
    qreal beatStrength)
{
    const qreal boundedRms = qBound<qreal>(0.0, rms, 1.0);
    const qreal boundedBeat =
        qBound<qreal>(0.0, beatStrength, 1.0);
    if (qAbs(m_audioRms - boundedRms) < 0.008
        && qAbs(m_beatStrength - boundedBeat) < 0.015)
    {
        return;
    }
    m_audioRms = boundedRms;
    m_beatStrength = boundedBeat;
    update();
}

void AmbientBackgroundWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const int lift =
        qRound(m_audioRms * 16.0 + m_beatStrength * 12.0);
    QLinearGradient diagonal(rect().topLeft(), rect().bottomRight());
    diagonal.setColorAt(0.0, m_primary.lighter(100 + lift));
    diagonal.setColorAt(0.48, m_secondary.lighter(100 + lift / 2));
    diagonal.setColorAt(1.0, m_tertiary.lighter(100 + lift));
    painter.fillRect(rect(), diagonal);

    QColor veil = themeColor(
        QStringLiteral("color.windowBg"),
        palette().color(QPalette::Window));
    veil.setAlpha(qBound(30,
                         54 - qRound(m_audioRms * 18.0),
                         54));
    QLinearGradient vertical(rect().topLeft(), rect().bottomLeft());
    vertical.setColorAt(0.0, veil.lighter(112));
    vertical.setColorAt(0.55, QColor(veil.red(), veil.green(), veil.blue(), 14));
    vertical.setColorAt(1.0, veil.darker(106));
    painter.fillRect(rect(), vertical);
}

void AmbientBackgroundWidget::hideEvent(QHideEvent* event)
{
    m_transition->stop();
    m_primary = m_targetPrimary;
    m_secondary = m_targetSecondary;
    m_tertiary = m_targetTertiary;
    ThemeAwareWidget::hideEvent(event);
}

void AmbientBackgroundWidget::onThemeChanged()
{
    updateTargetColors(isVisible() && m_animationEnabled);
}

void AmbientBackgroundWidget::updateTargetColors(bool animated)
{
    const QColor base = themeColor(
        QStringLiteral("color.windowBg"),
        palette().color(QPalette::Window));
    const QColor accent = themeColor(
        QStringLiteral("color.accent"),
        palette().color(QPalette::Highlight));
    const QColor secondaryAccent = themeColor(
        QStringLiteral("color.accentSecondary"),
        palette().color(QPalette::LinkVisited));

    QVector<QColor> samples = sampledColors();
    if (samples.size() != 3
        || !samples.at(0).isValid()
        || !samples.at(1).isValid()
        || !samples.at(2).isValid())
    {
        samples = {accent, secondaryAccent, base};
    }

    const bool dark = base.lightness() < 128;
    const qreal coverAmount = dark ? 0.30 : 0.20;
    m_targetPrimary = mixedColor(base, samples.at(0), coverAmount);
    m_targetSecondary = mixedColor(
        mixedColor(base, accent, dark ? 0.16 : 0.10),
        samples.at(1),
        coverAmount);
    m_targetTertiary = mixedColor(
        mixedColor(base, secondaryAccent, dark ? 0.14 : 0.08),
        samples.at(2),
        coverAmount);

    if (!animated || !m_primary.isValid())
    {
        m_transition->stop();
        m_primary = m_targetPrimary;
        m_secondary = m_targetSecondary;
        m_tertiary = m_targetTertiary;
        update();
        return;
    }

    m_fromPrimary = m_primary;
    m_fromSecondary = m_secondary;
    m_fromTertiary = m_tertiary;
    m_transition->stop();
    m_transition->setStartValue(0.0);
    m_transition->setEndValue(1.0);
    m_transition->start();
}

QVector<QColor> AmbientBackgroundWidget::sampledColors() const
{
    if (m_cover.isNull())
    {
        return {};
    }

    const QImage image = m_cover.toImage()
                             .scaled(36,
                                     36,
                                     Qt::IgnoreAspectRatio,
                                     Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_ARGB32);
    if (image.isNull())
    {
        return {};
    }

    return {
        averageColor(image, 0, 12),
        averageColor(image, 12, 24),
        averageColor(image, 24, 36)
    };
}

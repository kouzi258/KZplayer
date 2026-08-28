#include "audiohorizonwidget.h"

#include <QLinearGradient>
#include <QPainter>
#include <QSizePolicy>

AudioHorizonWidget::AudioHorizonWidget(QWidget* parent)
    : ThemeAwareWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMinimumHeight(54);
    setMaximumHeight(72);
}

void AudioHorizonWidget::setLevels(
    const std::array<float, AudioAnalysis::SpectrumBandCount>& bands,
    float rms,
    float beatStrength)
{
    m_bands = bands;
    m_rms = qBound(0.0F, rms, 1.0F);
    m_beatStrength = qBound(0.0F, beatStrength, 1.0F);
    update();
}

void AudioHorizonWidget::reset()
{
    m_bands.fill(0.0F);
    m_rms = 0.0F;
    m_beatStrength = 0.0F;
    update();
}

QSize AudioHorizonWidget::sizeHint() const
{
    return QSize(420, 62);
}

void AudioHorizonWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QColor accent = themeColor(
        QStringLiteral("color.accent"),
        palette().color(QPalette::Highlight));
    const QColor secondary = themeColor(
        QStringLiteral("color.accentSecondary"),
        palette().color(QPalette::LinkVisited));
    const QColor quiet = themeColor(
        QStringLiteral("color.borderSubtle"),
        palette().color(QPalette::Mid));

    const qreal centerY = height() / 2.0;
    QColor baseline = quiet;
    baseline.setAlpha(80);
    painter.setPen(QPen(baseline, 1.0));
    painter.drawLine(QPointF(8.0, centerY),
                     QPointF(width() - 8.0, centerY));

    constexpr int BandCount = AudioAnalysis::SpectrumBandCount;
    const qreal availableWidth = qMax(1, width() - 24);
    const qreal gap = qMax(3.0, availableWidth * 0.012);
    const qreal barWidth =
        (availableWidth - gap * (BandCount - 1)) / BandCount;
    const qreal maximumHalfHeight = qMax(2.0, centerY - 5.0);

    for (int band = 0; band < BandCount; ++band)
    {
        const float level = qBound(
            0.0F,
            m_bands[static_cast<std::size_t>(band)],
            1.0F);
        const qreal halfHeight =
            qMax(1.5,
                 maximumHalfHeight
                     * (0.08 + level * 0.82
                        + m_rms * 0.10));
        const qreal x =
            12.0 + band * (barWidth + gap);
        const QRectF barRect(
            x,
            centerY - halfHeight,
            barWidth,
            halfHeight * 2.0);

        QColor top = band < BandCount / 2
            ? accent
            : secondary;
        QColor bottom = band < BandCount / 2
            ? secondary
            : accent;
        top.setAlphaF(qBound(
            0.30,
            0.48 + level * 0.42
                + m_beatStrength * 0.10,
            1.0));
        bottom.setAlphaF(qBound(
            0.22,
            0.34 + level * 0.38,
            0.90));
        QLinearGradient gradient(
            barRect.topLeft(),
            barRect.bottomLeft());
        gradient.setColorAt(0.0, top);
        gradient.setColorAt(0.5, bottom);
        gradient.setColorAt(1.0, top);
        painter.setPen(Qt::NoPen);
        painter.setBrush(gradient);
        painter.drawRoundedRect(
            barRect,
            qMin(4.0, barWidth / 2.0),
            qMin(4.0, barWidth / 2.0));
    }
}

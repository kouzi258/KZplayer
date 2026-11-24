#include "musicslider.h"

#include <QMouseEvent>
#include <QPainter>

MusicSlider::MusicSlider(QWidget* parent)
    : ThemeAwareWidget(parent)
{
    setCursor(Qt::PointingHandCursor);
    setMinimumHeight(20);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

MusicSlider::~MusicSlider() = default;

void MusicSlider::setStep(float ratio)
{
    const float bounded = qBound(0.0F, ratio, 1.0F);
    if (qFuzzyCompare(m_ratio, bounded))
    {
        return;
    }
    m_ratio = bounded;
    update();
}

float MusicSlider::step() const
{
    return m_ratio;
}

QSize MusicSlider::sizeHint() const
{
    return QSize(480, 20);
}

void MusicSlider::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    const QColor track = themeColor(
        QStringLiteral("color.border"),
        palette().color(QPalette::Mid));
    const QColor accent = themeColor(
        QStringLiteral("color.accent"),
        palette().color(QPalette::Highlight));
    const QColor panel = themeColor(
        QStringLiteral("color.elevatedBg"),
        palette().color(QPalette::AlternateBase));

    const qreal centerY = height() / 2.0;
    const QRectF trackRect(8, centerY - 2, qMax(0, width() - 16), 4);
    const qreal progressWidth = trackRect.width() * m_ratio;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(track);
    painter.drawRoundedRect(trackRect, 2, 2);

    if (progressWidth > 0)
    {
        painter.setBrush(accent);
        painter.drawRoundedRect(
            QRectF(trackRect.left(), trackRect.top(), progressWidth, trackRect.height()),
            2,
            2);
    }

    const qreal handleX = trackRect.left() + progressWidth;
    painter.setBrush(panel);
    painter.setPen(QPen(accent, 2));
    painter.drawEllipse(QPointF(handleX, centerY), 5, 5);
}

void MusicSlider::mouseMoveEvent(QMouseEvent* event)
{
    if (event && event->buttons().testFlag(Qt::LeftButton))
    {
        updateFromPosition(event->position().toPoint().x(), false);
    }
    ThemeAwareWidget::mouseMoveEvent(event);
}

void MusicSlider::mousePressEvent(QMouseEvent* event)
{
    if (event && event->button() == Qt::LeftButton)
    {
        updateFromPosition(event->position().toPoint().x(), false);
    }
    ThemeAwareWidget::mousePressEvent(event);
}

void MusicSlider::mouseReleaseEvent(QMouseEvent* event)
{
    if (event && event->button() == Qt::LeftButton)
    {
        updateFromPosition(event->position().toPoint().x(), true);
    }
    ThemeAwareWidget::mouseReleaseEvent(event);
}

void MusicSlider::updateFromPosition(int x, bool emitPosition)
{
    const int usableWidth = qMax(1, width() - 16);
    m_ratio = qBound(0.0F,
                     static_cast<float>(x - 8) / static_cast<float>(usableWidth),
                     1.0F);
    update();
    if (emitPosition)
    {
        emit setMusicSliderPositon(m_ratio);
    }
    else
    {
        emit seekPreviewed(m_ratio);
    }
}

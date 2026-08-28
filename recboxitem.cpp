#include "recboxitem.h"

#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

RecBoxItem::RecBoxItem(QWidget* parent)
    : QWidget(parent)
{
    setCursor(Qt::PointingHandCursor);
    setMinimumSize(140, 132);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

RecBoxItem::~RecBoxItem() = default;

void RecBoxItem::setRecText(const QString& text)
{
    m_text = text;
    setToolTip(text);
    update();
}

void RecBoxItem::setRecImage(const QString& imagePath)
{
    m_image.load(imagePath);
    update();
}

QSize RecBoxItem::sizeHint() const
{
    return QSize(180, 140);
}

void RecBoxItem::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    const QRect imageRect = rect().adjusted(4, 4, -4, -32);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    QPainterPath clip;
    clip.addRoundedRect(imageRect, 6, 6);
    painter.save();
    painter.setClipPath(clip);
    if (!m_image.isNull())
    {
        painter.drawPixmap(
            imageRect,
            m_image.scaled(imageRect.size(),
                           Qt::KeepAspectRatioByExpanding,
                           Qt::SmoothTransformation));
    }
    else
    {
        painter.fillRect(imageRect, palette().color(QPalette::AlternateBase));
    }
    if (m_hovered)
    {
        QColor overlay = palette().color(QPalette::Highlight);
        overlay.setAlpha(42);
        painter.fillRect(imageRect, overlay);
    }
    painter.restore();

    QFont textFont = font();
    textFont.setPointSize(10);
    textFont.setWeight(QFont::Medium);
    painter.setFont(textFont);
    painter.setPen(palette().color(QPalette::WindowText));
    painter.drawText(QRect(6, height() - 26, width() - 12, 22),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     painter.fontMetrics().elidedText(
                         m_text,
                         Qt::ElideRight,
                         width() - 12));
}

void RecBoxItem::mouseReleaseEvent(QMouseEvent* event)
{
    if (event && event->button() == Qt::LeftButton && !m_text.trimmed().isEmpty())
    {
        emit keywordRequested(m_text.trimmed());
    }
    QWidget::mouseReleaseEvent(event);
}

void RecBoxItem::enterEvent(QEnterEvent* event)
{
    m_hovered = true;
    update();
    QWidget::enterEvent(event);
}

void RecBoxItem::leaveEvent(QEvent* event)
{
    m_hovered = false;
    update();
    QWidget::leaveEvent(event);
}

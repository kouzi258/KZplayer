#include "immersivelyricsview.h"

#include <QFontMetrics>
#include <QPainter>
#include <QEasingCurve>
#include <QVariantAnimation>

ImmersiveLyricsView::ImmersiveLyricsView(QWidget* parent)
    : ThemeAwareWidget(parent)
    , m_transition(new QVariantAnimation(this))
{
    setMinimumWidth(230);
    m_transition->setDuration(240);
    m_transition->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_transition,
            &QVariantAnimation::valueChanged,
            this,
            [this](const QVariant& value) {
        m_transitionProgress = value.toReal();
        update();
    });
}

void ImmersiveLyricsView::renderLyrics(
    const ImmersiveLyricsSnapshot& snapshot)
{
    if (m_snapshot.currentLine == snapshot.currentLine
        && m_snapshot.hasLyrics == snapshot.hasLyrics
        && m_snapshot.previousLines == snapshot.previousLines
        && m_snapshot.nextLines == snapshot.nextLines)
    {
        return;
    }

    m_snapshot = snapshot;
    if (!isVisible())
    {
        m_transition->stop();
        m_transitionProgress = 1.0;
        update();
        return;
    }
    m_transition->stop();
    m_transition->setStartValue(0.0);
    m_transition->setEndValue(1.0);
    m_transition->start();
}

QSize ImmersiveLyricsView::sizeHint() const
{
    return QSize(310, 420);
}

void ImmersiveLyricsView::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::TextAntialiasing);

    const QColor primary = themeColor(
        QStringLiteral("color.textPrimary"),
        palette().color(QPalette::WindowText));
    const QColor secondary = themeColor(
        QStringLiteral("color.textSecondary"),
        palette().color(QPalette::PlaceholderText));
    const QColor accent = themeColor(
        QStringLiteral("color.accent"),
        palette().color(QPalette::Highlight));

    QFont headingFont = font();
    headingFont.setPointSize(10);
    headingFont.setWeight(QFont::DemiBold);
    painter.setFont(headingFont);
    painter.setPen(secondary);
    painter.drawText(QRectF(4, 10, width() - 8, 26),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("同步歌词"));

    const QStringList lines = visibleLines();
    const qreal rowHeight = qBound<qreal>(50.0, height() / 7.2, 76.0);
    const qreal centerY = height() * 0.5;
    const qreal offset = (1.0 - m_transitionProgress) * 14.0;
    for (int index = 0; index < lines.size(); ++index)
    {
        const int distance = qAbs(index - 2);
        QFont lineFont = font();
        lineFont.setPointSize(index == 2 ? 20 : (distance == 1 ? 12 : 10));
        lineFont.setWeight(index == 2 ? QFont::DemiBold : QFont::Normal);
        painter.setFont(lineFont);

        QColor color = index == 2 ? accent : (distance == 1 ? primary : secondary);
        color.setAlpha(index == 2 ? 255 : (distance == 1 ? 174 : 104));
        painter.setPen(color);

        const qreal y = centerY + (index - 2) * rowHeight + offset;
        const QRectF lineRect(18,
                              y - rowHeight / 2.0,
                              qMax(0, width() - 22),
                              rowHeight);
        if (index == 2 && !lines.at(index).isEmpty())
        {
            QColor marker = accent;
            marker.setAlpha(210);
            painter.fillRect(QRectF(3,
                                    y - rowHeight * 0.28,
                                    3,
                                    rowHeight * 0.56),
                             marker);
        }
        const QString elided = QFontMetrics(lineFont).elidedText(
            lines.at(index),
            Qt::ElideRight,
            qMax(0, width() - 22));
        painter.drawText(lineRect,
                         Qt::AlignLeft | Qt::AlignVCenter,
                         elided);
    }
}

QStringList ImmersiveLyricsView::visibleLines() const
{
    if (!m_snapshot.hasLyrics)
    {
        return {
            QString(),
            QString(),
            QStringLiteral("当前歌曲暂无歌词"),
            QString(),
            QString()
        };
    }

    QStringList lines;
    lines.reserve(5);
    lines.append(m_snapshot.previousLines.value(0));
    lines.append(m_snapshot.previousLines.value(1));
    lines.append(m_snapshot.currentLine);
    lines.append(m_snapshot.nextLines.value(0));
    lines.append(m_snapshot.nextLines.value(1));
    while (lines.size() < 5)
    {
        lines.append(QString());
    }
    return lines;
}

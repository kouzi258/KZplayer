#include "btform.h"

#include "duotoneiconrenderer.h"

#include <QEasingCurve>
#include <QEnterEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>

namespace
{
QColor mixedColor(const QColor& from, const QColor& to, qreal progress)
{
    const qreal bounded = qBound<qreal>(0.0, progress, 1.0);
    return QColor::fromRgbF(
        from.redF() + (to.redF() - from.redF()) * bounded,
        from.greenF() + (to.greenF() - from.greenF()) * bounded,
        from.blueF() + (to.blueF() - from.blueF()) * bounded);
}
}

BtForm::BtForm(QWidget* parent)
    : ThemeAwareWidget(parent)
    , m_hoverAnimation(new QPropertyAnimation(this,
                                               "hoverProgress",
                                               this))
    , m_activeAnimation(new QPropertyAnimation(this,
                                               "activeProgress",
                                               this))
{
    setCursor(Qt::PointingHandCursor);
    setMinimumHeight(38);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_hoverAnimation->setDuration(150);
    m_hoverAnimation->setEasingCurve(QEasingCurve::OutCubic);
    m_activeAnimation->setDuration(180);
    m_activeAnimation->setEasingCurve(QEasingCurve::OutCubic);
}

BtForm::~BtForm() = default;

void BtForm::setIconAndText(const QString& iconPath,
                            const QString& text,
                            int newPageId)
{
    m_iconStem = DuotoneIconRenderer::stemFromLegacyPath(iconPath);
    m_icon = QIcon(iconPath);
    m_text = text;
    m_pageId = newPageId;
    setAccessibleName(text);
    update();
}

void BtForm::setIconAndText(const QIcon& icon,
                            const QString& text,
                            int newPageId)
{
    m_iconStem.clear();
    m_icon = icon;
    m_text = text;
    m_pageId = newPageId;
    setAccessibleName(text);
    update();
}

int BtForm::getPageId() const
{
    return m_pageId;
}

void BtForm::clearBackground()
{
    setActive(false);
}

void BtForm::showAnimal(bool isShow)
{
    setActive(isShow);
}

void BtForm::setActive(bool active)
{
    if (m_active == active)
    {
        return;
    }
    m_active = active;
    animateTo(m_activeAnimation, active ? 1.0 : 0.0);
}

bool BtForm::isActive() const
{
    return m_active;
}

qreal BtForm::hoverProgress() const
{
    return m_hoverProgress;
}

void BtForm::setHoverProgress(qreal progress)
{
    m_hoverProgress = qBound<qreal>(0.0, progress, 1.0);
    update();
}

qreal BtForm::activeProgress() const
{
    return m_activeProgress;
}

void BtForm::setActiveProgress(qreal progress)
{
    m_activeProgress = qBound<qreal>(0.0, progress, 1.0);
    update();
}

QSize BtForm::sizeHint() const
{
    return QSize(196, 40);
}

void BtForm::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    const QColor text = themeColor(
        QStringLiteral("color.textPrimary"),
        palette().color(QPalette::WindowText));
    const QColor secondary = themeColor(
        QStringLiteral("color.textSecondary"),
        text);
    const QColor accent = themeColor(
        QStringLiteral("color.accent"),
        palette().color(QPalette::Highlight));
    const QColor accentSecondary = themeColor(
        QStringLiteral("color.accentSecondary"),
        palette().color(QPalette::LinkVisited));
    QColor background = mixedColor(accent,
                                   accentSecondary,
                                   m_hoverProgress * 0.45);
    background.setAlpha(qRound(
        12.0 + 28.0 * m_activeProgress
        + 18.0 * m_hoverProgress));

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRectF backgroundRect = rect().adjusted(4, 2, -4, -2);
    if (m_activeProgress > 0.001 || m_hoverProgress > 0.001)
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(background);
        painter.drawRoundedRect(backgroundRect, 7, 7);
    }

    if (m_activeProgress > 0.001)
    {
        const qreal indicatorHeight =
            10.0 + (height() - 20.0) * m_activeProgress;
        const QRectF indicator(
            0.0,
            (height() - indicatorHeight) / 2.0,
            3.0 + m_activeProgress,
            indicatorHeight);
        QLinearGradient indicatorGradient(indicator.topLeft(),
                                          indicator.bottomLeft());
        indicatorGradient.setColorAt(0.0, accent);
        indicatorGradient.setColorAt(1.0, accentSecondary);
        painter.setBrush(indicatorGradient);
        painter.drawRoundedRect(indicator, 2.0, 2.0);
    }

    const qreal iconScale =
        1.0 + 0.05 * m_hoverProgress + 0.04 * m_activeProgress;
    const int iconExtent = qRound(20.0 * iconScale);
    const QRect iconRect(16 - (iconExtent - 20) / 2,
                         (height() - iconExtent) / 2,
                         iconExtent,
                         iconExtent);
    bool drewDuotoneIcon = false;
    if (!m_iconStem.isEmpty())
    {
        const QPixmap pixmap = DuotoneIconRenderer::render(
            m_iconStem,
            iconRect.size(),
            palette(),
            devicePixelRatioF());
        if (!pixmap.isNull())
        {
            painter.drawPixmap(iconRect.topLeft(), pixmap);
            drewDuotoneIcon = true;
        }
    }
    if (!drewDuotoneIcon && !m_icon.isNull())
    {
        QPixmap pixmap = m_icon.pixmap(iconRect.size());
        QPainter tint(&pixmap);
        tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
        tint.fillRect(pixmap.rect(), m_active ? accent : secondary);
        tint.end();
        painter.drawPixmap(iconRect, pixmap);
    }

    QFont labelFont = font();
    labelFont.setPointSize(10);
    labelFont.setWeight(
        m_activeProgress > 0.5
            ? QFont::DemiBold
            : QFont::Normal);
    painter.setFont(labelFont);
    painter.setPen(mixedColor(secondary, text, m_activeProgress));
    painter.drawText(QRect(48, 0, width() - 60, height()),
                     Qt::AlignVCenter | Qt::AlignLeft,
                     m_text);
}

void BtForm::mousePressEvent(QMouseEvent* event)
{
    if (event && event->button() == Qt::LeftButton)
    {
        setActive(true);
        emit btClick(m_pageId);
    }
    ThemeAwareWidget::mousePressEvent(event);
}

void BtForm::enterEvent(QEnterEvent* event)
{
    animateTo(m_hoverAnimation, 1.0);
    ThemeAwareWidget::enterEvent(event);
}

void BtForm::leaveEvent(QEvent* event)
{
    animateTo(m_hoverAnimation, 0.0);
    ThemeAwareWidget::leaveEvent(event);
}

void BtForm::animateTo(QPropertyAnimation* animation, qreal value)
{
    if (!animation)
    {
        return;
    }
    animation->stop();
    animation->setStartValue(
        animation == m_hoverAnimation
            ? m_hoverProgress
            : m_activeProgress);
    animation->setEndValue(value);
    animation->start();
}

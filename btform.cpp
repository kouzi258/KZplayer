#include "btform.h"

#include "duotoneiconrenderer.h"
#include "widgets/homebuttonmotion.h"
#include "widgets/navigationindicator.h"
#include "widgets/uimotion.h"

#include <QEasingCurve>
#include <QEnterEvent>
#include <QFocusEvent>
#include <QHideEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QKeyEvent>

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
    , m_motion(new HomeButtonMotion(this))
    , m_hoverAnimation(new QPropertyAnimation(this,
                                               "hoverProgress",
                                               this))
    , m_activeAnimation(new QPropertyAnimation(this,
                                               "activeProgress",
                                               this))
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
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
    m_hasReactionIcons = false;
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
    m_hasReactionIcons = !icon.availableSizes(QIcon::Active, QIcon::Off).isEmpty()
                         && !icon.availableSizes(QIcon::Active, QIcon::On).isEmpty();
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
    if (auto* marker = NavigationIndicator::forEntry(this)) marker->select(this, active);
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
    const qreal emphasis = qMax(m_activeProgress, 0.85 * m_hoverProgress);
    QColor background = mixedColor(text, accent, emphasis);
    background.setAlpha(qRound(
        3.0 + 25.0 * m_activeProgress
        + 15.0 * m_hoverProgress));

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRectF backgroundRect = rect().adjusted(4, 2, -4, -2);
    if (m_activeProgress > 0.001 || m_hoverProgress > 0.001)
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(background);
        painter.drawRoundedRect(backgroundRect, 7, 7);
    }
    m_motion->paintRipple(painter, backgroundRect, 7, accent);
    const auto* marker = m_active ? NavigationIndicator::forEntry(this) : nullptr;
    if (m_active && m_activeProgress > 0.001 && (!marker || !marker->sliding())) {
        painter.save();
        painter.setOpacity(m_activeProgress);
        painter.setPen(Qt::NoPen);
        painter.setBrush(accent);
        painter.drawRoundedRect(QRectF(backgroundRect.left(), height() / 2.0 - 7, 3, 14), 1.5, 1.5);
        painter.restore();
    }

    const QRect iconRect(16, (height() - 20) / 2, 20, 20);
    const QColor ink = mixedColor(secondary, accent, emphasis);
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    m_motion->transformIcon(painter, QRectF(iconRect).center(), m_iconStem, m_hoverProgress, accent);
    if (!DuotoneIconRenderer::paintHomeSymbol(painter, iconRect, m_iconStem, ink, m_motion->phase(), m_hoverProgress)) {
        QPixmap pixmap;
        if (!m_iconStem.isEmpty())
            pixmap = DuotoneIconRenderer::render(m_iconStem, iconRect.size(), palette(), devicePixelRatioF());
        if (pixmap.isNull() && !m_icon.isNull())
            pixmap = m_icon.pixmap(QSize(32, 32), devicePixelRatioF());
        if (!pixmap.isNull()) {
            QPainter tint(&pixmap);
            tint.setCompositionMode(QPainter::CompositionMode_SourceAtop);
            if (m_iconStem.isEmpty()) tint.setOpacity(1.0 - qMax(m_activeProgress, m_hoverProgress));
            tint.fillRect(pixmap.rect(), ink);
            tint.end();
            painter.drawPixmap(iconRect, pixmap);
        }
    }
    painter.restore();

    QFont labelFont = font();
    labelFont.setPixelSize(14);
    labelFont.setWeight(
        m_activeProgress > 0.5
            ? QFont::DemiBold
            : QFont::Normal);
    painter.setFont(labelFont);
    // The right-hand flourish only uses whitespace. Never reflow or shorten a label on hover.
    const int labelWidth = painter.fontMetrics().horizontalAdvance(m_text);
    if (m_hasReactionIcons && labelWidth <= width() - 149) {
        m_motion->paintReaction(painter, QPointF(width() - 79, height() / 2.0),
                                m_icon, m_hoverProgress, accent);
    }
    if (m_hoverProgress > 0 && labelWidth <= width() - 112) {
        m_motion->paintRecord(painter, QPointF(width() - 23, height() / 2.0), m_hoverProgress,
                              text, palette().color(QPalette::Window), accent);
    }
    painter.setPen(mixedColor(secondary, text, emphasis));
    painter.drawText(QRect(48, 0, width() - 60, height()),
                     Qt::AlignVCenter | Qt::AlignLeft,
                     painter.fontMetrics().elidedText(m_text, Qt::ElideRight, qMax(0, width() - 60)));
    if (hasFocus()) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(accent, 1.0, Qt::DashLine));
        painter.drawRoundedRect(backgroundRect.adjusted(1, 1, -1, -1), 7, 7);
    }
}

void BtForm::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (!event->isAutoRepeat()) { setActive(true); emit btClick(m_pageId); }
        event->accept();
        return;
    }
    ThemeAwareWidget::keyPressEvent(event);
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
    if (!m_motion->keyboardFocus()) animateTo(m_hoverAnimation, 0.0);
    ThemeAwareWidget::leaveEvent(event);
}

void BtForm::focusInEvent(QFocusEvent* event)
{
    if (m_motion->keyboardFocus()) animateTo(m_hoverAnimation, 1.0);
    ThemeAwareWidget::focusInEvent(event);
}

void BtForm::focusOutEvent(QFocusEvent* event)
{
    if (!underMouse()) animateTo(m_hoverAnimation, 0.0);
    ThemeAwareWidget::focusOutEvent(event);
}

void BtForm::hideEvent(QHideEvent* event)
{
    m_hoverAnimation->stop();
    m_activeAnimation->stop();
    setHoverProgress(0.0);
    setActiveProgress(m_active ? 1.0 : 0.0);
    ThemeAwareWidget::hideEvent(event);
}

void BtForm::animateTo(QPropertyAnimation* animation, qreal value)
{
    if (!animation)
    {
        return;
    }
    animation->stop();
    if (!UiMotion::enabled(this)) {
        if (animation == m_hoverAnimation) setHoverProgress(value);
        else setActiveProgress(value);
        return;
    }
    animation->setStartValue(
        animation == m_hoverAnimation
            ? m_hoverProgress
            : m_activeProgress);
    animation->setEndValue(value);
    animation->start();
}

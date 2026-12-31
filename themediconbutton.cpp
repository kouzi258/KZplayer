#include "themediconbutton.h"

#include "duotoneiconrenderer.h"
#include "widgets/homebuttonmotion.h"
#include "widgets/uimotion.h"

#include <QApplication>
#include <QEnterEvent>
#include <QEasingCurve>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPropertyAnimation>
#include <QStyle>
#include <QStyleOptionButton>

namespace
{
QColor applicationColor(const char* propertyName,
                        const QColor& fallback)
{
    if (!qApp)
    {
        return fallback;
    }
    const QColor color(qApp->property(propertyName).toString());
    return color.isValid() ? color : fallback;
}

QColor mixedColor(const QColor& from, const QColor& to, qreal progress)
{
    const qreal bounded = qBound<qreal>(0.0, progress, 1.0);
    return QColor::fromRgbF(
        from.redF() + (to.redF() - from.redF()) * bounded,
        from.greenF() + (to.greenF() - from.greenF()) * bounded,
        from.blueF() + (to.blueF() - from.blueF()) * bounded);
}
}

ThemedIconButton::ThemedIconButton(QWidget* parent)
    : QPushButton(parent)
    , m_hoverAnimation(new QPropertyAnimation(this,
                                               "hoverProgress",
                                               this))
    , m_pressAnimation(new QPropertyAnimation(this,
                                               "pressProgress",
                                               this))
{
    setCursor(Qt::PointingHandCursor);
    m_hoverAnimation->setDuration(150);
    m_hoverAnimation->setEasingCurve(QEasingCurve::OutCubic);
    m_pressAnimation->setDuration(110);
    m_pressAnimation->setEasingCurve(QEasingCurve::OutCubic);
}

void ThemedIconButton::enableHomeMotion()
{
    if (!m_homeMotion) m_homeMotion = new HomeButtonMotion(this);
}

void ThemedIconButton::setIconStem(const QString& stem)
{
    if (m_iconStem == stem)
    {
        return;
    }
    m_iconStem = stem;
    update();
}

QString ThemedIconButton::iconStem() const
{
    return m_iconStem;
}

qreal ThemedIconButton::hoverProgress() const
{
    return m_hoverProgress;
}

void ThemedIconButton::setHoverProgress(qreal progress)
{
    m_hoverProgress = qBound<qreal>(0.0, progress, 1.0);
    update();
}

qreal ThemedIconButton::pressProgress() const
{
    return m_pressProgress;
}

void ThemedIconButton::setPressProgress(qreal progress)
{
    m_pressProgress = qBound<qreal>(0.0, progress, 1.0);
    update();
}

void ThemedIconButton::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QStyleOptionButton option;
    initStyleOption(&option);
    if (!m_iconStem.isEmpty())
    {
        QSize targetSize = iconSize();
        if (!targetSize.isValid())
        {
            const int extent = style()->pixelMetric(
                QStyle::PM_SmallIconSize,
                &option,
                this);
            targetSize = QSize(extent, extent);
        }

        if (text().isEmpty())
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);

            const QColor primary = applicationColor(
                "qtMusicTheme.color.accent",
                palette().color(QPalette::Highlight));
            const QColor accent = primary.darker(108);
            const bool primaryTransport =
                property("primaryTransport").toBool();
            const bool playlistAdd = property("playlistAddCoverButton").toBool();
            const bool framed = (!m_homeMotion && !isFlat() && !property("iconOnlyAction").toBool()) || playlistAdd;
            QColor fill = mixedColor(primary, accent, m_hoverProgress);
            QColor outline = mixedColor(primary, accent, m_hoverProgress);
            if (playlistAdd)
            {
                const QColor surface = applicationColor(
                    "qtMusicTheme.color.panelBg",
                    palette().color(QPalette::Base));
                const QColor border = applicationColor(
                    "qtMusicTheme.color.border",
                    palette().color(QPalette::Mid));
                fill = mixedColor(surface,
                                  primary,
                                  0.08 + 0.08 * m_hoverProgress);
                outline = mixedColor(border,
                                     primary,
                                     0.45 + 0.25 * m_hoverProgress);
            }
            else if (framed && !primaryTransport)
            {
                fill = mixedColor(
                    palette().color(QPalette::Button),
                    fill,
                    0.18 + 0.28 * m_hoverProgress);
            }
            else
            {
                fill.setAlphaF(
                    primaryTransport
                        ? 0.12 + 0.12 * m_hoverProgress
                        : 0.04 + 0.13 * m_hoverProgress);
            }
            if (primaryTransport) { fill = primary; outline = primary; }
            if (!playlistAdd && framed && !primaryTransport)
            {
                outline = mixedColor(
                    palette().color(QPalette::Mid),
                    outline,
                    0.25 + 0.45 * m_hoverProgress);
            }
            else if (!playlistAdd)
            {
                outline.setAlphaF(
                    primaryTransport
                        ? 0.62 + 0.22 * m_hoverProgress
                        : 0.18 + 0.34 * m_hoverProgress);
            }
            if (m_homeMotion) {
                fill.setAlphaF(0.11 * m_hoverProgress + 0.05 * m_pressProgress);
                outline = Qt::transparent;
            }

            QRectF plate = rect();
            plate.adjust(2.0, 2.0, -2.0, -2.0);
            const qreal radius = primaryTransport
                ? plate.height() / 2.0
                : 8.0;
            if (framed || primaryTransport || m_hoverProgress > 0.001
                || m_pressProgress > 0.001)
            {
                painter.setPen(QPen(outline, primaryTransport ? 1.5 : 1.0));
                painter.setBrush(fill);
                painter.drawRoundedRect(plate, radius, radius);
            }
            if (m_homeMotion) m_homeMotion->paintRipple(painter, plate, radius, primary);

            if (hasFocus())
            {
                QColor focus = primary;
                focus.setAlpha(150);
                painter.setPen(QPen(focus, 1.0, Qt::DashLine));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(
                    plate.adjusted(2.0, 2.0, -2.0, -2.0),
                    qMax<qreal>(4.0, radius - 2.0),
                    qMax<qreal>(4.0, radius - 2.0));
            }

            if (m_homeMotion) {
                painter.setOpacity(isEnabled() ? 1.0 : 0.42);
                const auto center = QRectF(rect()).center();
                const auto ink = applicationColor("qtMusicTheme.color.textSecondary",
                                                  palette().color(QPalette::ButtonText));
                const qreal extent = qMin<qreal>(20.0, qMin(width(), height()) - 8);
                const QRectF bounds(center.x() - extent / 2, center.y() - extent / 2, extent, extent);
                const qreal emphasis = m_homeMotion->keyboardFocus() ? 1.0 : m_hoverProgress;
                m_homeMotion->transformIcon(painter, center, m_iconStem, emphasis, primary);
                if (DuotoneIconRenderer::paintHomeSymbol(painter, bounds, m_iconStem,
                        mixedColor(ink, primary, emphasis), m_homeMotion->phase(), emphasis)) return;
                painter.setRenderHint(QPainter::SmoothPixmapTransform);
            }
            const qreal scale = m_homeMotion ? 1.0 : qMax<qreal>(
                0.82,
                1.0 + 0.025 * m_hoverProgress
                    - 0.06 * m_pressProgress);
            const QSize animatedSize(
                qMax(1, qRound(targetSize.width() * scale)),
                qMax(1, qRound(targetSize.height() * scale)));
            QPixmap pixmap = DuotoneIconRenderer::render(
                m_iconStem,
                animatedSize,
                palette(),
                devicePixelRatioF());
            if (!pixmap.isNull())
            {
                if (primaryTransport) {
                    QPainter tint(&pixmap);
                    tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    tint.fillRect(pixmap.rect(), palette().color(QPalette::HighlightedText));
                }
                painter.setOpacity(isEnabled() ? 1.0 : 0.42);
                painter.drawPixmap(
                    QPoint((width() - animatedSize.width()) / 2,
                           (height() - animatedSize.height()) / 2),
                    pixmap);
            }
            return;
        }

        QPixmap pixmap = DuotoneIconRenderer::render(
            m_iconStem,
            targetSize,
            palette(),
            devicePixelRatioF());
        if (!pixmap.isNull())
        {
            if (property("primary").toBool() && isEnabled()) {
                QPainter tint(&pixmap);
                tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                tint.fillRect(pixmap.rect(), palette().color(QPalette::HighlightedText));
            }
            option.icon = QIcon(pixmap);
        }
        QPainter painter(this);
        style()->drawControl(QStyle::CE_PushButton,
                             &option,
                             &painter,
                             this);
        return;
    }

    const QIcon sourceIcon = option.icon;
    option.icon = QIcon();
    QPainter painter(this);
    style()->drawControl(QStyle::CE_PushButton, &option, &painter, this);

    if (sourceIcon.isNull())
    {
        return;
    }

    QSize targetSize = iconSize();
    if (!targetSize.isValid())
    {
        const int extent = style()->pixelMetric(
            QStyle::PM_SmallIconSize,
            &option,
            this);
        targetSize = QSize(extent, extent);
    }

    QPixmap tinted = sourceIcon.pixmap(targetSize);
    QPainter iconPainter(&tinted);
    iconPainter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    const bool emphasized = isChecked()
        || option.state.testFlag(QStyle::State_MouseOver);
    iconPainter.fillRect(
        tinted.rect(),
        emphasized
            ? palette().color(QPalette::Highlight)
            : palette().color(QPalette::ButtonText));
    iconPainter.end();

    QPoint position(
        (width() - targetSize.width()) / 2,
        (height() - targetSize.height()) / 2);
    if (isDown())
    {
        position += QPoint(1, 1);
    }

    painter.drawPixmap(position, tinted);
}

void ThemedIconButton::enterEvent(QEnterEvent* event)
{
    animateTo(m_hoverAnimation, 1.0);
    QPushButton::enterEvent(event);
}

void ThemedIconButton::leaveEvent(QEvent* event)
{
    animateTo(m_hoverAnimation, 0.0);
    animateTo(m_pressAnimation, 0.0);
    QPushButton::leaveEvent(event);
}

void ThemedIconButton::hideEvent(QHideEvent* event)
{
    if (m_homeMotion) {
        m_hoverAnimation->stop();
        m_pressAnimation->stop();
        setHoverProgress(0);
        setPressProgress(0);
    }
    QPushButton::hideEvent(event);
}

void ThemedIconButton::mousePressEvent(QMouseEvent* event)
{
    if (event && event->button() == Qt::LeftButton)
    {
        animateTo(m_pressAnimation, 1.0);
    }
    QPushButton::mousePressEvent(event);
}

void ThemedIconButton::mouseReleaseEvent(QMouseEvent* event)
{
    animateTo(m_pressAnimation, 0.0);
    QPushButton::mouseReleaseEvent(event);
}

void ThemedIconButton::animateTo(QPropertyAnimation* animation,
                                 qreal value)
{
    if (!animation)
    {
        return;
    }
    animation->stop();
    if (!UiMotion::enabled(this)) {
        if (animation == m_hoverAnimation) setHoverProgress(value);
        else setPressProgress(value);
        return;
    }
    animation->setStartValue(
        animation == m_hoverAnimation
            ? m_hoverProgress
            : m_pressProgress);
    animation->setEndValue(value);
    animation->start();
}

#include "navigationindicator.h"
#include "uimotion.h"

#include <QPainter>
#include <cmath>

namespace {
QPointF markerPosition(QWidget* entry, QWidget* rail)
{
    return entry->mapTo(rail, QPointF(5.5, entry->height() / 2.0));
}
}

NavigationIndicator::NavigationIndicator(QWidget* rail)
    : QWidget(rail), m_slide(this)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setFixedSize(6, 28);
    hide();
    m_slide.setObjectName(QStringLiteral("navigationSlide"));
    m_slide.setDuration(280);
    m_slide.setStartValue(0.0);
    m_slide.setEndValue(1.0);
    connect(&m_slide, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        advance(value.toReal());
    });
    connect(&m_slide, &QVariantAnimation::finished, this, &NavigationIndicator::finish);
}

NavigationIndicator* NavigationIndicator::forEntry(QWidget* entry)
{
    for (auto* w = entry->parentWidget(); w; w = w->parentWidget()) {
        if (auto* marker = w->findChild<NavigationIndicator*>(Qt::FindDirectChildrenOnly))
            return marker;
    }
    return nullptr;
}

void NavigationIndicator::select(QWidget* entry, bool active)
{
    if (active) m_pending = entry;
    else if (m_pending == entry) m_pending.clear();
    else return;

    // Opening a plugin clears, then restores the selection in the same event.
    // Follow only the final visible target, including keyboard navigation.
    if (m_queued) return;
    m_queued = true;
    QMetaObject::invokeMethod(this, &NavigationIndicator::retarget, Qt::QueuedConnection);
}

bool NavigationIndicator::sliding() const
{
    return m_slide.state() == QAbstractAnimation::Running;
}

void NavigationIndicator::retarget()
{
    m_queued = false;
    if (m_target == m_pending) return;
    auto* rail = parentWidget();
    auto* previous = m_target.data();
    m_target = m_pending;
    if (!previous || !m_target || !rail->isAncestorOf(previous) || !rail->isAncestorOf(m_target)
        || !previous->isVisible() || !UiMotion::enabled(m_target)) {
        finish();
        return;
    }

    m_from = sliding() ? m_position : markerPosition(previous, rail);
    m_slide.stop();
    if (m_from == markerPosition(m_target, rail)) {
        finish();
        return;
    }
    m_slide.start();
    advance(0.0);
    raise();
    show();
    m_target->update();
}

void NavigationIndicator::advance(qreal t)
{
    if (!m_target || !parentWidget()->isAncestorOf(m_target) || !UiMotion::enabled(m_target)) {
        finish();
        return;
    }
    const qreal progress = 1 - std::pow(1 - t, 3.0);
    m_position = m_from + (markerPosition(m_target, parentWidget()) - m_from) * progress;
    move(qFloor(m_position.x()) - 2, qRound(m_position.y()) - height() / 2);
    update();
}

void NavigationIndicator::finish()
{
    m_slide.stop();
    hide();
    if (m_target) m_target->update();
}

void NavigationIndicator::hideEvent(QHideEvent* event)
{
    m_slide.stop();
    // An ancestor being hidden is different from an explicitly hidden child.
    // Do not let Qt show the last intermediate frame when the window returns.
    if (!isHidden()) hide();
    QWidget::hideEvent(event);
}

void NavigationIndicator::paintEvent(QPaintEvent*)
{
    const qreal t = m_slide.currentValue().toReal();
    const qreal extent = 7 + 5 * 4 * t * (1 - t);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(palette().color(QPalette::Highlight));
    painter.drawRoundedRect(QRectF(m_position.x() - x() - 1.5, m_position.y() - y() - extent,
                                   3, 2 * extent), 1.5, 1.5);
}

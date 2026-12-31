#pragma once

#include <QApplication>
#include <QEvent>
#include <QDynamicPropertyChangeEvent>
#include <QPropertyAnimation>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>

// Animate explicit section navigation only. Wheel, keyboard and scrollbar
// interactions keep their native behavior and take over immediately.
class SmoothScroll final : public QObject
{
public:
    ~SmoothScroll() override
    {
        if (qApp) qApp->removeEventFilter(this);
    }

    static void to(QScrollArea* area, QWidget* target)
    {
        if (!area || !area->widget() || !target) return;
        auto* existing = area->findChild<QObject*>(QStringLiteral("sectionScrollController"), Qt::FindDirectChildrenOnly);
        auto* controller = existing ? static_cast<SmoothScroll*>(existing) : new SmoothScroll(area);
        controller->m_animation.stop();
        auto* bar = area->verticalScrollBar();
        const int destination = qBound(0, target->mapTo(area->widget(), QPoint()).y() - 12, bar->maximum());
        if (qApp->property("qtMusicReducedMotion").toBool() || !area->isVisible()
            || !area->style()->styleHint(QStyle::SH_Widget_Animate, nullptr, area)) {
            bar->setValue(destination);
            return;
        }
        controller->m_animation.setStartValue(bar->value());
        controller->m_animation.setEndValue(destination);
        controller->m_animation.start();
    }
private:
    explicit SmoothScroll(QScrollArea* area)
        : QObject(area), m_animation(area->verticalScrollBar(), "value", this)
    {
        setObjectName(QStringLiteral("sectionScrollController"));
        m_animation.setDuration(220);
        m_animation.setEasingCurve(QEasingCurve::InOutCubic);
        area->installEventFilter(this);
        area->viewport()->installEventFilter(this);
        area->verticalScrollBar()->installEventFilter(this);
        qApp->installEventFilter(this);
    }
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == qApp) {
            if (event->type() == QEvent::DynamicPropertyChange) {
                const auto name = static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName();
                if (name == "qtMusicReducedMotion" || name.startsWith("qtMusicTheme.")) m_animation.stop();
            }
            return QObject::eventFilter(watched, event);
        }
        // A global application filter also sees events for unrelated widgets.
        if (watched != parent() && watched != m_animation.targetObject()
            && watched != static_cast<QScrollArea*>(parent())->viewport())
            return QObject::eventFilter(watched, event);
        switch (event->type()) {
        case QEvent::Wheel: case QEvent::KeyPress: case QEvent::MouseButtonPress:
        case QEvent::Hide: case QEvent::Resize:
            m_animation.stop();
            break;
        default: break;
        }
        return QObject::eventFilter(watched, event);
    }
    QPropertyAnimation m_animation;
};

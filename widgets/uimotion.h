#pragma once

#include <QApplication>
#include <QStyle>
#include <QWidget>

namespace UiMotion {
inline bool enabled(const QWidget* widget)
{
    if (!widget->isEnabled() || !widget->isVisible() || qApp->property("qtMusicReducedMotion").toBool()
        || !widget->style()->styleHint(QStyle::SH_Widget_Animate, nullptr, widget))
        return false;
    for (auto* w = widget; w; w = w->parentWidget()) {
        if (w->property("motionDisabled").toBool()) return false;
        if (w->property("motionBoundary").toBool()) break;
    }
    return true;
}
}

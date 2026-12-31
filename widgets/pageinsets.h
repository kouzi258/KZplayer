#pragma once

#include <QEvent>
#include <QLayout>
#include <QWidget>

// Shared page rhythm. Dense library pages use the available width; reading and
// settings pages can cap their measure without fixing the window's minimum size.
class PageInsets final : public QObject
{
public:
    static void apply(QWidget* page, int measure = 0)
    {
        if (!page || !page->layout() || page->property("pageInsetsInstalled").toBool()) return;
        page->setProperty("pageInsetsInstalled", true);
        new PageInsets(page, measure);
    }
private:
    PageInsets(QWidget* page, int measure) : QObject(page), m_page(page), m_measure(measure)
    {
        page->installEventFilter(this);
        updateInsets();
    }
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == m_page && (event->type() == QEvent::Resize || event->type() == QEvent::Show))
            updateInsets();
        return QObject::eventFilter(watched, event);
    }
    void updateInsets()
    {
        const bool compact = m_page->width() < 800;
        const int edge = compact ? 18 : 32;
        const int horizontal = m_measure ? qMax(edge, (m_page->width() - m_measure) / 2) : edge;
        m_page->layout()->setContentsMargins(horizontal, compact ? 12 : 16, horizontal, compact ? 14 : 20);
        m_page->layout()->setSpacing(compact ? 12 : 16);
    }
    QWidget* m_page;
    int m_measure;
};

#pragma once
#include <QList>
#include <QPointer>
#include <QStackedWidget>

// Only visit history lives here; QStackedWidget remains the owner of pages.
class PageNavigationHistory
{
public:
    void record(QWidget* from, QWidget* to)
    {
        if (!from || !to || from == to) return;
        if (m_pages.isEmpty() || m_pages.last() != from) m_pages.append(from);
        while (m_pages.size() > 32) m_pages.removeFirst();
    }
    QWidget* takePrevious(QStackedWidget* stack, QWidget* fallback)
    {
        while (!m_pages.isEmpty()) {
            auto page = m_pages.takeLast();
            if (page && page != stack->currentWidget() && stack->indexOf(page) >= 0) return page;
        }
        return fallback;
    }
    void clear() { m_pages.clear(); }
private:
    QList<QPointer<QWidget>> m_pages;
};

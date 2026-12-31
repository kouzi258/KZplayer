#pragma once

#include <QPointer>
#include <QVariantAnimation>
#include <QWidget>

// A single transient marker for the scrollable sidebar. At rest each selected
// entry paints its own marker so layout changes never leave a detached overlay.
class NavigationIndicator final : public QWidget
{
    Q_OBJECT

public:
    explicit NavigationIndicator(QWidget* rail);
    static NavigationIndicator* forEntry(QWidget* entry);
    void select(QWidget* entry, bool active);
    bool sliding() const;

protected:
    void paintEvent(QPaintEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    void retarget();
    void advance(qreal t);
    void finish();

    QPointer<QWidget> m_target;
    QPointer<QWidget> m_pending;
    QVariantAnimation m_slide;
    QPointF m_from;
    QPointF m_position;
    bool m_queued = false;
};

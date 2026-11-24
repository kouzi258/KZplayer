#ifndef QTMUSIC_ELIDEDLABEL_H
#define QTMUSIC_ELIDEDLABEL_H

#include <QLabel>
#include <QPainter>
#include <QStyle>

// Keep full text available to accessibility and tooltips while allowing the
// layout to shrink a column without letting text overlap adjacent actions.
class ElidedLabel final : public QLabel
{
public:
    explicit ElidedLabel(QWidget* parent = nullptr) : QLabel(parent)
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setMinimumWidth(0);
    }
    QSize minimumSizeHint() const override { return QSize(0, QLabel::minimumSizeHint().height()); }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setFont(font());
        const QRect area = contentsRect();
        style()->drawItemText(&painter, area, alignment(), palette(), isEnabled(),
            fontMetrics().elidedText(text(), Qt::ElideRight, area.width()), foregroundRole());
    }
};

#endif

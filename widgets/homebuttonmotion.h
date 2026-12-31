#pragma once

#include <QObject>
#include <QPointF>
#include <QVariantAnimation>

class QColor;
class QIcon;
class QPainter;
class QWidget;

// Only the hovered entry loops. Keyboard focus gets a single gesture and taps
// have their own clock so clicking does not reset the spinning vinyl.
class HomeButtonMotion final : public QObject
{
public:
    explicit HomeButtonMotion(QWidget* button);

    bool keyboardFocus() const { return m_keyboardFocus; }
    qreal phase() const;
    qreal reveal() const;
    bool tapping() const { return m_tap.state() == QAbstractAnimation::Running; }
    void paintRipple(QPainter& painter, const QRectF& plate, qreal radius,
                     const QColor& accent) const;
    void paintRecord(QPainter& painter, const QPointF& center, qreal reveal,
                     const QColor& ink, const QColor& paper, const QColor& accent) const;
    void paintReaction(QPainter& painter, const QPointF& center, const QIcon& icon,
                       qreal hover, const QColor& accent) const;
    void transformIcon(QPainter& painter, const QPointF& center, const QString& stem,
                       qreal hover, const QColor& accent) const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void start(QVariantAnimation& animation);
    void reset();

    QWidget* m_button;
    QVariantAnimation m_gesture;
    QVariantAnimation m_tap;
    QPointF m_origin;
    bool m_keyboardFocus = false;
    bool m_pointerInside = false;
};

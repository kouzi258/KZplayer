#ifndef THEMEDICONBUTTON_H
#define THEMEDICONBUTTON_H

#include <QPushButton>

class HomeButtonMotion;
class QEnterEvent;
class QMouseEvent;
class QPropertyAnimation;

class ThemedIconButton final : public QPushButton
{
    Q_OBJECT
    Q_PROPERTY(qreal hoverProgress
               READ hoverProgress
               WRITE setHoverProgress)
    Q_PROPERTY(qreal pressProgress
               READ pressProgress
               WRITE setPressProgress)

public:
    explicit ThemedIconButton(QWidget* parent = nullptr);

    void setIconStem(const QString& stem);
    void enableHomeMotion();
    QString iconStem() const;
    qreal hoverProgress() const;
    void setHoverProgress(qreal progress);
    qreal pressProgress() const;
    void setPressProgress(qreal progress);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void animateTo(QPropertyAnimation* animation, qreal value);

private:
    QString m_iconStem;
    HomeButtonMotion* m_homeMotion = nullptr;
    QPropertyAnimation* m_hoverAnimation;
    QPropertyAnimation* m_pressAnimation;
    qreal m_hoverProgress = 0.0;
    qreal m_pressProgress = 0.0;
};

#endif // THEMEDICONBUTTON_H

#ifndef BTFORM_H
#define BTFORM_H

#include "themeawarewidget.h"

#include <QIcon>

class HomeButtonMotion;
class QEnterEvent;
class QFocusEvent;
class QHideEvent;
class QMouseEvent;
class QPaintEvent;
class QPropertyAnimation;

class BtForm : public ThemeAwareWidget
{
    Q_OBJECT
    Q_PROPERTY(qreal hoverProgress
               READ hoverProgress
               WRITE setHoverProgress)
    Q_PROPERTY(qreal activeProgress
               READ activeProgress
               WRITE setActiveProgress)

public:
    explicit BtForm(QWidget* parent = nullptr);
    ~BtForm() override;

    void setIconAndText(const QString& iconPath,
                        const QString& text,
                        int pageId);
    void setIconAndText(const QIcon& icon,
                        const QString& text,
                        int pageId);
    int getPageId() const;
    void clearBackground();
    void showAnimal(bool isShow);
    void setActive(bool active);
    bool isActive() const;
    qreal hoverProgress() const;
    void setHoverProgress(qreal progress);
    qreal activeProgress() const;
    void setActiveProgress(qreal progress);
    QSize sizeHint() const override;

signals:
    void btClick(int id);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void animateTo(QPropertyAnimation* animation, qreal value);

private:
    QIcon m_icon;
    bool m_hasReactionIcons = false;
    QString m_iconStem;
    QString m_text;
    HomeButtonMotion* m_motion;
    QPropertyAnimation* m_hoverAnimation;
    QPropertyAnimation* m_activeAnimation;
    int m_pageId = -1;
    bool m_active = false;
    qreal m_hoverProgress = 0.0;
    qreal m_activeProgress = 0.0;
};

#endif // BTFORM_H

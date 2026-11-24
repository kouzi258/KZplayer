#ifndef QTMUSIC_PAGETRANSITIONCONTROLLER_H
#define QTMUSIC_PAGETRANSITIONCONTROLLER_H

#include <QObject>
#include <QPointer>
#include <QPixmap>
#include <QTimer>
#include <QVariantAnimation>

class QWidget;
class QStackedWidget;
class PageTransitionOverlay;

// Retains the outgoing frame until the incoming page is ready. Navigation and focus change immediately;
// layout, graphics effects and native media surfaces are never moved.
class PageTransitionController final : public QObject
{
    Q_OBJECT
public:
    static PageTransitionController* install(QWidget* surface);
    static PageTransitionController* watch(QWidget* surface);
    explicit PageTransitionController(QWidget* surface);
    ~PageTransitionController() override;

    void reveal();
    void cancel();
    bool isRunning() const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void captureAndAnimate();
    bool canAnimate(QWidget* page, bool allowHidden = false) const;
    void clearPresentation();

    QPointer<QWidget> m_surface;
    QPointer<QStackedWidget> m_stack;
    QPointer<QWidget> m_target;
    QPointer<QWidget> m_currentPage;
    QPixmap m_departingFrame;
    QPointer<QWidget> m_overlay;
    QTimer m_captureTimer;
    QVariantAnimation m_animation;
    bool m_autoReveal = false;
};

#endif

#include "pagetransitioncontroller.h"

#include <QApplication>
#include <QDynamicPropertyChangeEvent>
#include <QEasingCurve>
#include <QPainter>
#include <QStackedWidget>
#include <QStyle>

class PageTransitionOverlay final : public QWidget
{
public:
    explicit PageTransitionOverlay(QWidget* parent) : QWidget(parent)
    {
        setObjectName(QStringLiteral("pageTransitionOverlay"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        hide();
    }
    void prepare(const QColor& background, bool veilOnly, const QPixmap& outgoing)
    {
        m_frame = {};
        m_outgoing = outgoing;
        m_background = background;
        m_background.setAlpha(255);
        m_veilOnly = veilOnly;
        setAttribute(Qt::WA_OpaquePaintEvent, !veilOnly);
        m_progress = 0.0;
    }
    void setFrame(const QPixmap& frame) { m_frame = frame; }
    void setProgress(qreal progress) { m_progress = progress; update(); }
    void clear() { hide(); m_frame = {}; m_outgoing = {}; }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (m_veilOnly) {
            painter.setOpacity(0.10 * (1.0 - m_progress));
            painter.fillRect(rect(), m_background);
            return;
        }
        painter.drawPixmap(QPoint(0, 0), m_outgoing);
        if (!m_frame.isNull()) {
            painter.setOpacity(m_progress);
            painter.drawPixmap(QPoint(0, 0), m_frame);
        }
    }
private:
    QPixmap m_frame;
    QPixmap m_outgoing;
    QColor m_background;
    qreal m_progress = 0.0;
    bool m_veilOnly = false;
};

PageTransitionController* PageTransitionController::install(QWidget* surface)
{
    if (!surface) return nullptr;
    if (auto* existing = surface->findChild<PageTransitionController*>(
            QStringLiteral("pageTransitions"), Qt::FindDirectChildrenOnly))
        return existing;
    return new PageTransitionController(surface);
}

PageTransitionController* PageTransitionController::watch(QWidget* surface)
{
    auto* controller = install(surface);
    if (controller) controller->m_autoReveal = true;
    if (surface) for (auto* stack : surface->findChildren<QStackedWidget*>()) install(stack);
    return controller;
}

PageTransitionController::PageTransitionController(QWidget* surface)
    : QObject(surface), m_surface(surface), m_stack(qobject_cast<QStackedWidget*>(surface))
    , m_captureTimer(this), m_animation(this)
{
    setObjectName(QStringLiteral("pageTransitions"));
    m_overlay = new PageTransitionOverlay(surface);
    m_captureTimer.setSingleShot(true);
    m_currentPage = m_stack ? m_stack->currentWidget() : nullptr;
    m_animation.setDuration(240);
    m_animation.setStartValue(0.0);
    m_animation.setEndValue(1.0);
    m_animation.setEasingCurve(QEasingCurve::InOutCubic);
    connect(&m_captureTimer, &QTimer::timeout, this, &PageTransitionController::captureAndAnimate);
    connect(&m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        if (m_overlay) static_cast<PageTransitionOverlay*>(m_overlay.data())->setProgress(value.toReal());
    });
    connect(&m_animation, &QVariantAnimation::finished, this, &PageTransitionController::clearPresentation);
    if (m_stack) connect(m_stack, &QStackedWidget::currentChanged, this, [this] {
        m_currentPage = m_stack->currentWidget();
        reveal();
    });
    if (qApp) qApp->installEventFilter(this);
}

PageTransitionController::~PageTransitionController()
{
    // Member QObjects send ChildRemoved during teardown. The application filter
    // must stop inspecting animation state before those members are destroyed.
    if (qApp) qApp->removeEventFilter(this);
    cancel();
    delete m_overlay.data();
}

bool PageTransitionController::isRunning() const
{
    return m_captureTimer.isActive() || m_animation.state() == QAbstractAnimation::Running;
}

bool PageTransitionController::canAnimate(QWidget* page, bool allowHidden) const
{
    if (!m_surface || !page || !m_surface->isVisible() || (!allowHidden && !page->isVisible())
        || m_surface->width() < 1 || m_surface->height() < 1
        || qApp->property("qtMusicReducedMotion").toBool()
        || !page->style()->styleHint(QStyle::SH_Widget_Animate, nullptr, page)) return false;
    for (auto* ancestor = page; ancestor; ancestor = ancestor->parentWidget()) {
        if (ancestor->property("motionDisabled").toBool()) return false;
        if (ancestor->property("motionBoundary").toBool()) break;
    }
    const auto nativeSurface = [](QWidget* widget) {
        return widget->testAttribute(Qt::WA_NativeWindow)
            || widget->inherits("QOpenGLWidget") || widget->inherits("QQuickWidget");
    };
    if (!page->isWindow() && nativeSurface(page)) return false;
    for (auto* child : page->findChildren<QWidget*>())
        if (child->window() == page->window() && child->isVisibleTo(page) && nativeSurface(child)) return false;
    return true;
}

void PageTransitionController::reveal()
{
    const QPixmap outgoing = m_departingFrame;
    m_departingFrame = {};
    cancel();
    QWidget* page = m_stack ? m_stack->currentWidget() : m_surface.data();
    if (!canAnimate(page)) return;
    // Nested tabs and plugin stacks use the same behavior once mounted. Their
    // controllers belong to their widgets and disappear when a plugin unloads.
    for (auto* stack : page->findChildren<QStackedWidget*>()) install(stack);
    for (auto* ancestor = m_surface->parentWidget(); ancestor; ancestor = ancestor->parentWidget()) {
        auto* outer = ancestor->findChild<PageTransitionController*>(
            QStringLiteral("pageTransitions"), Qt::FindDirectChildrenOnly);
        if (outer && outer != this) outer->cancel();
    }
    m_target = page;
    const qreal dpr = page->devicePixelRatioF();
    const bool veil = outgoing.isNull() || page->property("motionLive").toBool()
        || !qApp->property("qtMusicTheme.scene.image").toString().isEmpty()
        || qreal(page->width()) * page->height() * dpr * dpr > 4000000.0;
    QColor background(qApp->property("qtMusicTheme.color.windowBg").toString());
    if (!background.isValid()) background = page->palette().color(QPalette::Window);
    auto* overlay = static_cast<PageTransitionOverlay*>(m_overlay.data());
    overlay->prepare(background, veil, outgoing);
    overlay->setProperty("veilOnly", veil);
    overlay->setGeometry(m_stack ? page->geometry() : m_surface->rect());
    overlay->show(); overlay->raise();
    // Finish same-turn model and layout updates before taking the one frame.
    m_captureTimer.start(0);
}

void PageTransitionController::captureAndAnimate()
{
    if (!m_overlay || !canAnimate(m_target)
        || (m_stack && m_stack->currentWidget() != m_target)) { cancel(); return; }
    auto* overlay = static_cast<PageTransitionOverlay*>(m_overlay.data());
    if (!overlay->property("veilOnly").toBool()) {
        // For a manual entrance the overlay is a child of the page being
        // rendered. Hide it during the single render to avoid recursion.
        overlay->hide();
        const QPixmap frame = m_target->grab();
        if (frame.isNull()) { cancel(); return; }
        overlay->setFrame(frame);
        overlay->show(); overlay->raise();
    }
    m_animation.start();
}

void PageTransitionController::clearPresentation()
{
    if (m_overlay) static_cast<PageTransitionOverlay*>(m_overlay.data())->clear();
    m_target.clear();
}

void PageTransitionController::cancel()
{
    m_captureTimer.stop();
    m_animation.stop();
    clearPresentation();
    m_departingFrame = {};
}

bool PageTransitionController::eventFilter(QObject* watched, QEvent* event)
{
    // QStackedLayout hides the old page before emitting currentChanged. Grab
    // that page here, not the newly selected page after it has already appeared.
    // During rapid navigation retain the on-screen blend, avoiding a jump back
    // to a page that the user never saw in full.
    if (m_stack && watched == m_currentPage && event->type() == QEvent::Hide
        && canAnimate(m_currentPage, true)) {
        const qreal dpr = m_currentPage->devicePixelRatioF();
        if (!m_currentPage->property("motionLive").toBool()
            && qApp->property("qtMusicTheme.scene.image").toString().isEmpty()
            && qreal(m_currentPage->width()) * m_currentPage->height() * dpr * dpr <= 4000000.0) {
            const bool blended = isRunning() && m_overlay && m_overlay->isVisible()
                && !m_overlay->property("veilOnly").toBool();
            m_departingFrame = blended ? m_overlay->grab() : m_currentPage->grab();
        }
        // The following currentChanged completes this handover synchronously.
        return QObject::eventFilter(watched, event);
    }
    if (m_autoReveal && watched == m_surface && event->type() == QEvent::Show) {
        QTimer::singleShot(0, this, [this] {
            if (!m_surface || !m_surface->isVisible() || isRunning()) return;
            for (auto* ancestor = m_surface->parentWidget(); ancestor; ancestor = ancestor->parentWidget()) {
                auto* outer = ancestor->findChild<PageTransitionController*>(
                    QStringLiteral("pageTransitions"), Qt::FindDirectChildrenOnly);
                if (outer && outer->isRunning()) return;
            }
            reveal();
        });
    }
    if (isRunning()) {
        if ((watched == m_surface && (event->type() == QEvent::Resize || event->type() == QEvent::Hide))
            || (watched == m_target && (event->type() == QEvent::Hide || event->type() == QEvent::Destroy))) {
            cancel();
        } else if (watched == qApp && event->type() == QEvent::DynamicPropertyChange) {
            const auto name = static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName();
            if (name == "qtMusicReducedMotion" || name.startsWith("qtMusicTheme.")) cancel();
        } else if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::Wheel
                   || event->type() == QEvent::KeyPress) {
            auto* widget = qobject_cast<QWidget*>(watched);
            if (widget && m_surface && (widget == m_surface || m_surface->isAncestorOf(widget))) cancel();
        }
    }
    return QObject::eventFilter(watched, event);
}

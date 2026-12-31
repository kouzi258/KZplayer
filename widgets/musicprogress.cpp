#include "musicprogress.h"
#include "uimotion.h"

#include <QDynamicPropertyChangeEvent>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

MusicProgress::MusicProgress(QWidget* parent) : QProgressBar(parent)
{
    setTextVisible(false);
    setFixedHeight(5);
    m_tick.setTimerType(Qt::PreciseTimer);
    m_tick.setInterval(16);
    connect(&m_tick, &QTimer::timeout, this, &MusicProgress::advance);
    qApp->installEventFilter(this);
}

void MusicProgress::setBusy()
{
    setRange(0, 0);
    advance();
}

void MusicProgress::setProgress(int current, int total)
{
    if (total <= 0) return setBusy();
    setRange(0, total);
    setValue(qBound(0, current, total));
    advance();
}

void MusicProgress::advance()
{
    const bool motion = UiMotion::enabled(this);
    const bool busy = maximum() == 0;
    const qreal delta = m_elapsed.isValid() ? m_elapsed.restart() : 0;
    if (busy) {
        m_phase = motion ? std::fmod(m_phase + delta/1350., 1.) : .5;
    } else {
        const qreal target = qMax(0, value()) / qreal(maximum());
        // A completed task may close on this very frame.
        if (!motion || value() == maximum() || std::abs(target - m_fraction) < .001)
            m_fraction = target;
        else
            m_fraction += (target - m_fraction) * (1. - std::exp(-delta/68.));
    }
    if (motion && (busy || std::abs(m_fraction*maximum() - qMax(value(),0)) > .0001)) {
        if (!m_tick.isActive()) {
            m_elapsed.start();
            m_tick.start();
        }
    } else {
        m_tick.stop();
        m_elapsed.invalidate();
    }
    update();
}

void MusicProgress::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal r = height()*.5;
    QPainterPath rail;
    rail.addRoundedRect(rect(),r,r);
    QColor ink = palette().color(QPalette::Highlight);
    QColor track = palette().color(QPalette::WindowText);
    track.setAlpha(29);
    p.fillPath(rail,track);
    const bool busy = maximum() == 0;
    const qreal start = busy ? (.33 - .33*std::cos(6.283185307*m_phase))*width() : 0;
    const qreal length = (busy ? .34 : m_fraction)*width();
    if (length <= 0) return;
    QLinearGradient tint(start,0,start+length,0);
    tint.setColorAt(0,ink);
    tint.setColorAt(1,ink.lighter(129));
    p.setBrush(tint);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(QRectF(start,0,length,height()),r,r);
}

void MusicProgress::showEvent(QShowEvent* event)
{
    QProgressBar::showEvent(event);
    advance();
}

void MusicProgress::hideEvent(QHideEvent* event)
{
    m_tick.stop();
    m_elapsed.invalidate();
    QProgressBar::hideEvent(event);
}

bool MusicProgress::eventFilter(QObject* object, QEvent* event)
{
    if (object == qApp && event->type() == QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName() == "qtMusicReducedMotion")
        advance();
    return QProgressBar::eventFilter(object, event);
}

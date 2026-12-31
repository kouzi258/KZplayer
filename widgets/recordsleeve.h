#pragma once

#include "vinyldisc.h"

#include <QApplication>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QVariantAnimation>

// The real cover stays in the sleeve. A plain label can still receive
// artwork through the same setPixmap entry points used during playback.
class RecordSleeve final : public QLabel
{
public:
    using QLabel::QLabel;

    // Only the empty-state illustration reacts to the pointer. A fixed hit area
    // keeps both moving pieces under the same widget throughout the reveal.
    static RecordSleeve* createPlaceholder(QWidget* parent)
    {
        auto* sleeve = new RecordSleeve(parent);
        sleeve->setObjectName(QStringLiteral("emptyRecordSleeve"));
        sleeve->setFixedSize(144, 78);
        sleeve->initMotion();
        return sleeve;
    }

protected:
    void enterEvent(QEnterEvent* event) override
    {
        QLabel::enterEvent(event);
        setOpen(true);
    }
    void leaveEvent(QEvent* event) override
    {
        QLabel::leaveEvent(event);
        setOpen(false);
    }
    void hideEvent(QHideEvent* event) override
    {
        if (m_slide) {
            m_slide->stop();
            m_slide->setCurrentTime(0);
            resetSpin();
        }
        QLabel::hideEvent(event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter paint(this);
        paint.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QPixmap cover = pixmap();
        const bool placeholder = cover.isNull();
        const qreal reveal = m_slide ? m_slide->currentValue().toReal() : 1.0;
        const qreal spread = m_slide ? 90 * reveal : 29;
        const QPointF spindle(50 + spread, 50);
        const qreal artWidth = m_slide ? 100 + spread : 126;
        const qreal scale = m_slide ? qMin((width() - 8.0) / 190, (height() - 12.0) / 100)
                                    : qMin((width() - 4.0) / artWidth, (height() - 4.0) / 100);
        if (scale <= 0) return;
        paint.translate((width() - artWidth * scale) / 2, (height() - 100 * scale) / 2);
        paint.scale(scale, scale);
        const QColor accent = palette().color(QPalette::Highlight);
        const QColor ink = palette().color(QPalette::HighlightedText);
        drawVinylDisc(paint, spindle, accent, ink, m_spin != nullptr, m_spin ? m_spin->currentValue().toReal() : 0);

        QPainterPath jacket;
        const qreal corner = placeholder ? 12 : 5;
        jacket.addRoundedRect(QRectF(0, 0, 100, 100), corner, corner);
        paint.save();
        paint.setClipPath(jacket);
        if (!placeholder) {
            paint.fillPath(jacket, palette().brush(QPalette::Base));
            const int edge = qMin(cover.width(), cover.height());
            const QRect crop((cover.width() - edge) / 2, (cover.height() - edge) / 2, edge, edge);
            paint.drawPixmap(QRectF(0, 0, 100, 100), cover, crop);
        } else {
            QLinearGradient paper(0, 0, 75, 100);
            paper.setColorAt(0, accent.lighter(118));
            paper.setColorAt(1, accent);
            paint.fillPath(jacket, paper);

            // A single beamed pair reads clearly even at small fractional scale factors.
            QPainterPath notes;
            notes.setFillRule(Qt::WindingFill);
            notes.addRoundedRect(QRectF(36, 30, 6, 39), 3, 3);
            notes.addRoundedRect(QRectF(70, 23, 6, 39), 3, 3);
            notes.addEllipse(QPointF(31, 68), 11, 8.5);
            notes.addEllipse(QPointF(65, 61), 11, 8.5);
            notes.moveTo(36, 33);
            notes.quadTo(36, 29, 40, 28);
            notes.lineTo(71, 21.5);
            notes.quadTo(76, 20.5, 76, 25);
            notes.lineTo(76, 33);
            notes.lineTo(36, 41.5);
            notes.closeSubpath();
            paint.fillPath(notes, ink);
        }
        paint.restore();
        paint.setPen(QPen(QColor(0, 0, 0, 28), 1));
        paint.setBrush(Qt::NoBrush);
        paint.drawPath(jacket);
    }

private:
    void initMotion()
    {
        m_slide = new QVariantAnimation(this);
        m_slide->setObjectName(QStringLiteral("recordSlide"));
        m_slide->setStartValue(0.0);
        m_slide->setEndValue(1.0);
        m_slide->setDuration(300);
        m_slide->setEasingCurve(QEasingCurve::InOutCubic);
        m_spin = new QVariantAnimation(this);
        m_spin->setObjectName(QStringLiteral("recordSpin"));
        m_spin->setStartValue(0.0);
        m_spin->setEndValue(360.0);
        m_spin->setDuration(1800); // 33 1/3 rpm
        m_spin->setLoopCount(-1);
        for (auto* motion : {m_slide, m_spin})
            connect(motion, &QVariantAnimation::valueChanged, this, [this] { update(); });
        connect(m_slide, &QVariantAnimation::finished, this, [this] {
            if (m_slide->direction() == QAbstractAnimation::Backward) {
                resetSpin();
            } else if (isVisible() && motionAllowed()) {
                if (m_spin->state() == QAbstractAnimation::Paused) m_spin->resume();
                else m_spin->start();
            }
        });
    }
    bool motionAllowed() const
    {
        return !qApp->property("qtMusicReducedMotion").toBool()
            && style()->styleHint(QStyle::SH_Widget_Animate, nullptr, this);
    }
    void resetSpin()
    {
        m_spin->stop();
        m_spin->setCurrentTime(0);
    }
    void setOpen(bool open)
    {
        if (!m_slide) return;
        if (!motionAllowed()) {
            m_slide->stop();
            resetSpin();
            m_slide->setCurrentTime(open ? m_slide->duration() : 0);
            return;
        }
        if (!open && m_spin->state() == QAbstractAnimation::Running) m_spin->pause();
        if (m_slide->state() == QAbstractAnimation::Stopped
            && m_slide->currentTime() == (open ? m_slide->duration() : 0)) return;
        m_slide->setDirection(open ? QAbstractAnimation::Forward : QAbstractAnimation::Backward);
        if (m_slide->state() == QAbstractAnimation::Stopped) m_slide->start();
    }

    QVariantAnimation* m_slide = nullptr;
    QVariantAnimation* m_spin = nullptr;
};

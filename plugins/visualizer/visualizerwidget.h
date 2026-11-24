#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QVariantMap>
#include <QWidget>
#include <array>
#include "visualizeronsetdetector.h"

class QPainter;
class QPainterPath;

class VisualizerWidget final : public QWidget
{
    Q_OBJECT
public:
    explicit VisualizerWidget(QWidget* parent = nullptr);
    void setPlayback(quint64 session, bool playing);
    void setFrame(const QVariantMap& frame);
    void reset();
    void setMode(int mode);
    void setSmooth(bool smooth);
    void setIntensity(qreal intensity);
    bool hasFreshFrame() const;
    bool isAnimating() const { return m_timer.isActive(); }
    const std::array<qreal, 8>& levels() const { return m_target; }
    QSize sizeHint() const override { return QSize(720, 380); }
signals:
    void availabilityChanged();
    void rippleTriggered(qreal strength);
protected:
    void paintEvent(QPaintEvent*) override;
    void hideEvent(QHideEvent*) override;
private:
    void advance();
    void burst(qreal strength);
    qreal spectrumAt(qreal position) const;
    void drawParticleWave(QPainter& painter, const QRectF& plot, const QPainterPath& clip);
    void drawRipples(QPainter& painter, QPointF center, qreal extent,
                     const QColor& accent, const QColor& secondary);
    QTimer m_timer;
    QElapsedTimer m_freshness;
    QElapsedTimer m_stepClock;
    std::array<qreal, 8> m_target{};
    std::array<qreal, 8> m_display{};
    std::array<qreal, 32> m_spectrumTarget{};
    std::array<qreal, 32> m_spectrum{};
    std::array<qreal, 32> m_peaks{};
    struct Ripple { qreal age = 2; qreal strength = 0; qreal origin = 0; };
    struct Spark { qreal age = 2; qreal angle = 0; qreal speed = 0; qreal strength = 0; };
    std::array<Ripple, 5> m_ripples{};
    std::array<Spark, 180> m_sparks{};
    int m_nextRipple = 0;
    int m_nextSpark = 0;
    VisualizerOnsetDetector m_onsetDetector;
    qreal m_pulse = 0;
    qreal m_energy = 0;
    qreal m_phase = 0;
    qreal m_intensity = 1.1;
    qreal m_emission = 0;
    quint64 m_session = 0;
    qint64 m_lastFrameTimestamp = -1;
    qreal m_rms = 0;
    qreal m_peak = 0;
    qreal m_beat = 0;
    bool m_playing = false;
    bool m_smooth = true;
    int m_mode = 0;
};

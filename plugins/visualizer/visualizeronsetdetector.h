#pragma once

#include <QtGlobal>
#include <array>

// A presentation beat tracker over the host's linear FFT magnitudes. A measured
// bass pulse establishes the grid; an audio attack must confirm every ripple.
class VisualizerOnsetDetector
{
public:
    qreal process(const std::array<qreal, 32>& magnitudes, qreal rms, qreal peak,
                  qreal weightedBeat, qreal elapsedSeconds);
    void reset() { *this = VisualizerOnsetDetector{}; }

private:
    struct Attack { qreal time = 0; qreal weight = 0; };
    bool confirmBeat(qreal time, qreal weight, bool bass, bool remember = true);
    std::array<Attack, 48> m_attacks{};
    int m_attackCount = 0;
    std::array<qreal, 32> m_previous{};
    std::array<qreal, 2> m_average{}, m_deviation{}, m_olderFlux{}, m_previousFlux{}, m_previousScore{};
    qreal m_previousRms = 0;
    qreal m_time = 0, m_previousTime = 0;
    qreal m_period = 0, m_phase = 0, m_lastConfirmation = -10;
    bool m_initialized = false;
};

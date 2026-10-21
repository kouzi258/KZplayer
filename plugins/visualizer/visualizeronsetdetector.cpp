#include "visualizeronsetdetector.h"
#include <cmath>

bool VisualizerOnsetDetector::confirmBeat(qreal time, qreal weight, bool bass, bool remember)
{
    if (bass && remember) {
        if (m_attackCount && time-m_attacks[size_t(m_attackCount-1)].time < .14)
            return false;
        int kept = 0;
        for (int i=0; i<m_attackCount; ++i)
            if (time-m_attacks[size_t(i)].time < 6)
                m_attacks[size_t(kept++)] = m_attacks[size_t(i)];
        if (kept == int(m_attacks.size())) {
            for (int i=1; i<kept; ++i) m_attacks[size_t(i-1)] = m_attacks[size_t(i)];
            --kept;
        }
        m_attacks[size_t(kept++)] = {time, qMin(6.0, weight)};
        m_attackCount = kept;
    }

    if (m_period > 0) {
        const int beats = qRound((time-m_phase)/m_period);
        const qreal error = time-m_phase-beats*m_period;
        // Offbeat instruments cannot advance the grid. Mid-band accents can
        // confirm an established beat, but cannot set tempo.
        const qreal tolerance = qMin(bass ? .075 : .055, m_period*.16);
        if (beats < 1 || std::abs(error) > tolerance
            || time-m_lastConfirmation < m_period*.65)
            return false;
        if (bass) m_period = qBound(.30, m_period+.08*error/beats, 1.0);
        m_phase += beats*m_period + (bass ? .35 : .1)*error;
        m_lastConfirmation = time;
        return true;
    }
    if (!bass || m_attackCount < 4) return false;

    // Fit a bounded six-second history, requiring four recurring attacks and
    // both weighted agreement and occupied beats. No song-specific BPM/phase.
    qreal bestScore = 0, bestPeriod = 0, totalWeight = 0;
    for (int i=0; i<m_attackCount; ++i) totalWeight += m_attacks[size_t(i)].weight;
    for (int i=0; i<m_attackCount-1; ++i) {
        for (int divisor=1; divisor<=20; ++divisor) {
            const qreal period = (time-m_attacks[size_t(i)].time)/divisor;
            if (period < .30 || period > 1.0) continue;
            std::array<qreal, 22> beats{};
            const qreal tolerance = qMin(.065, period*.13);
            for (int j=0; j<m_attackCount; ++j) {
                const auto& attack = m_attacks[size_t(j)];
                const int beat = qRound((time-attack.time)/period);
                const qreal error = std::abs(time-attack.time-beat*period);
                if (beat >= 0 && beat < int(beats.size()) && error < tolerance)
                    beats[size_t(beat)] = qMax(beats[size_t(beat)], attack.weight*(1-.5*error/tolerance));
            }
            qreal weightSum = 0;
            int count = 0, oldest = 0;
            for (int j=0; j<int(beats.size()); ++j) if (beats[size_t(j)] > 0) {
                ++count; oldest = j; weightSum += beats[size_t(j)];
            }
            if (count < 4 || oldest < 3 || weightSum/totalWeight < .50
                || qreal(count)/(oldest+1) < .65) continue;
            const qreal score = weightSum/std::pow(oldest+1, .15);
            if (score > bestScore) { bestScore = score; bestPeriod = period; }
        }
    }
    if (bestPeriod <= 0) return false;
    m_period = bestPeriod; m_phase = time; m_lastConfirmation = time;
    return true;
}

qreal VisualizerOnsetDetector::process(const std::array<qreal,32>& magnitudes,
                                      qreal rms, qreal peak, qreal weightedBeat,
                                      qreal elapsedSeconds)
{
    Q_UNUSED(peak);
    Q_UNUSED(weightedBeat);
    const qreal dt = std::isfinite(elapsedSeconds) ? qBound(0.0, elapsedSeconds, 1.5) : 0;
    std::array<qreal,32> spectrum{};
    for (size_t i=0; i<spectrum.size(); ++i)
        spectrum[i] = std::isfinite(magnitudes[i]) ? qBound(0.0, magnitudes[i], 2.0) : 0;
    if (!m_initialized) {
        m_previous = spectrum; m_initialized = true;
        return 0;
    }
    if (dt <= 0) return 0;
    m_time += dt;
    if (m_period > 0 && m_time-m_lastConfirmation > qMax(5.0, m_period*8)) {
        m_period = 0; m_attackCount = 0;
    }
    std::array<qreal,2> flux{}, score{};
    // Deep bass anchors the pulse. Linear flux avoids amplifying tiny changes
    // in quiet bins (log ratios made sustained vocals/guitars look percussive).
    for (size_t i=0; i<4; ++i) flux[0] += qMax(0.0,spectrum[i]-m_previous[i])/4;
    for (size_t i=10; i<23; ++i) flux[1] += qMax(0.0,spectrum[i]-m_previous[i])/13;
    std::array<bool,2> attack{};
    for (size_t g=0; g<2; ++g) {
        score[g] = flux[g]/qMax(.006,m_average[g]+m_deviation[g]);
        attack[g] = m_previousFlux[g] > m_olderFlux[g]*1.1
            && m_previousFlux[g] >= flux[g] && m_previousScore[g] > (g==0 ? 1.35 : 2.0);
        const qreal response = 1-std::exp(-dt*1.5);
        m_deviation[g] += (std::abs(flux[g]-m_average[g])-m_deviation[g])*response;
        m_average[g] += (flux[g]-m_average[g])*response;
    }
    qreal strength = 0;
    // Once locked, fire on the rising attack rather than waiting one more
    // analysis callback for its peak. The same grid/refractory gate still applies.
    if (m_period > 0 && rms > .012 && score[0] > 1.35
        && flux[0] > m_previousFlux[0]*1.1 && confirmBeat(m_time, score[0], true, false))
        strength = qBound(.35, .35+.16*std::log1p(score[0])+qMin(1.0,rms/.28)*.3, 1.0);
    if (strength == 0 && m_previousRms > .012 && (attack[0] || attack[1])) {
        const qreal score = m_previousScore[attack[0] ? 0 : 1];
        if (confirmBeat(m_previousTime, score, attack[0]))
            strength = qBound(.35, .35+.16*std::log1p(score)+qMin(1.0,m_previousRms/.28)*.3, 1.0);
    }
    m_olderFlux = m_previousFlux; m_previousFlux = flux; m_previousScore = score;
    m_previous = spectrum; m_previousRms = rms; m_previousTime = m_time;
    return strength;
}

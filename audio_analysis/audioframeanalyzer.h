#ifndef AUDIOFRAMEANALYZER_H
#define AUDIOFRAMEANALYZER_H

#include "audioanalysisframe.h"

#include <array>
#include <complex>

namespace AudioAnalysis
{
class AudioFrameAnalyzer final
{
public:
    Frame analyze(const PcmFrame& pcmFrame);
    void reset();

private:
    static constexpr int FftSize = 1024;
    static constexpr int EnergyHistorySize = 43;

    void transform(
        std::array<std::complex<float>, FftSize>* values) const;
    void calculateSpectrum(
        const std::array<std::complex<float>, FftSize>& values,
        int sampleRate,
        std::array<float, SpectrumBandCount>* bands) const;
    void calculateBeat(float energy,
                       float* strength,
                       float* confidence);
    void calculateVisualSpectrum(
        const std::array<std::complex<float>, FftSize>& values,
        int sampleRate,
        std::array<float, VisualSpectrumBandCount>* bands,
        std::array<float, VisualSpectrumBandCount>* magnitudes) const;

    std::array<float, EnergyHistorySize> m_energyHistory{};
    int m_energyHistoryIndex = 0;
    int m_energyHistoryCount = 0;
};
}

#endif // AUDIOFRAMEANALYZER_H

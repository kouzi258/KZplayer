#include "audioframeanalyzer.h"

#include <QtMath>

#include <algorithm>
#include <cmath>

namespace
{
constexpr float Pi = 3.14159265358979323846F;
constexpr std::array<float, AudioAnalysis::SpectrumBandCount + 1>
    BandEdges = {
        20.0F,
        60.0F,
        120.0F,
        250.0F,
        500.0F,
        1000.0F,
        2500.0F,
        6000.0F,
        24000.0F
    };

float normalizedSample(qint16 sample)
{
    return static_cast<float>(sample) / 32768.0F;
}
}

namespace AudioAnalysis
{
Frame AudioFrameAnalyzer::analyze(const PcmFrame& pcmFrame)
{
    Frame frame;
    frame.sessionId = pcmFrame.sessionId;
    frame.playbackTimestampMs =
        pcmFrame.presentationTimestampMs;

    if (pcmFrame.sampleRate <= 0
        || pcmFrame.channels <= 0
        || pcmFrame.sampleCount <= 0)
    {
        return frame;
    }

    const int boundedSampleCount =
        qBound(0, pcmFrame.sampleCount, PcmSampleCapacity);
    const int availableFrames =
        boundedSampleCount / pcmFrame.channels;
    if (availableFrames <= 0)
    {
        return frame;
    }

    double squareSum = 0.0;
    float peak = 0.0F;
    for (int index = 0; index < boundedSampleCount; ++index)
    {
        const float sample =
            normalizedSample(
                pcmFrame.samples[static_cast<std::size_t>(index)]);
        squareSum += static_cast<double>(sample * sample);
        peak = std::max(peak, std::abs(sample));
    }
    frame.rms = static_cast<float>(
        std::sqrt(squareSum / boundedSampleCount));
    frame.peak = peak;

    std::array<std::complex<float>, FftSize> values{};
    const int transformFrames =
        std::min(availableFrames, FftSize);
    for (int frameIndex = 0;
         frameIndex < transformFrames;
         ++frameIndex)
    {
        float mono = 0.0F;
        const int firstSample = frameIndex * pcmFrame.channels;
        for (int channel = 0;
             channel < pcmFrame.channels;
             ++channel)
        {
            mono += normalizedSample(
                pcmFrame.samples[
                    static_cast<std::size_t>(
                        firstSample + channel)]);
        }
        mono /= static_cast<float>(pcmFrame.channels);
        const float window =
            0.5F
            * (1.0F
               - std::cos(
                   2.0F * Pi * frameIndex
                   / static_cast<float>(FftSize - 1)));
        values[static_cast<std::size_t>(frameIndex)] =
            std::complex<float>(mono * window, 0.0F);
    }

    transform(&values);
    calculateSpectrum(values,
                      pcmFrame.sampleRate,
                      &frame.bands);
    calculateBeat(frame.rms * frame.rms,
                  &frame.beatStrength,
                  &frame.beatConfidence);
    calculateVisualSpectrum(values, pcmFrame.sampleRate, &frame.visualBands, &frame.spectralMagnitudes);
    return frame;
}

void AudioFrameAnalyzer::calculateVisualSpectrum(
    const std::array<std::complex<float>, FftSize>& values,
    int sampleRate,
    std::array<float, VisualSpectrumBandCount>* bands,
    std::array<float, VisualSpectrumBandCount>* magnitudes) const
{
    // Reuse the same FFT. Normalize the Hann-window magnitudes before a soft
    // knee so loud bass retains dynamics instead of clipping to identical 1s.
    const float binHz = float(sampleRate) / FftSize;
    const float high = std::min(18000.0F, sampleRate * 0.48F);
    const float low = std::min(40.0F, high * 0.5F);
    for (int band = 0; band < VisualSpectrumBandCount; ++band) {
        const float left = low * std::pow(high / low, float(band) / VisualSpectrumBandCount);
        const float right = low * std::pow(high / low, float(band + 1) / VisualSpectrumBandCount);
        float magnitude = 0;
        int count = 0;
        for (int bin = qMax(1, int(std::ceil(left / binHz)));
             bin < FftSize / 2 && bin * binHz < right; ++bin) {
            const float value = std::abs(values[size_t(bin)]);
            magnitude += value * value;
            ++count;
        }
        if (count) magnitude = std::sqrt(magnitude / count);
        else {
            // Log intervals narrower than the FFT resolution interpolate
            // neighboring bins; they are not independent new measurements.
            const float center = qBound(1.0F, std::sqrt(left * right) / binHz, float(FftSize / 2 - 2));
            const int bin = int(center);
            const float fraction = center - bin;
            magnitude = std::abs(values[size_t(bin)]) * (1 - fraction)
                        + std::abs(values[size_t(bin + 1)]) * fraction;
        }
        const float amplitude = magnitude * 4.0F / FftSize;
        (*magnitudes)[size_t(band)] = amplitude;
        (*bands)[size_t(band)] = std::pow(amplitude / (amplitude + 0.035F), 0.7F);
    }
}

void AudioFrameAnalyzer::reset()
{
    m_energyHistory.fill(0.0F);
    m_energyHistoryIndex = 0;
    m_energyHistoryCount = 0;
}

void AudioFrameAnalyzer::transform(
    std::array<std::complex<float>, FftSize>* values) const
{
    if (!values)
    {
        return;
    }

    for (int index = 1, reversed = 0;
         index < FftSize;
         ++index)
    {
        int bit = FftSize >> 1;
        for (; reversed & bit; bit >>= 1)
        {
            reversed ^= bit;
        }
        reversed ^= bit;
        if (index < reversed)
        {
            std::swap((*values)[static_cast<std::size_t>(index)],
                      (*values)[static_cast<std::size_t>(reversed)]);
        }
    }

    for (int length = 2;
         length <= FftSize;
         length <<= 1)
    {
        const float angle = -2.0F * Pi / length;
        const std::complex<float> root(
            std::cos(angle),
            std::sin(angle));
        for (int offset = 0;
             offset < FftSize;
             offset += length)
        {
            std::complex<float> factor(1.0F, 0.0F);
            for (int index = 0;
                 index < length / 2;
                 ++index)
            {
                const auto even =
                    (*values)[static_cast<std::size_t>(
                        offset + index)];
                const auto odd =
                    (*values)[static_cast<std::size_t>(
                        offset + index + length / 2)]
                    * factor;
                (*values)[static_cast<std::size_t>(
                    offset + index)] = even + odd;
                (*values)[static_cast<std::size_t>(
                    offset + index + length / 2)] = even - odd;
                factor *= root;
            }
        }
    }
}

void AudioFrameAnalyzer::calculateSpectrum(
    const std::array<std::complex<float>, FftSize>& values,
    int sampleRate,
    std::array<float, SpectrumBandCount>* bands) const
{
    if (!bands || sampleRate <= 0)
    {
        return;
    }

    bands->fill(0.0F);
    std::array<int, SpectrumBandCount> binCounts{};
    const int binLimit = FftSize / 2;
    for (int bin = 1; bin < binLimit; ++bin)
    {
        const float frequency =
            static_cast<float>(bin * sampleRate) / FftSize;
        for (int band = 0;
             band < SpectrumBandCount;
             ++band)
        {
            if (frequency >= BandEdges[static_cast<std::size_t>(band)]
                && frequency
                    < BandEdges[static_cast<std::size_t>(band + 1)])
            {
                (*bands)[static_cast<std::size_t>(band)] +=
                    std::abs(values[static_cast<std::size_t>(bin)]);
                ++binCounts[static_cast<std::size_t>(band)];
                break;
            }
        }
    }

    for (int band = 0; band < SpectrumBandCount; ++band)
    {
        const int count =
            binCounts[static_cast<std::size_t>(band)];
        if (count == 0)
        {
            continue;
        }
        const float average =
            (*bands)[static_cast<std::size_t>(band)] / count;
        (*bands)[static_cast<std::size_t>(band)] =
            qBound(0.0F,
                   std::log1p(average * 2.5F) / 2.4F,
                   1.0F);
    }
}

void AudioFrameAnalyzer::calculateBeat(
    float energy,
    float* strength,
    float* confidence)
{
    float average = 0.0F;
    for (int index = 0;
         index < m_energyHistoryCount;
         ++index)
    {
        average +=
            m_energyHistory[static_cast<std::size_t>(index)];
    }
    if (m_energyHistoryCount > 0)
    {
        average /= m_energyHistoryCount;
    }

    float variance = 0.0F;
    for (int index = 0;
         index < m_energyHistoryCount;
         ++index)
    {
        const float delta =
            m_energyHistory[static_cast<std::size_t>(index)]
            - average;
        variance += delta * delta;
    }
    if (m_energyHistoryCount > 0)
    {
        variance /= m_energyHistoryCount;
    }

    const float threshold =
        average * 1.32F + std::sqrt(variance) * 0.35F;
    const float denominator = std::max(threshold, 0.0001F);
    *strength =
        m_energyHistoryCount >= 8
            ? qBound(0.0F,
                     (energy - threshold) / denominator,
                     1.0F)
            : 0.0F;
    *confidence =
        m_energyHistoryCount >= 8
            ? qBound(0.0F,
                     average / (average + 0.004F),
                     1.0F)
            : 0.0F;

    m_energyHistory[
        static_cast<std::size_t>(m_energyHistoryIndex)] = energy;
    m_energyHistoryIndex =
        (m_energyHistoryIndex + 1) % EnergyHistorySize;
    m_energyHistoryCount =
        std::min(m_energyHistoryCount + 1,
                 EnergyHistorySize);
}
}

#ifndef AUDIOANALYSISFRAME_H
#define AUDIOANALYSISFRAME_H

#include <QMetaType>
#include <QtGlobal>

#include <array>

namespace AudioAnalysis
{
// A 4096-frame FLAC block at 44.1 kHz expands to ~4458 stereo frames at 48 kHz.
constexpr int PcmSampleCapacity = 9216;
constexpr int SpectrumBandCount = 8;
constexpr int VisualSpectrumBandCount = 32;

struct PcmFrame
{
    quint64 sessionId = 0;
    qint64 presentationTimestampMs = 0;
    int sampleRate = 0;
    int channels = 0;
    int sampleCount = 0;
    std::array<qint16, PcmSampleCapacity> samples{};
};

struct Frame
{
    quint64 sessionId = 0;
    qint64 playbackTimestampMs = 0;
    float rms = 0.0F;
    float peak = 0.0F;
    std::array<float, SpectrumBandCount> bands{};
    std::array<float, VisualSpectrumBandCount> visualBands{};
    // Linear FFT amplitudes before the visual soft knee, for transient detection.
    std::array<float, VisualSpectrumBandCount> spectralMagnitudes{};
    float beatStrength = 0.0F;
    float beatConfidence = 0.0F;
};

enum class Availability
{
    Inactive,
    Ready,
    Unavailable,
    Desynchronized,
    Overloaded
};

struct Diagnostics
{
    Availability availability = Availability::Inactive;
    quint64 sessionId = 0;
    quint64 producedFrames = 0;
    quint64 analyzedFrames = 0;
    quint64 droppedFrames = 0;
    quint64 skippedFrames = 0;
    qint64 driftMs = 0;
};
}

Q_DECLARE_METATYPE(AudioAnalysis::Frame)
Q_DECLARE_METATYPE(AudioAnalysis::Diagnostics)

#endif // AUDIOANALYSISFRAME_H

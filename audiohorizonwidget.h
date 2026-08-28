#ifndef AUDIOHORIZONWIDGET_H
#define AUDIOHORIZONWIDGET_H

#include "audio_analysis/audioanalysisframe.h"
#include "themeawarewidget.h"

#include <array>

class AudioHorizonWidget final : public ThemeAwareWidget
{
public:
    explicit AudioHorizonWidget(QWidget* parent = nullptr);

    void setLevels(
        const std::array<float, AudioAnalysis::SpectrumBandCount>& bands,
        float rms,
        float beatStrength);
    void reset();
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    std::array<float, AudioAnalysis::SpectrumBandCount> m_bands{};
    float m_rms = 0.0F;
    float m_beatStrength = 0.0F;
};

#endif // AUDIOHORIZONWIDGET_H

#ifndef VOLUMETOOL_H
#define VOLUMETOOL_H

#include "themeawarewidget.h"
#include "audio_output/audiooutputtypes.h"

#include <QMetaObject>

class QLabel;
class QSlider;
class QComboBox;
class QCheckBox;
class QShowEvent;
class ThemedIconButton;
class IAudioOutputService;

class VolumeTool : public ThemeAwareWidget
{
    Q_OBJECT

public:
    explicit VolumeTool(QWidget* parent = nullptr);
    ~VolumeTool() override;

    void calcVolume();
    void onSilenceBtnClicked();
    void setAudioOutputService(IAudioOutputService* service);
    void renderPlaybackVolume(int volume, bool muted);

signals:
    void setMusicMuted(bool muted);
    void setMusicVolume(int volume);
    void playbackPreferencesRequested();

protected:
    void onThemeChanged() override;
    void showEvent(QShowEvent* event) override;

private:
    void updatePresentation();
    void renderAudioOutputSnapshot(
        const AudioOutputSnapshot& snapshot);
    QString stateText(const AudioOutputSnapshot& snapshot) const;

private:
    ThemedIconButton* m_muteButton;
    QSlider* m_slider;
    QLabel* m_valueLabel;
    QComboBox* m_deviceCombo;
    ThemedIconButton* m_refreshButton;
    QLabel* m_deviceStateLabel;
    QCheckBox* m_autoFallbackCheck;
    IAudioOutputService* m_audioOutputService = nullptr;
    QMetaObject::Connection m_audioOutputConnection;
    bool m_isMuted = false;
};

#endif // VOLUMETOOL_H

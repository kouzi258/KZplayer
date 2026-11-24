#pragma once
#include "playback_state/playbackstatestore.h"
#include <QWidget>

class QCheckBox;
class QSpinBox;

class PlaybackPreferencesWidget final : public QWidget
{
    Q_OBJECT
public:
    explicit PlaybackPreferencesWidget(QWidget* parent = nullptr);
    void setPreferences(const PlaybackPreferences& value);
    PlaybackPreferences preferences() const;
signals:
    void edited();
private:
    void updateDependencies();
    QCheckBox *m_rememberVolume, *m_restoreQueue, *m_restorePosition, *m_autoPlay;
    QSpinBox* m_startupVolume;
    bool m_loading = false;
};

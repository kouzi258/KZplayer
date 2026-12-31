#ifndef IMMERSIVEPLAYBACKPAGE_H
#define IMMERSIVEPLAYBACKPAGE_H

#include "immersivelyricsview.h"
#include "audio_analysis/audioanalysisframe.h"
#include "playbackcoordinator.h"
#include "themeawarewidget.h"

#include <QPixmap>
#include <QVector>

class AmbientBackgroundWidget;
class AudioHorizonWidget;
class QKeyEvent;
class QMouseEvent;
class QLabel;
class QListWidget;
class MusicSlider;
class QFrame;
class QGridLayout;
class QHBoxLayout;
class QPushButton;
class QResizeEvent;
class QSlider;
class QShowEvent;
class QStackedWidget;
class QVBoxLayout;
class ThemedIconButton;
class VinylRecordWidget;

class ImmersivePlaybackPage final : public ThemeAwareWidget
{
    Q_OBJECT

public:
    explicit ImmersivePlaybackPage(QWidget* parent = nullptr);

    void showPage();
    void hidePage();
    bool isPageVisible() const;

    void renderPlayback(const PlaybackSnapshot& snapshot, double rate = 1.);
    void renderQueue(const PlaybackQueueSnapshot& snapshot);
    void renderLyrics(const ImmersiveLyricsSnapshot& snapshot);
    void setCoverPixmap(const QPixmap& cover);
    void setVisualActivity(bool active);
    void renderAudioAnalysis(const AudioAnalysis::Frame& frame);
    void resetAudioAnalysis();
    QStackedWidget* visualizationStack() const { return m_visualizationStack; }
    void setVisualizerAvailable(bool available);
    void showVisualization();

signals:
    void togglePlaybackRequested();
    void previousRequested();
    void nextRequested();
    void playbackModeRequested();
    void seekPreviewRequested(qreal ratio);
    void seekRequested(qreal ratio);
    void lyricSeekRequested(qint64 positionMs);
    void timedLineReached(qint64 positionMs);
    void volumeRequested(int volume);
    void queueIndexRequested(int index);
    void closeRequested();
    void visualizationRequested();

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void updateResponsiveLayout();
    void updateLyricMode();
    void updateQueueSelection(int index);
    QString trackSubtitle(const PlaybackQueueItem& item) const;

private:
    AmbientBackgroundWidget* m_background;
    QWidget* m_content;
    QVBoxLayout* m_rootLayout;
    QHBoxLayout* m_bodyLayout;
    QWidget* m_lyricsColumn;
    QWidget* m_centerColumn;
    QWidget* m_queueColumn;
    QFrame* m_trackMeta;
    QFrame* m_transportBar;
    QFrame* m_playbackDock;
    QWidget* m_progressRow;
    QGridLayout* m_dockLayout;
    ImmersiveLyricsView* m_lyricsView;
    VinylRecordWidget* m_vinyl;
    AudioHorizonWidget* m_audioHorizon;
    QLabel* m_trackStateLabel;
    QLabel* m_titleLabel;
    QLabel* m_artistLabel;
    QLabel* m_errorLabel;
    QLabel* m_currentTimeLabel;
    QLabel* m_durationLabel;
    QLabel* m_compactLyricLabel;
    QLabel* m_queueCountLabel;
    MusicSlider* m_progressSlider;
    ThemedIconButton* m_modeButton;
    ThemedIconButton* m_previousButton;
    ThemedIconButton* m_playButton;
    ThemedIconButton* m_nextButton;
    ThemedIconButton* m_queueButton;
    QPushButton* m_closeButton;
    QPushButton* m_lyricMode;
    QPushButton* m_visualizerButton;
    QStackedWidget* m_visualizationStack;
    QListWidget* m_queueList;
    QSlider* m_volumeSlider;
    QPushButton* m_volumeButton;
    PlaybackSnapshot m_playbackSnapshot;
    ImmersiveLyricsSnapshot m_lyricSnapshot;
    int m_queuePreference = -1; // automatic until the user toggles it
    int m_savedVolume = 20;
    quint64 m_queueRevision = 0;
    int m_nowPlayingRow = -1;
    float m_smoothedRms = 0.0F;
    float m_smoothedPeak = 0.0F;
    float m_smoothedBeat = 0.0F;
    std::array<float, AudioAnalysis::SpectrumBandCount>
        m_smoothedBands{};
};

#endif // IMMERSIVEPLAYBACKPAGE_H

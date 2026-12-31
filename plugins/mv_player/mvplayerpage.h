#pragma once

#include "mvvideobackend.h"
#include <QElapsedTimer>
#include <QPointer>
#include <QWidget>

class QDialog;
class QFileDialog;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedLayout;
class QVBoxLayout;
class QTimer;
class MvTransportButton;
class MvPoster;
class MvSlider;
class MvCatalogWidget;
class QTabWidget;

class MvPlayerPage final : public QWidget
{
    Q_OBJECT
public:
    explicit MvPlayerPage(QWidget* parent = nullptr);
    ~MvPlayerPage() override;
    MvVideoBackend* backend() const { return m_backend; }
    void setActive(bool active);
    void setVolume(int volume);
    void setMuted(bool muted);
    bool isVideoFullScreen() const { return m_fullScreen; }
    QString playbackSessionId() const { return m_playbackSessionId; }
    QString mediaTitle() const { return m_mediaTitle; }
    bool isFileDialogOpen() const;
    bool openFileDialog();
    bool pausePlayback();
    bool resumePlayback();
    bool stopPlayback();
    void setLibrary(QObject* capability);
    int pendingOperationCount() const;
    bool seekPlayback(qint64 positionMs);
public slots:
    bool openSource(const QUrl& source, const QString& title = {});
    void togglePlayback();
    void toggleFullScreen();
signals:
    void volumeChanged(int volume);
    void mutedChanged(bool muted);
    void controlRequested();
    void videoChanged();
    void audioRequested();
protected:
    bool eventFilter(QObject* object, QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void hideEvent(QHideEvent* event) override;
private:
    void chooseFile();
    void openAddress();
    void updateControls();
    void showPosterBeforeSwitch(bool opening);
    void setupShortcuts();
    void syncFullScreenControls();
    void setControlsHidden(bool hidden);
    void watchPointer();
    void updateSoundControls();
    void stepBy(qint64 milliseconds);
    void updateTime();
    void showError(const QString& message);
    void leaveFullScreen(bool resume);
    void moveSurface(bool fullScreen, bool resume);
    void bindVideoOutput();
    void notifyVideoChanged();
    MvVideoBackend* m_backend;
    MvCatalogWidget* m_catalog;
    QTabWidget* m_tabs;
    QVBoxLayout* m_layout;
    QWidget* m_surface;
    QStackedLayout* m_stage;
    MvPoster* m_poster;
    QWidget* m_info;
    QWidget* m_bar;
    QTimer* m_idleWatch;
    QElapsedTimer m_idleElapsed;
    QPoint m_pointer;
    bool m_controlsHidden = false;
    QWidget* m_video;
    QLineEdit* m_address;
    QLabel* m_title;
    QLabel* m_status;
    QLabel* m_time;
    QLabel* m_level;
    MvTransportButton* m_play;
    MvTransportButton* m_stop;
    MvTransportButton* m_back;
    MvTransportButton* m_forward;
    MvTransportButton* m_mute;
    MvTransportButton* m_fullScreenButton;
    MvSlider* m_position;
    MvSlider* m_volume;
    QPointer<QDialog> m_fullScreenWindow;
    QPointer<QFileDialog> m_fileDialog;
    bool m_active = false;
    bool m_fullScreen = false;
    bool m_changingOutput = false;
    bool m_applyingControl = false;
    bool m_openingBoundSource = false;
    QString m_playbackSessionId;
    QString m_mediaTitle;
};

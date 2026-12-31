#ifndef STARTUPSPLASH_H
#define STARTUPSPLASH_H

#include <QWidget>
#include <QElapsedTimer>
#include <QPixmap>
#include <functional>

class QCloseEvent;
class QLabel;
class QTimer;
class MusicProgress;

class StartupSplash final : public QWidget
{
    Q_OBJECT

public:
    explicit StartupSplash(QWidget* parent = nullptr);

    void setStage(int progress, const QString& status, const QString& detail = {});
    void setBusyStage(const QString& status, const QString& detail = {});
    // Only non-GUI work belongs here. The task is joined before returning;
    // results captured by reference can then be consumed on the GUI thread.
    QString runBackgroundTask(const std::function<void()>& task);
    void complete(QWidget* mainWindow);

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void updateText(const QString& status, const QString& detail);
    void syncMotion();
    void renderLandscape();
    QTimer* m_frames = nullptr;
    QElapsedTimer m_clock;
    QPixmap m_landscape;
    QLabel* m_status = nullptr;
    QLabel* m_detail = nullptr;
    QLabel* m_percent = nullptr;
    MusicProgress* m_progress = nullptr;
    int m_lastProgress = 0;
    bool m_runningTask = false;
    bool m_complete = false;
};

#endif // STARTUPSPLASH_H

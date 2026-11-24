#ifndef STARTUPSPLASH_H
#define STARTUPSPLASH_H

#include <QWidget>
#include <functional>

class QCloseEvent;
class QLabel;
class QMovie;
class QProgressBar;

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
    void closeEvent(QCloseEvent* event) override;

private:
    void updateText(const QString& status, const QString& detail);
    QMovie* m_movie = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_detail = nullptr;
    QLabel* m_percent = nullptr;
    QProgressBar* m_progress = nullptr;
    int m_lastProgress = 0;
    bool m_runningTask = false;
    bool m_complete = false;
};

#endif // STARTUPSPLASH_H

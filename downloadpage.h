#ifndef DOWNLOADPAGE_H
#define DOWNLOADPAGE_H

#include <QWidget>
#include <QMap>
#include <QLabel>
#include <QProgressBar>
#include <QString>

class QPushButton;
class QVBoxLayout;
class QScrollArea;

class DownloadPage : public QWidget
{
    Q_OBJECT

public:
    explicit DownloadPage(QWidget* parent = nullptr);

    void setDownloadDirectory(const QString& path);
    QString downloadDirectory() const;

    void addOrUpdateTask(const QString& musicId,
                         const QString& title,
                         const QString& sourceUrl,
                         const QString& savePath);
    void updateTaskProgress(const QString& musicId, qint64 bytesReceived, qint64 bytesTotal);
    void updateTaskStatus(const QString& musicId, const QString& statusText);
    void markTaskFinished(const QString& musicId, const QString& statusText);

signals:
    void backRequested();
    void openDirectoryRequested(const QString& path);

private slots:
    void onBackClicked();
    void onOpenDirectoryClicked();

private:
    struct TaskWidgets
    {
        QWidget* card = nullptr;
        QLabel* titleLabel = nullptr;
        QLabel* sourceLabel = nullptr;
        QLabel* pathLabel = nullptr;
        QLabel* statusLabel = nullptr;
        QProgressBar* progressBar = nullptr;
    };

    TaskWidgets createTaskWidgets(const QString& musicId);
    TaskWidgets* findTaskWidgets(const QString& musicId);
    void refreshEmptyState();
    void refreshSummary();

private:
    QLabel* titleLabel;
    QLabel* summaryLabel;
    QLabel* directoryLabel;
    QLabel* emptyLabel;
    QPushButton* backButton;
    QPushButton* openDirButton;
    QWidget* listContainer;
    QVBoxLayout* tasksLayout;
    QString downloadDir;
    QMap<QString, TaskWidgets> taskWidgets;
};

#endif // DOWNLOADPAGE_H

#ifndef UPLOADMODULEPAGE_H
#define UPLOADMODULEPAGE_H

#include "interface/IMusicUploadService.h"

#include <QHash>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QProgressBar;
class QVBoxLayout;

class UploadModulePage final : public QWidget
{
    Q_OBJECT

public:
    explicit UploadModulePage(QWidget* parent = nullptr);

    void setPolicy(const MusicUploadPolicy& policy);
    void setSelectedFile(const QString& filePath);
    bool submitSelectedFile(QString* validationError = nullptr);
    void renderTasks(const QList<MusicUploadSnapshot>& tasks);
    int taskProgress(const QString& taskId) const;
    QString taskState(const QString& taskId) const;
    void cancelTask(const QString& taskId);

signals:
    void backRequested();
    void uploadRequested(const QString& localPath);
    void cancelRequested(const QString& taskId);

private slots:
    void chooseFile();
    void startUpload();
    void openFileFolder();

private:
    struct TaskWidgets
    {
        QWidget* card = nullptr;
        QLabel* title = nullptr;
        QLabel* detail = nullptr;
        QLabel* status = nullptr;
        QProgressBar* progress = nullptr;
        QPushButton* cancel = nullptr;
        QString state;
    };

    QString validateSelectedFile() const;
    TaskWidgets createTaskCard(const QString& taskId);
    void renderTask(const MusicUploadSnapshot& snapshot);
    void refreshPolicyText();

    MusicUploadPolicy m_policy;
    QLabel* m_policyLabel = nullptr;
    QLabel* m_directoryLabel = nullptr;
    QLabel* m_validationLabel = nullptr;
    QLineEdit* m_fileEdit = nullptr;
    QPushButton* m_uploadButton = nullptr;
    QWidget* m_tasksContainer = nullptr;
    QVBoxLayout* m_tasksLayout = nullptr;
    QLabel* m_emptyLabel = nullptr;
    QString m_selectedFile;
    QHash<QString, TaskWidgets> m_tasks;
};

#endif // UPLOADMODULEPAGE_H

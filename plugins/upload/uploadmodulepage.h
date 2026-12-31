#ifndef UPLOADMODULEPAGE_H
#define UPLOADMODULEPAGE_H

#include "interface/IMusicUploadService.h"
#include "interface/IMusicTagService.h"
#include "interface/AccountSyncTypes.h"

#include <QHash>
#include <QWidget>

class CatalogScene;
class QLabel;
class QLineEdit;
class QComboBox;
class QTabBar;
class QListWidget;
class QPushButton;
class QProgressBar;
class QVBoxLayout;

class UploadModulePage final : public QWidget
{
    Q_OBJECT

public:
    explicit UploadModulePage(QWidget* parent = nullptr);

    void setPolicy(const MusicUploadPolicy& policy);
    void renderAccount(const AccountSessionSnapshot& account);
    void setSelectedFile(const QString& filePath);
    bool submitSelectedFile(QString* validationError = nullptr);
    void renderTasks(const QList<MusicUploadSnapshot>& tasks);
    void renderTags(const MusicTagServiceSnapshot& snapshot);
    int taskProgress(const QString& taskId) const;
    QString taskState(const QString& taskId) const;
    void cancelTask(const QString& taskId);

signals:
    void backRequested();
    void loginRequested();
    void uploadRequested(const QString& localPath);
    void cancelRequested(const QString& taskId);
    void tagSearchRequested(const QString& query);
    void uploadTagProposalsRequested(const QString& uploadId);
    void tagProposalRequested(const QString& uploadId,
                              const QString& title,
                              MusicTagProminence prominence);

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
    QString selectedUploadId() const;

    MusicUploadPolicy m_policy;
    CatalogScene* m_scene = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_policyLabel = nullptr;
    QLabel* m_accountLabel = nullptr;
    QPushButton* m_loginButton = nullptr;
    QPushButton* m_chooseButton = nullptr;
    QPushButton* m_openFolderButton = nullptr;
    QLabel* m_directoryLabel = nullptr;
    QLabel* m_validationLabel = nullptr;
    QLineEdit* m_fileEdit = nullptr;
    QPushButton* m_uploadButton = nullptr;
    QWidget* m_tasksContainer = nullptr;
    QVBoxLayout* m_tasksLayout = nullptr;
    QLabel* m_emptyLabel = nullptr;
    QWidget* m_tagPanel = nullptr;
    QTabBar* m_sections = nullptr;
    QComboBox* m_tagUpload = nullptr;
    QLineEdit* m_tagSearch = nullptr;
    QComboBox* m_tagMatches = nullptr;
    QLineEdit* m_tagTitle = nullptr;
    QComboBox* m_tagProminence = nullptr;
    QListWidget* m_tagProposals = nullptr;
    QLabel* m_tagStatus = nullptr;
    QString m_selectedFile;
    QHash<QString, TaskWidgets> m_tasks;
    bool m_canUpload = true;
};

#endif // UPLOADMODULEPAGE_H

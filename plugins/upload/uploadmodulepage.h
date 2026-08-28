#ifndef UPLOADMODULEPAGE_H
#define UPLOADMODULEPAGE_H

#include <QWidget>
#include <QHash>
#include <QMap>
#include <QSet>

class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QVBoxLayout;
class QNetworkAccessManager;
class QNetworkReply;
class QHttpMultiPart;

class UploadModulePage : public QWidget
{
    Q_OBJECT

public:
    explicit UploadModulePage(QWidget* parent = nullptr);

    void setCurrentUsername(const QString& username);
    void setAuthContext(const QString& authToken, const QString& userId);
    QString currentUsername() const;

signals:
    void backRequested();
    void uploadCompleted();

private slots:
    void chooseFile();
    void startUpload();
    void refreshQuotaText();
    void onBackClicked();
    void openFileFolder();

private:
    struct TaskWidgets
    {
        QWidget* card = nullptr;
        QLabel* title = nullptr;
        QLabel* detail = nullptr;
        QLabel* status = nullptr;
        QLabel* progress = nullptr;
        QWidget* progressBarOuter = nullptr;
        QWidget* progressBarInner = nullptr;
    };

    void addTask(const QString& filePath, const QString& title, const QString& detail, const QString& statusText);
    void updateTaskStatus(const QString& filePath, const QString& statusText);
    void updateTaskProgress(const QString& filePath, int percent);
    TaskWidgets createTaskCard();
    QString uploadUrl() const;
    bool quotaAllows(const QString& username, qint64 fileSize, QString* reason) const;
    int usedToday(const QString& username) const;
    void markUploadAccepted(const QString& username);
    QString quotaKey(const QString& username) const;
    QString todayKey() const;
    QString defaultUsername() const;

private:
    QLabel* m_quotaLabel;
    QLabel* m_directoryLabel;
    QLineEdit* m_usernameEdit;
    QLineEdit* m_fileEdit;
    QPushButton* m_chooseButton;
    QPushButton* m_uploadButton;
    QPushButton* m_backButton;
    QPushButton* m_openFolderButton;
    QWidget* m_tasksContainer;
    QVBoxLayout* m_tasksLayout;
    QNetworkAccessManager* m_networkManager;
    QString m_selectedFile;
    QString m_downloadFolder;
    QString m_currentUsername;
    QString m_authToken;
    QString m_userId;
    QMap<QString, TaskWidgets> m_tasks;
    QHash<QNetworkReply*, QString> m_activeUploads;
    QSet<QNetworkReply*> m_sessionCanceledReplies;
};

#endif // UPLOADMODULEPAGE_H

#ifndef MAILBOXMODULEPAGE_H
#define MAILBOXMODULEPAGE_H

#include <QWidget>
#include <QSqlDatabase>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QString>

class QLabel;
class QListWidget;
class QLineEdit;
class QTextEdit;
class QComboBox;
class QPushButton;
class QListWidgetItem;

class MailboxModulePage : public QWidget
{
    Q_OBJECT

public:
    explicit MailboxModulePage(QWidget* parent = nullptr);
    ~MailboxModulePage() override;
    void setServerContext(const QString& serverBaseUrl,
                          const QString& authToken,
                          const QString& userId = QString(),
                          const QString& username = QString());
    void refreshInbox();

signals:
    void backRequested();

private:
    void pullInboxFromServer();

private slots:
    void simulateReceive();
    void showDetails(QListWidgetItem* item);
    void markRead();
    void deleteSelected();
    void onBackClicked();

private:
    bool openDatabase();
    bool initSchema();
    bool ensureLegacyColumns();
    QString databasePath() const;
    QString categoryName(const QString& category) const;
    QString clientId() const;
    void reloadFromDatabase();
    void upsertMessage(const QJsonObject& item);

private:
    QString m_connectionName;
    QSqlDatabase m_db;
    QNetworkAccessManager* m_networkManager;
    QString m_mediaBaseUrl;
    QString m_authToken;
    QString m_userId;
    QString m_username;
    quint64 m_contextRevision = 0;
    QLabel* m_summaryLabel;
    QLabel* m_detailTitle;
    QLabel* m_detailMeta;
    QTextEdit* m_detailBody;
    QListWidget* m_inboxList;
    QLineEdit* m_senderEdit;
    QLineEdit* m_subjectEdit;
    QTextEdit* m_bodyEdit;
    QComboBox* m_categoryCombo;
    QPushButton* m_receiveButton;
    QPushButton* m_refreshButton;
    QPushButton* m_markReadButton;
    QPushButton* m_deleteButton;
    QPushButton* m_backButton;
    QString m_selectedMessageId;
};

#endif // MAILBOXMODULEPAGE_H

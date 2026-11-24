#ifndef MAILBOXMODULEPAGE_H
#define MAILBOXMODULEPAGE_H

#include "interface/AccountSyncTypes.h"

#include <QList>
#include <QWidget>

class QLabel;
class QComboBox;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QTextEdit;

struct MailboxPageSnapshot
{
    QList<SyncedInboxMessage> messages;
    QList<SyncedInboxMessage> archivedMessages;
    QString accountId;
    QString accountName;
    QString errorMessage;
    QString sessionError;
    QString actionError;
    int pendingCount = 0;
    bool synchronizing = false;
    bool signedIn = true;
    bool authenticating = false;
    bool sessionNeedsAttention = false;
};

class MailboxModulePage final : public QWidget
{
    Q_OBJECT

public:
    explicit MailboxModulePage(QWidget* parent = nullptr);

    void render(const QList<SyncedInboxMessage>& messages,
                bool synchronizing = false,
                const QString& errorMessage = QString());
    void render(const MailboxPageSnapshot& snapshot);
    int messageCount() const;
    QString categoryText(const QString& messageId) const;
    bool selectMessage(const QString& messageId);

signals:
    void refreshRequested();
    void markReadRequested(const QString& messageId);
    void archiveRequested(const QString& messageId);
    void restoreRequested(const QString& messageId);
    void deleteRequested(const QString& messageId);
    void markAllReadRequested();
    void loginRequested();
    void backRequested();

private:
    QString categoryName(const QString& category) const;
    void rebuildMessages();
    void showDetails(QListWidgetItem* item);
    void updateSelectionActions();

    QLabel* m_summaryLabel = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_emptyLabel = nullptr;
    QLabel* m_detailTitle = nullptr;
    QLabel* m_detailMeta = nullptr;
    QTextEdit* m_detailBody = nullptr;
    QListWidget* m_inboxList = nullptr;
    QPushButton* m_refreshButton = nullptr;
    QPushButton* m_markReadButton = nullptr;
    QPushButton* m_archiveButton = nullptr;
    QPushButton* m_restoreButton = nullptr;
    QPushButton* m_deleteButton = nullptr;
    QPushButton* m_markAllReadButton = nullptr;
    QPushButton* m_loginButton = nullptr;
    QComboBox* m_filter = nullptr;
    QLineEdit* m_search = nullptr;
    QString m_selectedMessageId;
    QString m_renderedBody;
    MailboxPageSnapshot m_snapshot;
    QList<SyncedInboxMessage> m_messages;
};

#endif // MAILBOXMODULEPAGE_H

#ifndef MAILBOXMODULEPAGE_H
#define MAILBOXMODULEPAGE_H

#include "interface/AccountSyncTypes.h"

#include <QList>
#include <QWidget>

class QLabel;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QTextEdit;

class MailboxModulePage final : public QWidget
{
    Q_OBJECT

public:
    explicit MailboxModulePage(QWidget* parent = nullptr);

    void render(const QList<SyncedInboxMessage>& messages,
                bool synchronizing = false,
                const QString& errorMessage = QString());
    int messageCount() const;
    QString categoryText(const QString& messageId) const;
    bool selectMessage(const QString& messageId);

signals:
    void refreshRequested();
    void markReadRequested(const QString& messageId);
    void archiveRequested(const QString& messageId);
    void backRequested();

private:
    QString categoryName(const QString& category) const;
    void showDetails(QListWidgetItem* item);
    void updateSelectionActions();

    QLabel* m_summaryLabel = nullptr;
    QLabel* m_detailTitle = nullptr;
    QLabel* m_detailMeta = nullptr;
    QTextEdit* m_detailBody = nullptr;
    QListWidget* m_inboxList = nullptr;
    QPushButton* m_refreshButton = nullptr;
    QPushButton* m_markReadButton = nullptr;
    QPushButton* m_archiveButton = nullptr;
    QString m_selectedMessageId;
    QList<SyncedInboxMessage> m_messages;
};

#endif // MAILBOXMODULEPAGE_H

#include "mailboxmodulepage.h"

#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTextEdit>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
constexpr int MessageIdRole = Qt::UserRole;
constexpr int CategoryRole = Qt::UserRole + 1;
}

MailboxModulePage::MailboxModulePage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("mailboxModulePage"));
    setProperty("modulePage", true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 24, 24, 24);
    root->setSpacing(16);

    auto* header = new QHBoxLayout;
    auto* heading = new QVBoxLayout;
    auto* title = new QLabel(tr("站内信"), this);
    title->setObjectName(QStringLiteral("mailboxTitle"));
    m_summaryLabel = new QLabel(tr("消息由账户同步服务统一管理"), this);
    m_summaryLabel->setObjectName(QStringLiteral("mailboxSummary"));
    heading->addWidget(title);
    heading->addWidget(m_summaryLabel);
    header->addLayout(heading, 1);

    m_refreshButton = new QPushButton(tr("刷新"), this);
    m_refreshButton->setObjectName(QStringLiteral("mailboxRefreshButton"));
    m_markReadButton = new QPushButton(tr("标记已读"), this);
    m_markReadButton->setObjectName(QStringLiteral("mailboxMarkReadButton"));
    m_archiveButton = new QPushButton(tr("归档"), this);
    m_archiveButton->setObjectName(QStringLiteral("mailboxArchiveButton"));
    auto* back = new QPushButton(tr("返回"), this);
    back->setObjectName(QStringLiteral("mailboxBackButton"));
    header->addWidget(m_refreshButton);
    header->addWidget(m_markReadButton);
    header->addWidget(m_archiveButton);
    header->addWidget(back);
    root->addLayout(header);

    auto* body = new QHBoxLayout;
    body->setSpacing(16);
    auto* listCard = new QFrame(this);
    listCard->setObjectName(QStringLiteral("mailboxListCard"));
    auto* listLayout = new QVBoxLayout(listCard);
    listLayout->addWidget(new QLabel(tr("收件箱"), listCard));
    m_inboxList = new QListWidget(listCard);
    m_inboxList->setObjectName(QStringLiteral("mailboxMessageList"));
    listLayout->addWidget(m_inboxList, 1);

    auto* detailCard = new QFrame(this);
    detailCard->setObjectName(QStringLiteral("mailboxDetailCard"));
    auto* detailLayout = new QVBoxLayout(detailCard);
    m_detailTitle = new QLabel(tr("请选择一条消息"), detailCard);
    m_detailTitle->setObjectName(QStringLiteral("mailboxDetailTitle"));
    m_detailTitle->setWordWrap(true);
    m_detailMeta = new QLabel(detailCard);
    m_detailMeta->setObjectName(QStringLiteral("mailboxDetailMeta"));
    m_detailMeta->setWordWrap(true);
    m_detailBody = new QTextEdit(detailCard);
    m_detailBody->setObjectName(QStringLiteral("mailboxDetailBody"));
    m_detailBody->setReadOnly(true);
    detailLayout->addWidget(m_detailTitle);
    detailLayout->addWidget(m_detailMeta);
    detailLayout->addWidget(m_detailBody, 1);
    body->addWidget(listCard, 2);
    body->addWidget(detailCard, 3);
    root->addLayout(body, 1);

    connect(m_refreshButton, &QPushButton::clicked,
            this, &MailboxModulePage::refreshRequested);
    connect(m_markReadButton, &QPushButton::clicked, this, [this]() {
        if (!m_selectedMessageId.isEmpty()) emit markReadRequested(m_selectedMessageId);
    });
    connect(m_archiveButton, &QPushButton::clicked, this, [this]() {
        if (!m_selectedMessageId.isEmpty()) emit archiveRequested(m_selectedMessageId);
    });
    connect(back, &QPushButton::clicked, this, &MailboxModulePage::backRequested);
    connect(m_inboxList, &QListWidget::itemSelectionChanged, this, [this]() {
        showDetails(m_inboxList->currentItem());
    });
    updateSelectionActions();
}

void MailboxModulePage::render(const QList<SyncedInboxMessage>& messages,
                               bool synchronizing,
                               const QString& errorMessage)
{
    const QString previousSelection = m_selectedMessageId;
    m_messages = messages;
    m_inboxList->clear();
    for (const SyncedInboxMessage& message : m_messages)
    {
        auto* item = new QListWidgetItem(m_inboxList);
        item->setData(MessageIdRole, message.messageId);
        item->setData(CategoryRole, categoryName(message.category));
        item->setText(QStringLiteral("%1  %2\n%3")
                          .arg(message.read ? tr("已读") : tr("未读"),
                               categoryName(message.category), message.title));
        if (!message.read)
        {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
    }

    if (!errorMessage.isEmpty())
        m_summaryLabel->setText(tr("同步失败：%1").arg(errorMessage));
    else if (synchronizing)
        m_summaryLabel->setText(tr("正在同步，共 %1 条消息").arg(messages.size()));
    else
    {
        const auto unread = std::count_if(messages.cbegin(), messages.cend(),
            [](const SyncedInboxMessage& item) { return !item.read; });
        m_summaryLabel->setText(tr("共 %1 条消息，%2 条未读")
                                    .arg(messages.size()).arg(unread));
    }
    m_refreshButton->setEnabled(!synchronizing);

    if (!selectMessage(previousSelection) && m_inboxList->count() > 0)
        m_inboxList->setCurrentRow(0);
    else if (m_inboxList->count() == 0)
    {
        m_selectedMessageId.clear();
        m_detailTitle->setText(tr("暂无站内信"));
        m_detailMeta->clear();
        m_detailBody->clear();
        updateSelectionActions();
    }
}

int MailboxModulePage::messageCount() const
{
    return m_inboxList->count();
}

QString MailboxModulePage::categoryText(const QString& messageId) const
{
    for (int row = 0; row < m_inboxList->count(); ++row)
    {
        const QListWidgetItem* item = m_inboxList->item(row);
        if (item->data(MessageIdRole).toString() == messageId)
            return item->data(CategoryRole).toString();
    }
    return {};
}

bool MailboxModulePage::selectMessage(const QString& messageId)
{
    if (messageId.isEmpty()) return false;
    for (int row = 0; row < m_inboxList->count(); ++row)
    {
        if (m_inboxList->item(row)->data(MessageIdRole).toString() == messageId)
        {
            m_inboxList->setCurrentRow(row);
            return true;
        }
    }
    return false;
}

QString MailboxModulePage::categoryName(const QString& category) const
{
    if (category == QStringLiteral("upload_received")) return tr("上传已接收");
    if (category == QStringLiteral("upload_approved")) return tr("上传已通过");
    if (category == QStringLiteral("upload_rejected")) return tr("上传未通过");
    if (category == QStringLiteral("upload_failed")) return tr("上传失败");
    if (category == QStringLiteral("welcome")) return tr("欢迎消息");
    if (category == QStringLiteral("broadcast")) return tr("广播消息");
    return tr("系统通知");
}

void MailboxModulePage::showDetails(QListWidgetItem* item)
{
    m_selectedMessageId = item ? item->data(MessageIdRole).toString() : QString();
    for (const SyncedInboxMessage& message : m_messages)
    {
        if (message.messageId != m_selectedMessageId) continue;
        m_detailTitle->setText(message.title);
        m_detailMeta->setText(tr("%1 · %2 · %3")
                                  .arg(categoryName(message.category),
                                       message.sender.isEmpty() ? tr("系统") : message.sender,
                                       message.receivedAt));
        m_detailBody->setPlainText(message.body);
        break;
    }
    updateSelectionActions();
}

void MailboxModulePage::updateSelectionActions()
{
    const bool selected = !m_selectedMessageId.isEmpty();
    m_markReadButton->setEnabled(selected);
    m_archiveButton->setEnabled(selected);
}

#include "widgets/pageinsets.h"
#include "mailboxmodulepage.h"

#include <QComboBox>
#include <QDateTime>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QApplication>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QSplitter>
#include "widgets/pagetransitioncontroller.h"

#include <algorithm>

namespace
{
constexpr int MessageIdRole = Qt::UserRole;
constexpr int CategoryRole = Qt::UserRole + 1;
enum MessageFilter { Inbox, Unread, Archived };

class MessagePreviewDelegate final : public QStyledItemDelegate
{
public:
    explicit MessagePreviewDelegate(QObject* parent) : QStyledItemDelegate(parent) {}
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override
    {
        return QSize(0, qMax(72, option.fontMetrics.height() * 2 + 28));
    }
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem item(option);
        initStyleOption(&item, index);
        // The styled option may replace newlines with Unicode separators;
        // split the model's original preview text before laying out each line.
        const QString text = index.data(Qt::DisplayRole).toString();
        const qsizetype separator = text.indexOf('\n');
        const QString meta = separator >= 0 ? text.left(separator) : QString{};
        const QString title = separator >= 0 ? text.mid(separator + 1) : text;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (item.state.testFlag(QStyle::State_Selected) || item.state.testFlag(QStyle::State_MouseOver)) {
            QColor fill = item.palette.color(QPalette::Highlight);
            fill.setAlpha(item.state.testFlag(QStyle::State_Selected) ? 30 : 16);
            painter->setPen(Qt::NoPen);
            painter->setBrush(fill);
            painter->drawRoundedRect(item.rect.adjusted(2, 2, -2, -2), 7, 7);
        }
        if (item.state.testFlag(QStyle::State_HasFocus)) {
            painter->setPen(QPen(item.palette.color(QPalette::Highlight), 1, Qt::DashLine));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(item.rect.adjusted(3, 3, -3, -3), 7, 7);
        }
        const QRect area = item.rect.adjusted(12, 10, -12, -10);
        QFont metaFont = item.font; metaFont.setBold(false); metaFont.setPointSize(9);
        painter->setFont(metaFont);
        painter->setPen(item.palette.color(QPalette::PlaceholderText));
        painter->drawText(area, Qt::AlignTop | Qt::AlignLeft,
            QFontMetrics(metaFont).elidedText(meta, Qt::ElideRight, area.width()));
        painter->setFont(item.font);
        painter->setPen(item.palette.color(QPalette::Text));
        painter->drawText(area, Qt::AlignBottom | Qt::AlignLeft,
            QFontMetrics(item.font).elidedText(title, Qt::ElideRight, area.width()));
        painter->restore();
    }
};
}

MailboxModulePage::MailboxModulePage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("mailboxModulePage"));
    setProperty("modulePage", true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 24, 24, 24);
    PageInsets::apply(this);
    root->setSpacing(16);

    auto* header = new QHBoxLayout;
    auto* heading = new QVBoxLayout;
    auto* title = new QLabel(tr("站内信"), this);
    title->setObjectName(QStringLiteral("mailboxTitle"));
    title->setProperty("textRole", QStringLiteral("title"));
    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("mailboxSummary"));
    m_summaryLabel->setTextFormat(Qt::PlainText);
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setProperty("textRole", QStringLiteral("secondary"));
    heading->addWidget(title);
    heading->addWidget(m_summaryLabel);
    header->addLayout(heading, 1);

    m_refreshButton = new QPushButton(tr("刷新"), this);
    m_refreshButton->setObjectName(QStringLiteral("mailboxRefreshButton"));
    m_loginButton = new QPushButton(tr("前往登录"), this);
    m_loginButton->setObjectName(QStringLiteral("mailboxLoginButton"));
    auto* back = new QPushButton(tr("返回"), this);
    back->setObjectName(QStringLiteral("mailboxBackButton"));
    header->addWidget(m_loginButton);
    header->addWidget(m_refreshButton);
    header->addWidget(back);
    root->addLayout(header);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("mailboxStatus"));
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setProperty("textRole", QStringLiteral("secondary"));
    root->addWidget(m_statusLabel);

    auto* filters = new QHBoxLayout;
    m_filter = new QComboBox(this);
    m_filter->setObjectName(QStringLiteral("mailboxFilter"));
    m_filter->setAccessibleName(tr("消息范围"));
    m_filter->addItem(tr("收件箱"), Inbox);
    m_filter->addItem(tr("未读"), Unread);
    m_filter->addItem(tr("已归档"), Archived);
    m_search = new QLineEdit(this);
    m_search->setObjectName(QStringLiteral("mailboxSearch"));
    m_search->setPlaceholderText(tr("搜索标题、正文或发件人"));
    m_search->setAccessibleName(tr("搜索站内信"));
    m_search->setClearButtonEnabled(true);
    filters->addWidget(m_filter);
    filters->addWidget(m_search, 1);
    root->addLayout(filters);

    auto* actions = new QHBoxLayout;
    m_markReadButton = new QPushButton(tr("标记已读"), this);
    m_markReadButton->setObjectName(QStringLiteral("mailboxMarkReadButton"));
    m_markAllReadButton = new QPushButton(tr("全部已读"), this);
    m_markAllReadButton->setObjectName(QStringLiteral("mailboxMarkAllReadButton"));
    m_markAllReadButton->setToolTip(tr("将整个收件箱标记为已读，不受搜索条件影响"));
    m_archiveButton = new QPushButton(tr("归档"), this);
    m_archiveButton->setObjectName(QStringLiteral("mailboxArchiveButton"));
    m_restoreButton = new QPushButton(tr("移回收件箱"), this);
    m_restoreButton->setObjectName(QStringLiteral("mailboxRestoreButton"));
    m_deleteButton = new QPushButton(tr("删除"), this);
    m_deleteButton->setObjectName(QStringLiteral("mailboxDeleteButton"));
    m_deleteButton->setToolTip(tr("删除所选消息"));
    actions->addWidget(m_markReadButton);
    actions->addWidget(m_markAllReadButton);
    actions->addStretch();
    actions->addWidget(m_archiveButton);
    actions->addWidget(m_restoreButton);
    actions->addWidget(m_deleteButton);
    root->addLayout(actions);

    auto* body = new QSplitter(Qt::Horizontal, this);
    body->setObjectName(QStringLiteral("mailboxReadingSplit"));
    body->setChildrenCollapsible(false);
    body->setHandleWidth(12);
    auto* listCard = new QFrame(this);
    listCard->setObjectName(QStringLiteral("mailboxListCard"));
    auto* listLayout = new QVBoxLayout(listCard);
    listLayout->setContentsMargins(0, 0, 0, 0);
    m_emptyLabel = new QLabel(listCard);
    m_emptyLabel->setObjectName(QStringLiteral("mailboxEmptyState"));
    m_emptyLabel->setTextFormat(Qt::PlainText);
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    listLayout->addWidget(m_emptyLabel);
    m_inboxList = new QListWidget(listCard);
    m_inboxList->setObjectName(QStringLiteral("mailboxMessageList"));
    m_inboxList->setAccessibleName(tr("站内信列表"));
    m_inboxList->setItemDelegate(new MessagePreviewDelegate(m_inboxList));
    m_inboxList->setUniformItemSizes(true);
    m_inboxList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    listLayout->addWidget(m_inboxList, 1);

    auto* detailCard = new QFrame(this);
    detailCard->setObjectName(QStringLiteral("mailboxDetailCard"));
    auto* detailLayout = new QVBoxLayout(detailCard);
    m_detailTitle = new QLabel(tr("请选择一条消息"), detailCard);
    m_detailTitle->setObjectName(QStringLiteral("mailboxDetailTitle"));
    m_detailTitle->setTextFormat(Qt::PlainText);
    m_detailTitle->setWordWrap(true);
    m_detailTitle->setProperty("textRole", QStringLiteral("subtitle"));
    m_detailMeta = new QLabel(detailCard);
    m_detailMeta->setObjectName(QStringLiteral("mailboxDetailMeta"));
    m_detailMeta->setTextFormat(Qt::PlainText);
    m_detailMeta->setWordWrap(true);
    m_detailMeta->setProperty("textRole", QStringLiteral("secondary"));
    m_detailBody = new QTextEdit(detailCard);
    m_detailBody->setObjectName(QStringLiteral("mailboxDetailBody"));
    m_detailBody->setReadOnly(true);
    detailLayout->addWidget(m_detailTitle);
    detailLayout->addWidget(m_detailMeta);
    detailLayout->addWidget(m_detailBody, 1);
    listCard->setMinimumWidth(180);
    detailCard->setMinimumWidth(250);
    body->addWidget(listCard);
    body->addWidget(detailCard);
    body->setStretchFactor(0, 2);
    body->setStretchFactor(1, 3);
    body->setSizes({280, 440});
    detailLayout->setContentsMargins(24, 24, 24, 24);
    detailLayout->setSpacing(10);
    root->addWidget(body, 1);
    PageTransitionController::watch(this);

    connect(m_refreshButton, &QPushButton::clicked,
            this, &MailboxModulePage::refreshRequested);
    connect(m_loginButton, &QPushButton::clicked,
            this, &MailboxModulePage::loginRequested);
    connect(m_markAllReadButton, &QPushButton::clicked,
            this, &MailboxModulePage::markAllReadRequested);
    connect(m_markReadButton, &QPushButton::clicked, this, [this]() {
        if (!m_selectedMessageId.isEmpty()) emit markReadRequested(m_selectedMessageId);
    });
    connect(m_archiveButton, &QPushButton::clicked, this, [this]() {
        if (!m_selectedMessageId.isEmpty()) emit archiveRequested(m_selectedMessageId);
    });
    connect(m_restoreButton, &QPushButton::clicked, this, [this]() {
        if (!m_selectedMessageId.isEmpty()) emit restoreRequested(m_selectedMessageId);
    });
    connect(m_deleteButton, &QPushButton::clicked, this, [this]() {
        if (!m_selectedMessageId.isEmpty()) emit deleteRequested(m_selectedMessageId);
    });
    connect(back, &QPushButton::clicked, this, &MailboxModulePage::backRequested);
    connect(m_inboxList, &QListWidget::itemSelectionChanged, this, [this]() {
        showDetails(m_inboxList->currentItem());
    });
    connect(m_filter, &QComboBox::currentIndexChanged,
            this, &MailboxModulePage::rebuildMessages);
    connect(m_search, &QLineEdit::textChanged,
            this, &MailboxModulePage::rebuildMessages);
    render(MailboxPageSnapshot{});
}

void MailboxModulePage::render(const QList<SyncedInboxMessage>& messages,
                               bool synchronizing,
                               const QString& errorMessage)
{
    MailboxPageSnapshot snapshot;
    snapshot.messages = messages;
    snapshot.synchronizing = synchronizing;
    snapshot.errorMessage = errorMessage;
    render(snapshot);
}

void MailboxModulePage::render(const MailboxPageSnapshot& snapshot)
{
    if (snapshot.accountId != m_snapshot.accountId
        || snapshot.signedIn != m_snapshot.signedIn)
    {
        m_selectedMessageId.clear();
        const QSignalBlocker filterBlocker(m_filter);
        const QSignalBlocker searchBlocker(m_search);
        m_filter->setCurrentIndex(Inbox);
        m_search->clear();
    }
    m_snapshot = snapshot;
    const auto unread = std::count_if(snapshot.messages.cbegin(), snapshot.messages.cend(),
        [](const SyncedInboxMessage& item) { return !item.read && !item.deleted && !item.archived; });
    if (!snapshot.signedIn)
        m_summaryLabel->setText(snapshot.authenticating
            ? tr("正在登录，完成后将自动加载站内信")
            : tr("登录账户后查看上传结果、系统通知与广播消息"));
    else
    {
        const QString name = snapshot.accountName.isEmpty() ? tr("当前账户") : snapshot.accountName;
        m_summaryLabel->setText(tr("%1 · 收件箱 %2 条 · 未读 %3 条 · 已归档 %4 条")
            .arg(name).arg(snapshot.messages.size()).arg(unread).arg(snapshot.archivedMessages.size()));
    }

    QStringList status;
    if (!snapshot.sessionError.isEmpty()) status.append(snapshot.sessionError);
    if (!snapshot.actionError.isEmpty()) status.append(tr("操作失败：%1").arg(snapshot.actionError));
    if (!snapshot.errorMessage.isEmpty()) status.append(tr("同步失败：%1").arg(snapshot.errorMessage));
    if (snapshot.signedIn && snapshot.synchronizing) status.append(tr("正在同步站内信…"));
    if (snapshot.signedIn && snapshot.pendingCount > 0)
        status.append(tr("%1 项账户更改等待同步；本机状态已保存").arg(snapshot.pendingCount));
    m_statusLabel->setText(status.join(QStringLiteral("\n")));
    m_statusLabel->setVisible(!status.isEmpty());
    m_refreshButton->setEnabled(snapshot.signedIn && !snapshot.synchronizing);
    m_refreshButton->setText(snapshot.synchronizing ? tr("同步中…") : tr("刷新"));
    m_loginButton->setVisible(!snapshot.signedIn || snapshot.sessionNeedsAttention);
    m_loginButton->setText(snapshot.sessionNeedsAttention ? tr("账户与重试") : tr("前往登录"));
    m_loginButton->setEnabled(!snapshot.authenticating);
    m_filter->setEnabled(snapshot.signedIn);
    m_search->setEnabled(snapshot.signedIn);
    rebuildMessages();
}

void MailboxModulePage::rebuildMessages()
{
    const QString previousSelection = m_selectedMessageId;
    const int previousRow = m_inboxList->currentRow();
    const int filter = m_filter->currentData().toInt();
    const QString keyword = m_search->text().trimmed();
    m_messages.clear();
    if (m_snapshot.signedIn)
    {
        const auto& source = filter == Archived ? m_snapshot.archivedMessages : m_snapshot.messages;
        for (const SyncedInboxMessage& message : source)
        {
            if (message.deleted || message.archived != (filter == Archived)
                || (filter == Unread && message.read)) continue;
            const QString searchable = message.title + QLatin1Char('\n') + message.body
                + QLatin1Char('\n') + message.sender + QLatin1Char('\n') + categoryName(message.category);
            if (!keyword.isEmpty() && !searchable.contains(keyword, Qt::CaseInsensitive)) continue;
            m_messages.append(message);
        }
    }
    {
        const QSignalBlocker selectionBlocker(m_inboxList);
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
        if (!selectMessage(previousSelection) && m_inboxList->count() > 0)
            m_inboxList->setCurrentRow(qBound(0, previousRow, m_inboxList->count() - 1));
    }
    if (!m_snapshot.signedIn) m_emptyLabel->setText(tr("尚未登录，请先前往音乐馆登录账户。"));
    else if (!keyword.isEmpty()) m_emptyLabel->setText(tr("没有匹配的消息，试试其他关键词。"));
    else if (filter == Archived) m_emptyLabel->setText(tr("暂无归档消息。归档的消息可随时移回收件箱。"));
    else if (filter == Unread) m_emptyLabel->setText(tr("没有未读消息。"));
    else m_emptyLabel->setText(tr("收件箱是空的。新通知将在同步后显示。"));
    m_emptyLabel->setVisible(m_messages.isEmpty());
    showDetails(m_inboxList->currentItem());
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
    const QString previous = m_selectedMessageId;
    m_selectedMessageId = item ? item->data(MessageIdRole).toString() : QString();
    QString title=tr("请选择一条消息");
    QString metadata;
    QString body;
    for (const SyncedInboxMessage& message : m_messages)
    {
        if (message.messageId != m_selectedMessageId) continue;
        title=message.title;
        QDateTime receivedAt = QDateTime::fromString(message.receivedAt, Qt::ISODateWithMs);
        if (!receivedAt.isValid()) receivedAt = QDateTime::fromString(message.receivedAt, Qt::ISODate);
        const QString dateText = receivedAt.isValid()
            ? QLocale().toString(receivedAt.toLocalTime(), QLocale::ShortFormat) : message.receivedAt;
        metadata=tr("%1 · %2 · %3 · %4")
                                  .arg(categoryName(message.category),
                                       message.sender.isEmpty() ? tr("系统") : message.sender,
                                       dateText, message.read ? tr("已读") : tr("未读"));
        body=message.body;
        break;
    }
    m_detailTitle->setText(title);
    m_detailMeta->setText(metadata);
    if (previous!=m_selectedMessageId || body!=m_renderedBody) {
        m_detailBody->setPlainText(body);
        m_renderedBody=body;
    }
    updateSelectionActions();
    if (previous != m_selectedMessageId && !m_selectedMessageId.isEmpty() && isVisible())
        PageTransitionController::install(m_detailBody->parentWidget())->reveal();
}

void MailboxModulePage::updateSelectionActions()
{
    const auto selected = std::find_if(m_messages.cbegin(), m_messages.cend(),
        [this](const SyncedInboxMessage& message) { return message.messageId == m_selectedMessageId; });
    const bool hasSelection = m_snapshot.signedIn && selected != m_messages.cend();
    const bool archived = m_filter->currentData().toInt() == Archived;
    m_markReadButton->setEnabled(hasSelection && !selected->read);
    m_archiveButton->setVisible(!archived);
    m_archiveButton->setEnabled(hasSelection && !archived);
    m_restoreButton->setVisible(archived);
    m_restoreButton->setEnabled(hasSelection && archived);
    m_deleteButton->setEnabled(hasSelection);
    m_markAllReadButton->setEnabled(m_snapshot.signedIn && !archived
        && std::any_of(m_snapshot.messages.cbegin(), m_snapshot.messages.cend(),
            [](const SyncedInboxMessage& message) { return !message.read && !message.deleted && !message.archived; }));
}

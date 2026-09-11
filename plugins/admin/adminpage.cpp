#include "adminpage.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStyle>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QUuid>

namespace
{
QString operationId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString fileSizeText(qint64 bytes)
{
    if (bytes < 1024) return QObject::tr("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QObject::tr("%1 KiB").arg(bytes / 1024.0, 0, 'f', 1);
    return QObject::tr("%1 MiB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}
}

AdminPage::AdminPage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("adminPage"));
    auto* layout = new QVBoxLayout(this);
    auto* title = new QLabel(tr("服务器管理"), this);
    title->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(title);

    auto* serverRow = new QHBoxLayout;
    m_serverId = new QLineEdit(this);
    m_serverId->setPlaceholderText(tr("已配对服务器 ID"));
    auto* statusButton = new QPushButton(tr("检查状态"), this);
    serverRow->addWidget(m_serverId, 1);
    serverRow->addWidget(statusButton);
    layout->addLayout(serverRow);
    m_status = new QLabel(tr("选择服务器后检查初始化状态"), this);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    m_bootstrapGroup = new QGroupBox(tr("创建唯一管理员"), this);
    auto* bootstrapForm = new QFormLayout(m_bootstrapGroup);
    m_code = new QLineEdit(m_bootstrapGroup);
    m_code->setMaxLength(128);
    m_username = new QLineEdit(m_bootstrapGroup);
    m_password = new QLineEdit(m_bootstrapGroup);
    m_password->setEchoMode(QLineEdit::Password);
    auto* initializeButton = new QPushButton(tr("初始化管理员"), m_bootstrapGroup);
    bootstrapForm->addRow(tr("一次性代码"), m_code);
    bootstrapForm->addRow(tr("用户名"), m_username);
    bootstrapForm->addRow(tr("密码"), m_password);
    bootstrapForm->addRow(initializeButton);
    layout->addWidget(m_bootstrapGroup);

    m_managementGroup = new QGroupBox(tr("管理控制台"), this);
    auto* management = new QVBoxLayout(m_managementGroup);

    m_uploadReviewGroup = new QGroupBox(tr("音乐上传审核"), m_managementGroup);
    m_uploadReviewGroup->setObjectName(QStringLiteral("adminUploadReviewGroup"));
    auto* uploadLayout = new QVBoxLayout(m_uploadReviewGroup);
    auto* uploadActions = new QHBoxLayout;
    m_uploadRefreshButton = new QPushButton(tr("刷新"), m_uploadReviewGroup);
    m_uploadPreviewButton = new QPushButton(tr("试听"), m_uploadReviewGroup);
    m_uploadApproveButton = new QPushButton(tr("通过"), m_uploadReviewGroup);
    m_uploadRejectButton = new QPushButton(tr("拒绝"), m_uploadReviewGroup);
    m_uploadRetryButton = new QPushButton(tr("重试"), m_uploadReviewGroup);
    m_uploadRefreshButton->setObjectName(QStringLiteral("adminUploadRefreshButton"));
    m_uploadPreviewButton->setObjectName(QStringLiteral("adminUploadPreviewButton"));
    m_uploadApproveButton->setObjectName(QStringLiteral("adminUploadApproveButton"));
    m_uploadRejectButton->setObjectName(QStringLiteral("adminUploadRejectButton"));
    m_uploadRetryButton->setObjectName(QStringLiteral("adminUploadRetryButton"));
    m_uploadRefreshButton->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
    m_uploadPreviewButton->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    m_uploadApproveButton->setIcon(style()->standardIcon(QStyle::SP_DialogApplyButton));
    m_uploadRejectButton->setIcon(style()->standardIcon(QStyle::SP_DialogCancelButton));
    m_uploadRetryButton->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
    uploadActions->addWidget(m_uploadRefreshButton);
    uploadActions->addWidget(m_uploadPreviewButton);
    uploadActions->addWidget(m_uploadApproveButton);
    uploadActions->addWidget(m_uploadRejectButton);
    uploadActions->addWidget(m_uploadRetryButton);
    uploadActions->addStretch();
    uploadLayout->addLayout(uploadActions);
    m_uploads = new QTableWidget(0, 7, m_uploadReviewGroup);
    m_uploads->setObjectName(QStringLiteral("adminUploadTable"));
    m_uploads->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_uploads->setSelectionMode(QAbstractItemView::SingleSelection);
    m_uploads->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_uploads->setHorizontalHeaderLabels({tr("上传者"), tr("文件"), tr("大小"),
                                          tr("提交时间"), tr("状态"), tr("标签"), tr("详情")});
    m_uploads->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_uploads->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_uploads->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    uploadLayout->addWidget(m_uploads);
    management->addWidget(m_uploadReviewGroup, 2);

    m_tagReviewGroup = new QGroupBox(tr("标签审核"), m_managementGroup);
    m_tagReviewGroup->setObjectName(QStringLiteral("adminTagReviewGroup"));
    auto* tagLayout = new QVBoxLayout(m_tagReviewGroup);
    auto* tagActions = new QHBoxLayout;
    m_tagRefreshButton = new QPushButton(tr("刷新"), m_tagReviewGroup);
    m_tagAcceptButton = new QPushButton(tr("接受"), m_tagReviewGroup);
    m_tagMergeButton = new QPushButton(tr("合并"), m_tagReviewGroup);
    m_tagRejectButton = new QPushButton(tr("拒绝"), m_tagReviewGroup);
    m_tagRefreshButton->setObjectName(QStringLiteral("adminTagRefreshButton"));
    m_tagAcceptButton->setObjectName(QStringLiteral("adminTagAcceptButton"));
    m_tagMergeButton->setObjectName(QStringLiteral("adminTagMergeButton"));
    m_tagRejectButton->setObjectName(QStringLiteral("adminTagRejectButton"));
    tagActions->addWidget(m_tagRefreshButton);
    tagActions->addWidget(m_tagAcceptButton);
    tagActions->addWidget(m_tagMergeButton);
    tagActions->addWidget(m_tagRejectButton);
    tagActions->addStretch();
    tagLayout->addLayout(tagActions);
    m_tagProposals = new QTableWidget(0, 4, m_tagReviewGroup);
    m_tagProposals->setObjectName(QStringLiteral("adminTagProposalTable"));
    m_tagProposals->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tagProposals->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tagProposals->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tagProposals->setHorizontalHeaderLabels(
        {tr("标签"), tr("级别"), tr("上传"), tr("提交者")});
    m_tagProposals->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    tagLayout->addWidget(m_tagProposals);
    management->addWidget(m_tagReviewGroup, 1);

    auto* actions = new QHBoxLayout;
    m_usersButton = new QPushButton(tr("刷新用户"), m_managementGroup);
    m_devicesButton = new QPushButton(tr("刷新设备"), m_managementGroup);
    m_revokeDeviceButton = new QPushButton(tr("撤销所选设备"), m_managementGroup);
    actions->addWidget(m_usersButton);
    actions->addWidget(m_devicesButton);
    actions->addWidget(m_revokeDeviceButton);
    actions->addStretch();
    management->addLayout(actions);
    m_users = new QTableWidget(0, 3, m_managementGroup);
    m_users->setHorizontalHeaderLabels({tr("用户"), tr("显示名称"), tr("角色")});
    m_users->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_devices = new QTableWidget(0, 3, m_managementGroup);
    m_devices->setHorizontalHeaderLabels({tr("设备"), tr("名称"), tr("最后在线")});
    m_devices->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    management->addWidget(m_users);
    management->addWidget(m_devices);
    layout->addWidget(m_managementGroup, 1);

    m_bootstrapGroup->hide();
    m_managementGroup->hide();
    m_uploadReviewGroup->hide();
    m_tagReviewGroup->hide();
    connect(statusButton, &QPushButton::clicked, this,
            [this]() { emit statusRequested(m_serverId->text().trimmed()); });
    connect(initializeButton, &QPushButton::clicked, this, [this]() {
        const QString password = m_password->text();
        m_password->clear();
        emit initializeOwnerRequested(m_serverId->text().trimmed(),
                                      m_code->text().trimmed(),
                                      m_username->text().trimmed(),
                                      password);
    });
    connect(m_usersButton, &QPushButton::clicked,
            this, &AdminPage::usersRequested);
    connect(m_devicesButton, &QPushButton::clicked,
            this, &AdminPage::devicesRequested);
    connect(m_revokeDeviceButton, &QPushButton::clicked, this, [this]() {
        const int row = m_devices->currentRow();
        if (row >= 0 && m_devices->item(row, 0))
            emit revokeDeviceRequested(m_devices->item(row, 0)->text());
    });
    connect(m_uploadRefreshButton, &QPushButton::clicked,
            this, &AdminPage::uploadsRequested);
    connect(m_uploadPreviewButton, &QPushButton::clicked, this, [this]() {
        const QString uploadId = selectedUploadId();
        if (!uploadId.isEmpty()) emit previewUploadRequested(uploadId);
    });
    connect(m_uploadApproveButton, &QPushButton::clicked, this, [this]() {
        const QString uploadId = selectedUploadId();
        if (!uploadId.isEmpty()) emit approveUploadRequested(uploadId, operationId());
    });
    connect(m_uploadRejectButton, &QPushButton::clicked, this, [this]() {
        bool accepted = false;
        const QString reason = QInputDialog::getMultiLineText(
            this, tr("拒绝上传"), tr("拒绝原因"), {}, &accepted).trimmed();
        if (accepted) requestRejectForCurrent(reason);
    });
    connect(m_uploadRetryButton, &QPushButton::clicked, this, [this]() {
        const QString uploadId = selectedUploadId();
        if (uploadId.isEmpty()) return;
        QString reason;
        if (selectedUploadState() == QStringLiteral("rejecting_failed"))
        {
            bool accepted = false;
            reason = QInputDialog::getMultiLineText(
                this, tr("重试拒绝"), tr("拒绝原因"), {}, &accepted).trimmed();
            if (!accepted || reason.isEmpty()) return;
        }
        emit retryUploadRequested(uploadId, operationId(), reason);
    });
    connect(m_uploads, &QTableWidget::itemSelectionChanged, this, [this]() {
        updateUploadActions(m_busy);
    });
    connect(m_tagRefreshButton, &QPushButton::clicked,
            this, &AdminPage::tagProposalsRequested);
    connect(m_tagAcceptButton, &QPushButton::clicked, this, [this]() {
        const QString id = selectedTagProposalId();
        if (id.isEmpty()) return;
        MusicTagReviewDecision decision;
        decision.kind = MusicTagReviewDecision::Kind::Accept;
        const int row = m_tagProposals->currentRow();
        decision.prominence = static_cast<MusicTagProminence>(
            m_tagProposals->item(row, 0)->data(Qt::UserRole + 1).toInt());
        emit tagReviewRequested(id, decision);
    });
    connect(m_tagMergeButton, &QPushButton::clicked, this, [this]() {
        const QString id = selectedTagProposalId();
        if (id.isEmpty()) return;
        bool accepted = false;
        const QString key = QInputDialog::getText(
            this, tr("合并标签"), tr("目标标签键"), QLineEdit::Normal, {}, &accepted).trimmed();
        if (!accepted || key.isEmpty()) return;
        MusicTagReviewDecision decision;
        decision.kind = MusicTagReviewDecision::Kind::Merge;
        decision.targetTagKey = key;
        const int row = m_tagProposals->currentRow();
        decision.prominence = static_cast<MusicTagProminence>(
            m_tagProposals->item(row, 0)->data(Qt::UserRole + 1).toInt());
        emit tagReviewRequested(id, decision);
    });
    connect(m_tagRejectButton, &QPushButton::clicked, this, [this]() {
        const QString id = selectedTagProposalId();
        if (id.isEmpty()) return;
        bool accepted = false;
        const QString reason = QInputDialog::getMultiLineText(
            this, tr("拒绝标签"), tr("拒绝原因"), {}, &accepted).trimmed();
        if (!accepted || reason.isEmpty()) return;
        MusicTagReviewDecision decision;
        decision.kind = MusicTagReviewDecision::Kind::Reject;
        decision.reason = reason;
        emit tagReviewRequested(id, decision);
    });
    connect(m_tagProposals, &QTableWidget::itemSelectionChanged, this, [this]() {
        const bool enabled = m_tagSnapshot.canModerate
            && m_serverTagCapabilityAvailable
            && !m_tagSnapshot.busy
            && !selectedTagProposalId().isEmpty();
        m_tagAcceptButton->setEnabled(enabled);
        m_tagMergeButton->setEnabled(enabled);
        m_tagRejectButton->setEnabled(enabled);
    });
}

void AdminPage::render(const ServerAdministrationSnapshot& snapshot)
{
    m_busy = snapshot.busy;
    if (m_serverId->text().isEmpty() && !snapshot.serverId.isEmpty())
        m_serverId->setText(snapshot.serverId);
    m_status->setText(!snapshot.errorMessage.isEmpty()
        ? snapshot.errorMessage
        : snapshot.statusMessage);
    m_bootstrapGroup->setVisible(snapshot.statusKnown && !snapshot.initialized);
    m_managementGroup->setVisible(snapshot.initialized && snapshot.authorized);
    m_uploadReviewAvailable = snapshot.initialized && snapshot.authorized
        && snapshot.capabilities.contains(QStringLiteral("upload-review"));
    m_uploadReviewGroup->setVisible(m_uploadReviewAvailable);
    m_usersButton->setEnabled(!snapshot.busy
        && snapshot.capabilities.contains(QStringLiteral("users")));
    m_devicesButton->setEnabled(!snapshot.busy
        && snapshot.capabilities.contains(QStringLiteral("devices")));
    m_revokeDeviceButton->setEnabled(!snapshot.busy
        && snapshot.capabilities.contains(QStringLiteral("device-revoke")));

    m_uploads->setRowCount(snapshot.uploads.size());
    for (int row = 0; row < snapshot.uploads.size(); ++row)
    {
        const ServerAdminUpload& upload = snapshot.uploads.at(row);
        auto* uploader = new QTableWidgetItem(upload.uploader);
        uploader->setData(Qt::UserRole, upload.uploadId);
        uploader->setData(Qt::UserRole + 1, upload.state);
        m_uploads->setItem(row, 0, uploader);
        m_uploads->setItem(row, 1, new QTableWidgetItem(upload.originalName));
        m_uploads->setItem(row, 2, new QTableWidgetItem(fileSizeText(upload.size)));
        m_uploads->setItem(row, 3, new QTableWidgetItem(upload.submittedAt));
        m_uploads->setItem(row, 4, new QTableWidgetItem(upload.state));
        m_uploads->setItem(row, 5, new QTableWidgetItem);
        m_uploads->setItem(row, 6, new QTableWidgetItem(upload.failureDetail));
    }
    refreshUploadTagSummaries();
    updateUploadActions(snapshot.busy);

    m_users->setRowCount(snapshot.users.size());
    for (int row = 0; row < snapshot.users.size(); ++row)
    {
        const ServerAdminUser& user = snapshot.users.at(row);
        m_users->setItem(row, 0, new QTableWidgetItem(user.username));
        m_users->setItem(row, 1, new QTableWidgetItem(user.displayName));
        m_users->setItem(row, 2, new QTableWidgetItem(user.roles.join(QStringLiteral(", "))));
    }
    m_devices->setRowCount(snapshot.devices.size());
    for (int row = 0; row < snapshot.devices.size(); ++row)
    {
        const ServerAdminDevice& device = snapshot.devices.at(row);
        m_devices->setItem(row, 0, new QTableWidgetItem(device.deviceId));
        m_devices->setItem(row, 1, new QTableWidgetItem(device.displayName));
        m_devices->setItem(row, 2, new QTableWidgetItem(device.lastSeen));
    }
}

void AdminPage::renderTags(const MusicTagServiceSnapshot& snapshot,
                           bool serverCapabilityAvailable)
{
    m_tagSnapshot = snapshot;
    m_serverTagCapabilityAvailable = serverCapabilityAvailable;
    const bool visible = snapshot.canModerate && serverCapabilityAvailable;
    m_tagReviewGroup->setVisible(visible);
    m_tagRefreshButton->setEnabled(visible && !snapshot.busy);
    m_tagProposals->setRowCount(snapshot.pendingProposals.size());
    for (int row = 0; row < snapshot.pendingProposals.size(); ++row)
    {
        const MusicTagProposalView& proposal = snapshot.pendingProposals.at(row);
        auto* title = new QTableWidgetItem(proposal.title);
        title->setData(Qt::UserRole, proposal.proposalId);
        title->setData(Qt::UserRole + 1, static_cast<int>(proposal.prominence));
        m_tagProposals->setItem(row, 0, title);
        m_tagProposals->setItem(row, 1, new QTableWidgetItem(
            proposal.prominence == MusicTagProminence::Primary ? tr("显著") : tr("隐藏")));
        m_tagProposals->setItem(row, 2, new QTableWidgetItem(proposal.uploadId));
        m_tagProposals->setItem(row, 3, new QTableWidgetItem(proposal.proposerAccountId));
    }
    const bool selected = !selectedTagProposalId().isEmpty();
    m_tagAcceptButton->setEnabled(visible && !snapshot.busy && selected);
    m_tagMergeButton->setEnabled(visible && !snapshot.busy && selected);
    m_tagRejectButton->setEnabled(visible && !snapshot.busy && selected);
    refreshUploadTagSummaries();
}

bool AdminPage::managementControlsVisible() const
{
    return !m_managementGroup->isHidden();
}

bool AdminPage::reviewControlsVisible() const
{
    return !m_uploadReviewGroup->isHidden();
}

bool AdminPage::tagReviewControlsVisible() const
{
    return !m_tagReviewGroup->isHidden();
}

bool AdminPage::requestRejectForCurrent(const QString& reason)
{
    const QString uploadId = selectedUploadId();
    const QString normalizedReason = reason.trimmed();
    if (uploadId.isEmpty() || normalizedReason.isEmpty()) return false;
    emit rejectUploadRequested(uploadId, operationId(), normalizedReason);
    return true;
}

QString AdminPage::selectedUploadId() const
{
    const int row = m_uploads->currentRow();
    const QTableWidgetItem* item = row >= 0 ? m_uploads->item(row, 0) : nullptr;
    return item ? item->data(Qt::UserRole).toString() : QString{};
}

QString AdminPage::selectedUploadState() const
{
    const int row = m_uploads->currentRow();
    const QTableWidgetItem* item = row >= 0 ? m_uploads->item(row, 0) : nullptr;
    return item ? item->data(Qt::UserRole + 1).toString() : QString{};
}

QString AdminPage::selectedTagProposalId() const
{
    const int row = m_tagProposals->currentRow();
    const QTableWidgetItem* item = row >= 0 ? m_tagProposals->item(row, 0) : nullptr;
    return item ? item->data(Qt::UserRole).toString() : QString{};
}

void AdminPage::refreshUploadTagSummaries()
{
    QHash<QString, int> counts;
    for (const MusicTagProposalView& proposal : m_tagSnapshot.pendingProposals)
        if (!proposal.uploadId.isEmpty()) ++counts[proposal.uploadId];
    for (int row = 0; row < m_uploads->rowCount(); ++row)
    {
        const QTableWidgetItem* identity = m_uploads->item(row, 0);
        QTableWidgetItem* summary = m_uploads->item(row, 5);
        if (!identity || !summary) continue;
        const int count = counts.value(identity->data(Qt::UserRole).toString());
        summary->setText(count > 0 ? tr("待审 %1").arg(count) : tr("无"));
    }
}

void AdminPage::updateUploadActions(bool busy)
{
    const QString state = selectedUploadState();
    const bool selected = !selectedUploadId().isEmpty();
    const bool pending = state == QStringLiteral("pending_review");
    const bool retryable = state == QStringLiteral("publishing_failed")
        || state == QStringLiteral("rejecting_failed");
    m_uploadRefreshButton->setEnabled(m_uploadReviewAvailable && !busy);
    m_uploadPreviewButton->setEnabled(m_uploadReviewAvailable && !busy && selected);
    m_uploadApproveButton->setEnabled(m_uploadReviewAvailable && !busy && selected && pending);
    m_uploadRejectButton->setEnabled(m_uploadReviewAvailable && !busy && selected && pending);
    m_uploadRetryButton->setEnabled(m_uploadReviewAvailable && !busy && selected && retryable);
}

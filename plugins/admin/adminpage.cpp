#include "widgets/pageinsets.h"
#include "widgets/catalogscene.h"
#include "widgets/elidedlabel.h"
#include "adminpage.h"
#include "widgets/pagetransitioncontroller.h"

#include <QFormLayout>
#include <QDateTime>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include "widgets/musicfeedback.h"
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QUuid>
#include <QGridLayout>
#include <QScrollArea>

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

QString displayTime(const QString& value)
{
    const auto time = QDateTime::fromString(value, Qt::ISODate);
    return time.isValid() ? time.toLocalTime().toString(QStringLiteral("MM-dd HH:mm")) : value;
}

QString uploadStateText(const QString& state)
{
    if (state == "pending_review") return QObject::tr("待审核");
    if (state == "processing") return QObject::tr("处理中");
    if (state == "approved") return QObject::tr("已通过");
    if (state == "published") return QObject::tr("已入库");
    if (state == "rejected") return QObject::tr("已拒绝");
    if (state == "failed") return QObject::tr("处理失败");
    if (state == "publishing_failed") return QObject::tr("入库失败");
    if (state == "rejecting_failed") return QObject::tr("拒绝失败");
    return state;
}

const QTableWidgetItem* selectedRecord(const QTableWidget* table)
{
    const auto* item = table->item(table->currentRow(),0);
    return item && item->isSelected() ? item : nullptr;
}

QString selectedId(const QTableWidget* table)
{
    const auto* item = selectedRecord(table);
    return item ? item->data(Qt::UserRole).toString() : QString{};
}

// Never let a selection move to an unrelated record when a server refresh
// reorders the list or removes the previously selected row.
void restoreSelection(QTableWidget* table, const QString& id)
{
    if (!id.isEmpty()) {
        for (int row=0; row<table->rowCount(); ++row) {
            const auto* item = table->item(row,0);
            if (item && item->data(Qt::UserRole).toString()==id) {
                table->setCurrentCell(row,qMax(0,table->currentColumn()),
                    QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                return;
            }
        }
    }
    table->clearSelection();
    table->setCurrentIndex({});
}
}

AdminPage::AdminPage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("adminPage"));
    setProperty("pluginPage", true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(12);
    PageInsets::apply(this);
    auto* header = new QWidget(this);
    m_scene = new CatalogScene(CatalogScene::Kind::Mixer,header);
    auto* title = new QLabel(tr("服务器管理"),header);
    title->setObjectName(QStringLiteral("pageTitle"));
    title->setProperty("textRole", QStringLiteral("title"));
    m_serverId = new ElidedLabel(header);
    m_serverId->setObjectName(QStringLiteral("adminServerIdentity"));
    auto* statusButton = new QPushButton(tr("刷新状态"),header);
    statusButton->setObjectName(QStringLiteral("adminStatusButton"));
    statusButton->setProperty("primary",true);
    m_scene->layoutCompact(title,m_serverId,statusButton);
    layout->addWidget(header);
    m_status = new QLabel(this);
    m_status->setProperty("textRole", QStringLiteral("secondary"));
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    m_signInHint = new QWidget(this);
    auto* hintLayout = new QVBoxLayout(m_signInHint);
    hintLayout->setSpacing(10);
    auto* hint = new QLabel(tr("需要管理员权限"),m_signInHint);
    hint->setProperty("textRole",QStringLiteral("sectionTitle"));
    auto* detail = new QLabel(tr("在局域网音乐中连接服务器，再到音乐馆登录管理员账户。"),m_signInHint);
    detail->setProperty("textRole",QStringLiteral("secondary"));
    detail->setWordWrap(true);
    detail->setAlignment(Qt::AlignCenter);
    hintLayout->addStretch();
    hintLayout->addWidget(hint,0,Qt::AlignHCenter);
    hintLayout->addWidget(detail);
    hintLayout->addStretch();
    layout->addWidget(m_signInHint,1);
    m_managementGroup = new QGroupBox(this);
    m_managementGroup->setObjectName(QStringLiteral("adminManagementGroup"));
    auto* management = new QVBoxLayout(m_managementGroup);
    management->setContentsMargins(0, 0, 0, 0);
    m_managementTabs = new QTabWidget(m_managementGroup);
    m_managementTabs->setObjectName(QStringLiteral("adminManagementTabs"));
    management->addWidget(m_managementTabs, 1);

    m_uploadReviewGroup = new QGroupBox(m_managementGroup);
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
    m_uploadApproveButton->setProperty("primary",true);
    uploadActions->addWidget(m_uploadRefreshButton);
    uploadActions->addWidget(m_uploadPreviewButton);
    uploadActions->addStretch();
    uploadActions->addWidget(m_uploadRetryButton);
    uploadActions->addWidget(m_uploadRejectButton);
    uploadActions->addWidget(m_uploadApproveButton);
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
    m_managementTabs->addTab(m_uploadReviewGroup, tr("音乐审核"));

    m_tagReviewGroup = new QGroupBox(m_managementGroup);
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
    m_managementTabs->addTab(m_tagReviewGroup, tr("标签审核"));
    auto* accountsPage = new QWidget(m_managementTabs);
    auto* accountsLayout = new QVBoxLayout(accountsPage);
    accountsLayout->setSpacing(10);
    auto* accountsScroll = new QScrollArea(m_managementTabs);
    accountsScroll->setObjectName(QStringLiteral("adminAccountsScroll"));
    accountsScroll->setFrameShape(QFrame::NoFrame);
    accountsScroll->setWidgetResizable(true);
    accountsScroll->setWidget(accountsPage);
    m_managementTabs->addTab(accountsScroll, tr("用户与设备"));

    auto* actions = new QHBoxLayout;
    m_usersButton = new QPushButton(tr("刷新用户"), m_managementGroup);
    m_devicesButton = new QPushButton(tr("刷新设备"), m_managementGroup);
    m_revokeDeviceButton = new QPushButton(tr("撤销所选设备"), m_managementGroup);
    m_revokeDeviceButton->setObjectName(QStringLiteral("adminRevokeDevice"));
    m_revokeDeviceButton->setEnabled(false);
    auto* createToggle = new QPushButton(tr("新建用户"), accountsPage);
    createToggle->setObjectName(QStringLiteral("adminToggleCreateUser"));
    createToggle->setCheckable(true);
    actions->addWidget(m_usersButton);
    actions->addWidget(m_devicesButton);
    actions->addWidget(m_revokeDeviceButton);
    actions->addStretch();
    actions->addWidget(createToggle);
    accountsLayout->addLayout(actions);
    auto* createUserArea = new QWidget(accountsPage);
    createUserArea->setObjectName(QStringLiteral("adminCreateUserForm"));
    auto* createUserRow = new QGridLayout(createUserArea);
    createUserRow->setContentsMargins(0, 8, 0, 8);
    createUserRow->setHorizontalSpacing(12);
    createUserRow->setVerticalSpacing(6);
    m_newUsername = new QLineEdit(m_managementGroup);
    m_newDisplayName = new QLineEdit(m_managementGroup);
    m_newPassword = new QLineEdit(m_managementGroup);
    m_createUserButton = new QPushButton(tr("创建普通用户"), m_managementGroup);
    m_newUsername->setObjectName(QStringLiteral("adminNewUsername"));
    m_newDisplayName->setObjectName(QStringLiteral("adminNewDisplayName"));
    m_newPassword->setObjectName(QStringLiteral("adminNewPassword"));
    m_createUserButton->setObjectName(QStringLiteral("adminCreateUserButton"));
    m_newUsername->setMaxLength(128);
    m_newDisplayName->setMaxLength(128);
    m_newPassword->setMaxLength(1024);
    m_newUsername->setPlaceholderText(tr("用户名（至少 3 个字符）"));
    m_newDisplayName->setPlaceholderText(tr("显示名称"));
    m_newPassword->setPlaceholderText(tr("密码（至少 10 个字符）"));
    m_newPassword->setEchoMode(QLineEdit::Password);
    const QStringList fieldNames = {tr("用户名"), tr("显示名称"), tr("登录密码")};
    const QList<QLineEdit*> fields = {m_newUsername, m_newDisplayName, m_newPassword};
    for (int column = 0; column < fields.size(); ++column) {
        auto* label = new QLabel(fieldNames[column], createUserArea);
        label->setBuddy(fields[column]);
        label->setProperty("textRole", QStringLiteral("secondary"));
        fields[column]->setMinimumWidth(0);
        createUserRow->addWidget(label, 0, column);
        createUserRow->addWidget(fields[column], 1, column);
        createUserRow->setColumnStretch(column, 1);
    }
    m_createUserButton->setProperty("primary", true);
    createUserRow->addWidget(m_createUserButton, 2, 0, 1, 3, Qt::AlignRight);
    accountsLayout->addWidget(createUserArea);
    createUserArea->hide();
    connect(createToggle,&QPushButton::toggled,createUserArea,[this,createUserArea,createToggle,accountsScroll](bool expanded) {
        createUserArea->setVisible(expanded);
        createToggle->setText(expanded ? tr("收起表单") : tr("新建用户"));
        if (expanded) {
            accountsScroll->ensureWidgetVisible(createUserArea);
            m_newUsername->setFocus();
            PageTransitionController::install(createUserArea)->reveal();
        }
    });
    m_users = new QTableWidget(0, 3, m_managementGroup);
    m_users->setHorizontalHeaderLabels({tr("用户"), tr("显示名称"), tr("角色")});
    m_users->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_devices = new QTableWidget(0, 3, m_managementGroup);
    m_devices->setObjectName(QStringLiteral("adminDeviceTable"));
    m_devices->setHorizontalHeaderLabels({tr("设备"), tr("名称"), tr("最后在线")});
    m_devices->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    auto* accountTables = new QTabWidget(accountsPage);
    accountTables->addTab(m_users, tr("用户列表"));
    accountTables->addTab(m_devices, tr("设备列表"));
    accountsLayout->addWidget(accountTables, 1);
    accountTables->setObjectName(QStringLiteral("adminAccountTables"));
    const auto showAccountSection = [this, createUserArea,createToggle](int index) {
        m_usersButton->setVisible(index == 0);
        m_devicesButton->setVisible(index == 1);
        m_revokeDeviceButton->setVisible(index == 1);
        createToggle->setVisible(index == 0);
        createUserArea->setVisible(index == 0 && createToggle->isChecked());
    };
    connect(accountTables, &QTabWidget::currentChanged, this, showAccountSection);
    showAccountSection(0);
    for (auto* table : {m_uploads, m_tagProposals, m_users, m_devices}) {
        table->setMinimumHeight(100);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->verticalHeader()->hide();
        table->verticalHeader()->setDefaultSectionSize(48);
        table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        table->setAlternatingRowColors(true);
        table->setShowGrid(false);
        table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    }
    layout->addWidget(m_managementGroup, 1);

    m_managementGroup->hide();
    m_managementTabs->setTabVisible(0, false);
    m_managementTabs->setTabVisible(1, false);
    PageTransitionController::watch(this);
    connect(statusButton, &QPushButton::clicked, this,
            &AdminPage::statusRequested);
    connect(m_usersButton, &QPushButton::clicked,
            this, &AdminPage::usersRequested);
    connect(m_createUserButton, &QPushButton::clicked, this, [this]() {
        if (!m_createUserButton->isEnabled()) return;
        const QString password = m_newPassword->text();
        if (m_newUsername->text().trimmed().size() < 3 || password.size() < 10)
        {
            MusicFeedback::information(
                this, tr("创建用户"), tr("用户名至少 3 个字符，密码至少 10 个字符。"));
            return;
        }
        m_newPassword->clear();
        emit createUserRequested(m_newUsername->text().trimmed(),
                                 m_newDisplayName->text().trimmed(),
                                 password);
    });
    for (auto* edit : {m_newUsername, m_newDisplayName, m_newPassword})
        connect(edit, &QLineEdit::textChanged, this, &AdminPage::updateCreateUserEnabled);
    connect(m_newPassword, &QLineEdit::returnPressed, m_createUserButton, &QPushButton::click);
    connect(m_devicesButton, &QPushButton::clicked,
            this, &AdminPage::devicesRequested);
    connect(m_devices, &QTableWidget::itemSelectionChanged, this, &AdminPage::updateDeviceAction);
    connect(m_revokeDeviceButton, &QPushButton::clicked, this, [this]() {
        const QString id = selectedId(m_devices);
        if (!id.isEmpty() && m_revokeDeviceButton->isEnabled()) emit revokeDeviceRequested(id);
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
        const QString id = selectedUploadId(), server = m_activeServer;
        bool accepted = false;
        const QString reason = MusicFeedback::text(
            this, tr("拒绝上传"), tr("拒绝原因"), {}, &accepted, true).trimmed();
        if (accepted && server == m_activeServer && id == selectedUploadId())
            requestRejectForCurrent(reason);
    });
    connect(m_uploadRetryButton, &QPushButton::clicked, this, [this]() {
        const QString uploadId = selectedUploadId();
        const QString server = m_activeServer, state = selectedUploadState();
        if (uploadId.isEmpty()) return;
        QString reason;
        if (selectedUploadState() == QStringLiteral("rejecting_failed"))
        {
            bool accepted = false;
            reason = MusicFeedback::text(
                this, tr("重试拒绝"), tr("拒绝原因"), {}, &accepted, true).trimmed();
            if (!accepted || reason.isEmpty()) return;
        }
        if (server == m_activeServer && uploadId == selectedUploadId()
            && state == selectedUploadState() && m_uploadRetryButton->isEnabled())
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
        const QString server = m_activeServer;
        if (id.isEmpty()) return;
        bool accepted = false;
        const QString key = MusicFeedback::text(
            this, tr("合并标签"), tr("目标标签键"), {}, &accepted).trimmed();
        if (!accepted || key.isEmpty() || server != m_activeServer
            || id != selectedTagProposalId() || !m_tagMergeButton->isEnabled()) return;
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
        const QString server = m_activeServer;
        if (id.isEmpty()) return;
        bool accepted = false;
        const QString reason = MusicFeedback::text(
            this, tr("拒绝标签"), tr("拒绝原因"), {}, &accepted, true).trimmed();
        if (!accepted || reason.isEmpty() || server != m_activeServer
            || id != selectedTagProposalId() || !m_tagRejectButton->isEnabled()) return;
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

void AdminPage::updateDeviceAction()
{
    const auto* item = selectedRecord(m_devices);
    m_revokeDeviceButton->setEnabled(m_canRevoke && !m_busy && item
        && !item->data(Qt::UserRole).toString().isEmpty() && !item->data(Qt::UserRole+1).toBool());
}

void AdminPage::render(const ServerAdministrationSnapshot& snapshot)
{
    const bool sameServer = snapshot.authorized && snapshot.serverId == m_activeServer;
    const QString uploadId = sameServer ? selectedUploadId() : QString{};
    const QString deviceId = sameServer ? selectedId(m_devices) : QString{};
    const QString userId = sameServer ? selectedId(m_users) : QString{};
    m_activeServer = snapshot.authorized ? snapshot.serverId : QString{};
    m_busy = snapshot.busy;
    m_scene->setConnected(snapshot.authorized);
    m_scene->setBusy(m_busy);
    m_serverId->setText(!snapshot.authorized ? tr("音乐审核、用户与设备")
        : snapshot.serverId.isEmpty() ? tr("已连接服务器") : tr("当前服务器 · %1").arg(snapshot.serverId));
    m_serverId->setToolTip(m_serverId->text());
    auto* refresh = findChild<QPushButton*>(QStringLiteral("adminStatusButton"));
    refresh->setVisible(snapshot.authorized);
    refresh->setEnabled(snapshot.authorized && !snapshot.busy);
    m_signInHint->setVisible(!snapshot.authorized);
    m_status->setText(!snapshot.errorMessage.isEmpty()
        ? snapshot.errorMessage
        : snapshot.statusMessage);
    m_status->setVisible(!m_status->text().isEmpty());
    m_managementGroup->setVisible(snapshot.authorized);
    const bool previousReviewAvailable = m_uploadReviewAvailable;
    m_uploadReviewAvailable = snapshot.authorized
        && snapshot.capabilities.contains(QStringLiteral("upload-review"));
    m_managementTabs->setTabVisible(0, m_uploadReviewAvailable);
    if (m_uploadReviewAvailable && !previousReviewAvailable) m_managementTabs->setCurrentIndex(0);
    m_usersButton->setEnabled(!snapshot.busy
        && snapshot.capabilities.contains(QStringLiteral("users")));
    m_canCreateUser = snapshot.authorized
        && snapshot.capabilities.contains(QStringLiteral("user-create"));
    findChild<QPushButton*>(QStringLiteral("adminToggleCreateUser"))->setEnabled(m_canCreateUser && !snapshot.busy);
    for (auto* edit : {m_newUsername, m_newDisplayName, m_newPassword})
        edit->setEnabled(m_canCreateUser && !snapshot.busy);
    updateCreateUserEnabled();
    m_devicesButton->setEnabled(!snapshot.busy
        && snapshot.capabilities.contains(QStringLiteral("devices")));
    m_canRevoke = snapshot.authorized && snapshot.capabilities.contains(QStringLiteral("device-revoke"));

    const QList<ServerAdminUpload> uploads = snapshot.authorized ? snapshot.uploads : QList<ServerAdminUpload>{};
    const QList<ServerAdminUser> users = snapshot.authorized ? snapshot.users : QList<ServerAdminUser>{};
    const QList<ServerAdminDevice> devices = snapshot.authorized ? snapshot.devices : QList<ServerAdminDevice>{};
    if (!sameServer)
    {
        m_newUsername->clear();
        m_newDisplayName->clear();
        m_newPassword->clear();
        m_tagSnapshot = {};
        m_tagProposals->setRowCount(0);
        m_managementTabs->setTabVisible(1, false);
    }
    m_uploads->setRowCount(uploads.size());
    for (int row = 0; row < uploads.size(); ++row)
    {
        const ServerAdminUpload& upload = uploads.at(row);
        auto* uploader = new QTableWidgetItem(upload.uploader);
        uploader->setData(Qt::UserRole, upload.uploadId);
        uploader->setData(Qt::UserRole + 1, upload.state);
        m_uploads->setItem(row, 0, uploader);
        m_uploads->setItem(row, 1, new QTableWidgetItem(upload.originalName));
        m_uploads->setItem(row, 2, new QTableWidgetItem(fileSizeText(upload.size)));
        m_uploads->setItem(row, 3, new QTableWidgetItem(displayTime(upload.submittedAt)));
        m_uploads->setItem(row, 4, new QTableWidgetItem(uploadStateText(upload.state)));
        m_uploads->setItem(row, 5, new QTableWidgetItem);
        m_uploads->setItem(row, 6, new QTableWidgetItem(upload.failureDetail));
        for (int column = 0; column < m_uploads->columnCount(); ++column)
            m_uploads->item(row, column)->setToolTip(m_uploads->item(row, column)->text());
        m_uploads->item(row, 3)->setToolTip(upload.submittedAt);
    }
    refreshUploadTagSummaries();
    restoreSelection(m_uploads, m_uploadReviewAvailable ? uploadId : QString{});
    updateUploadActions(snapshot.busy);

    m_users->setRowCount(users.size());
    for (int row = 0; row < users.size(); ++row)
    {
        const ServerAdminUser& user = users.at(row);
        m_users->setItem(row, 0, new QTableWidgetItem(user.username));
        m_users->item(row, 0)->setData(Qt::UserRole, user.userId);
        m_users->setItem(row, 1, new QTableWidgetItem(user.displayName));
        auto roles = user.roles;
        for (auto& role : roles) {
            if (role == "admin") role=tr("管理员");
            else if (role == "user") role=tr("用户");
            else if (role == "owner") role=tr("所有者");
        }
        if (user.disabled) roles << tr("已停用");
        m_users->setItem(row, 2, new QTableWidgetItem(roles.join(QStringLiteral(" · "))));
        m_users->item(row, 2)->setToolTip(user.roles.join(QStringLiteral(", ")));
    }
    restoreSelection(m_users, userId);
    m_devices->setRowCount(devices.size());
    for (int row = 0; row < devices.size(); ++row)
    {
        const ServerAdminDevice& device = devices.at(row);
        m_devices->setItem(row, 0, new QTableWidgetItem(device.deviceId));
        m_devices->item(row, 0)->setData(Qt::UserRole, device.deviceId);
        m_devices->item(row, 0)->setData(Qt::UserRole+1, device.revoked);
        m_devices->setItem(row, 1, new QTableWidgetItem(device.displayName));
        m_devices->setItem(row, 2, new QTableWidgetItem(device.revoked ? tr("已撤销") : displayTime(device.lastSeen)));
        m_devices->item(row, 2)->setToolTip(device.lastSeen);
    }
    restoreSelection(m_devices, deviceId);
    updateDeviceAction();
}

void AdminPage::renderTags(const MusicTagServiceSnapshot& snapshot,
                           bool serverCapabilityAvailable)
{
    const auto previousId = selectedTagProposalId();
    m_tagSnapshot = managementControlsVisible() ? snapshot : MusicTagServiceSnapshot{};
    m_serverTagCapabilityAvailable = serverCapabilityAvailable;
    const bool visible = managementControlsVisible() && snapshot.canModerate && serverCapabilityAvailable;
    m_managementTabs->setTabVisible(1, visible);
    m_tagRefreshButton->setEnabled(visible && !snapshot.busy);
    m_tagProposals->setRowCount(visible ? snapshot.pendingProposals.size() : 0);
    for (int row = 0; visible && row < snapshot.pendingProposals.size(); ++row)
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
    restoreSelection(m_tagProposals, previousId);
    const bool selected = !selectedTagProposalId().isEmpty();
    m_tagAcceptButton->setEnabled(visible && !snapshot.busy && selected);
    m_tagMergeButton->setEnabled(visible && !snapshot.busy && selected);
    m_tagRejectButton->setEnabled(visible && !snapshot.busy && selected);
    refreshUploadTagSummaries();
}

void AdminPage::updateCreateUserEnabled()
{
    m_createUserButton->setEnabled(m_canCreateUser && !m_busy
        && m_newUsername->text().trimmed().size() >= 3
        && m_newPassword->text().size() >= 10);
}

bool AdminPage::managementControlsVisible() const
{
    return !m_managementGroup->isHidden();
}

bool AdminPage::reviewControlsVisible() const
{
    return m_uploadReviewAvailable;
}

bool AdminPage::tagReviewControlsVisible() const
{
    return m_managementTabs->isTabVisible(1);
}

bool AdminPage::requestRejectForCurrent(const QString& reason)
{
    const QString uploadId = selectedUploadId();
    const QString normalizedReason = reason.trimmed();
    if (uploadId.isEmpty() || normalizedReason.isEmpty() || !m_uploadRejectButton->isEnabled()) return false;
    emit rejectUploadRequested(uploadId, operationId(), normalizedReason);
    return true;
}

QString AdminPage::selectedUploadId() const
{
    return selectedId(m_uploads);
}

QString AdminPage::selectedUploadState() const
{
    const auto* item = selectedRecord(m_uploads);
    return item ? item->data(Qt::UserRole + 1).toString() : QString{};
}

QString AdminPage::selectedTagProposalId() const
{
    return selectedId(m_tagProposals);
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

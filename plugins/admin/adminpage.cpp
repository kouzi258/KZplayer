#include "adminpage.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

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
}

void AdminPage::render(const ServerAdministrationSnapshot& snapshot)
{
    if (m_serverId->text().isEmpty() && !snapshot.serverId.isEmpty())
        m_serverId->setText(snapshot.serverId);
    m_status->setText(!snapshot.errorMessage.isEmpty()
        ? snapshot.errorMessage
        : snapshot.statusMessage);
    m_bootstrapGroup->setVisible(snapshot.statusKnown && !snapshot.initialized);
    m_managementGroup->setVisible(snapshot.initialized && snapshot.authorized);
    m_usersButton->setEnabled(!snapshot.busy
        && snapshot.capabilities.contains(QStringLiteral("users")));
    m_devicesButton->setEnabled(!snapshot.busy
        && snapshot.capabilities.contains(QStringLiteral("devices")));
    m_revokeDeviceButton->setEnabled(!snapshot.busy
        && snapshot.capabilities.contains(QStringLiteral("device-revoke")));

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

bool AdminPage::managementControlsVisible() const
{
    return !m_managementGroup->isHidden();
}

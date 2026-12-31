#include "accountpanel.h"
#include "widgets/elidedlabel.h"
#include "widgets/pagetransitioncontroller.h"

#include <QCheckBox>
#include <QDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

AccountPanel::AccountPanel(QWidget* parent)
    : QFrame(parent)
    , m_stack(new QStackedWidget(this))
    , m_serverLabel(new ElidedLabel(this))
    , m_accountLabel(new ElidedLabel(this))
    , m_syncLabel(new QLabel(this))
    , m_errorLabel(new QLabel(this))
    , m_username(new QLineEdit(this))
    , m_password(new QLineEdit(this))
    , m_remember(new QCheckBox(tr("记住登录"), this))
    , m_loginButton(new QPushButton(tr("登录"), this))
    , m_logoutButton(new QPushButton(tr("退出"), this))
    , m_retryButton(new QPushButton(tr("重试同步"), this))
    , m_inboxButton(new QPushButton(tr("站内信"), this))
    , m_cancelButton(new QPushButton(tr("取消登录"), this))
{
    setObjectName(QStringLiteral("onlineAccountPanel"));
    setProperty("surfaceRole", QStringLiteral("panel"));
    m_serverLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_syncLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_errorLabel->setProperty("textRole", QStringLiteral("danger"));
    m_errorLabel->setWordWrap(true);
    for (QLabel* label : {m_serverLabel, m_accountLabel, m_syncLabel, m_errorLabel})
        label->setTextFormat(Qt::PlainText);
    m_serverLabel->setObjectName(QStringLiteral("accountServerLabel"));
    m_accountLabel->setObjectName(QStringLiteral("accountIdentityLabel"));
    m_accountLabel->setMinimumWidth(96);
    m_syncLabel->setObjectName(QStringLiteral("accountSyncLabel"));
    m_errorLabel->setObjectName(QStringLiteral("accountErrorLabel"));
    m_username->setObjectName(QStringLiteral("accountUsername"));
    m_password->setObjectName(QStringLiteral("accountPassword"));
    m_remember->setObjectName(QStringLiteral("accountRemember"));
    m_loginButton->setObjectName(QStringLiteral("accountLoginButton"));
    m_logoutButton->setObjectName(QStringLiteral("accountLogoutButton"));
    m_retryButton->setObjectName(QStringLiteral("accountSyncButton"));
    m_inboxButton->setObjectName(QStringLiteral("accountInboxButton"));
    m_cancelButton->setObjectName(QStringLiteral("accountCancelButton"));
    m_username->setClearButtonEnabled(true);
    m_username->setMaxLength(128);
    m_password->setMaxLength(1024);
    m_password->setEchoMode(QLineEdit::Password);
    m_username->setPlaceholderText(tr("用户名"));
    m_password->setPlaceholderText(tr("密码"));
    m_loginButton->setProperty("primary", true);

    auto* signedOut = new QWidget(m_stack);
    auto* credentials = new QHBoxLayout(signedOut);
    credentials->setContentsMargins(0, 0, 0, 0);
    credentials->setSpacing(8);
    credentials->addWidget(m_username, 1);
    credentials->addWidget(m_password, 1);
    credentials->addWidget(m_remember);
    credentials->addWidget(m_loginButton);
    credentials->addWidget(m_cancelButton);


    auto* signedIn = new QWidget(m_stack);
    auto* signedInLayout = new QHBoxLayout(signedIn);
    signedInLayout->setContentsMargins(0, 0, 0, 0);
    signedInLayout->setSpacing(10);
    auto* identity = new QVBoxLayout;
    identity->setSpacing(4);
    identity->addWidget(m_accountLabel);
    identity->addWidget(m_syncLabel);
    signedInLayout->addLayout(identity, 1);
    signedInLayout->addWidget(m_inboxButton);
    signedInLayout->addWidget(m_retryButton);
    signedInLayout->addWidget(m_logoutButton);

    m_stack->addWidget(signedOut);
    m_stack->addWidget(signedIn);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 7, 9, 7);
    root->setSpacing(5);
    auto* bar = new QHBoxLayout;
    bar->setSpacing(8);
    m_connectionButton = new QPushButton(this);
    m_connectionButton->setObjectName(QStringLiteral("accountConnectionButton"));
    m_registrationButton = new QPushButton(tr("注册"), this);
    m_registrationButton->setObjectName(QStringLiteral("accountRegisterButton"));
    m_registrationButton->setProperty("quietAction", true);
    m_serverLabel->setMinimumWidth(82);
    bar->addWidget(m_serverLabel, 1);
    bar->addWidget(m_stack, 4);
    bar->addWidget(m_registrationButton);
    bar->addWidget(m_connectionButton);
    root->addLayout(bar);
    root->addWidget(m_errorLabel);

    connect(m_loginButton, &QPushButton::clicked, this, &AccountPanel::submitLogin);
    connect(m_password, &QLineEdit::returnPressed, this, &AccountPanel::submitLogin);
    connect(m_username, &QLineEdit::returnPressed, this, [this]() {
        if (m_password->text().isEmpty()) m_password->setFocus();
        else submitLogin();
    });
    connect(m_username, &QLineEdit::textChanged, this, &AccountPanel::updateLoginEnabled);
    connect(m_password, &QLineEdit::textChanged, this, &AccountPanel::updateLoginEnabled);
    connect(m_logoutButton, &QPushButton::clicked,
            this, &AccountPanel::logoutRequested);
    connect(m_retryButton, &QPushButton::clicked,
            this, &AccountPanel::retrySyncRequested);
    connect(m_inboxButton, &QPushButton::clicked, this, &AccountPanel::inboxRequested);
    connect(m_cancelButton, &QPushButton::clicked, this, &AccountPanel::logoutRequested);
    connect(m_connectionButton, &QPushButton::clicked, this, &AccountPanel::connectionSettingsRequested);
    connect(m_registrationButton, &QPushButton::clicked, this, &AccountPanel::openRegistration);
    setServerId({});
    render({}, {});
    PageTransitionController::install(m_stack);
}

void AccountPanel::setServerId(const QString& serverId, const QString& name)
{
    const QString nextServer = serverId.trimmed();
    if (nextServer != m_serverId)
    {
        m_password->clear();
        if (m_registrationDialog)
        {
            m_registrationDialog->reject();
            m_registrationUsername->clear();
            m_registrationDisplayName->clear();
        }
    }
    m_serverId = nextServer;
    m_serverLabel->setText(m_serverId.isEmpty()
        ? tr("尚未连接服务器")
        : name.isEmpty() ? m_serverId : name);
    m_serverLabel->setToolTip(m_serverId);
    m_connectionButton->setText(m_serverId.isEmpty() ? tr("连接服务器") : tr("切换服务器"));
    updateLoginEnabled();
}

void AccountPanel::updateLoginEnabled()
{
    m_serverLabel->setVisible(!m_signedIn);
    m_stack->setVisible(m_signedIn || !m_serverId.isEmpty());
    m_loginButton->setEnabled(!m_serverId.isEmpty() && !m_authenticating && !m_refreshing
        && !m_username->text().trimmed().isEmpty() && !m_password->text().isEmpty());
    m_registrationButton->setVisible(m_registrationAvailable && !m_signedIn && !m_serverId.isEmpty());
    m_registrationButton->setEnabled(!m_authenticating && !m_refreshing);
}

void AccountPanel::setRegistrationAvailable(bool available)
{
    m_registrationAvailable = available;
    updateLoginEnabled();
}

void AccountPanel::openRegistration()
{
    if (!m_registrationAvailable || m_serverId.isEmpty() || m_authenticating || m_signedIn) return;
    if (!m_registrationDialog)
    {
        m_registrationDialog = new QDialog(this);
        m_registrationDialog->setObjectName(QStringLiteral("accountRegistrationDialog"));
        m_registrationDialog->setWindowTitle(tr("注册服务器账户"));
        m_registrationDialog->setWindowModality(Qt::WindowModal);
        PageTransitionController::watch(m_registrationDialog);
        m_registrationDialog->resize(460, 430);
        auto* layout = new QVBoxLayout(m_registrationDialog);
        layout->setContentsMargins(24, 24, 24, 24);
        layout->setSpacing(14);
        m_registrationServer = new QLabel(m_registrationDialog);
        m_registrationServer->setTextFormat(Qt::PlainText);
        m_registrationServer->setWordWrap(true);
        layout->addWidget(m_registrationServer);
        auto* hint = new QLabel(tr("注册普通用户账户，成功后自动登录当前服务器。"), m_registrationDialog);
        hint->setWordWrap(true);
        layout->addWidget(hint);
        auto* form = new QFormLayout;
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setVerticalSpacing(12);
        m_registrationUsername = new QLineEdit(m_registrationDialog);
        m_registrationUsername->setObjectName(QStringLiteral("registrationUsername"));
        m_registrationUsername->setPlaceholderText(tr("3–128 个字符"));
        m_registrationUsername->setMaxLength(128);
        m_registrationDisplayName = new QLineEdit(m_registrationDialog);
        m_registrationDisplayName->setObjectName(QStringLiteral("registrationDisplayName"));
        m_registrationDisplayName->setPlaceholderText(tr("选填，默认使用用户名"));
        m_registrationDisplayName->setMaxLength(128);
        m_registrationPassword = new QLineEdit(m_registrationDialog);
        m_registrationPassword->setObjectName(QStringLiteral("registrationPassword"));
        m_registrationPassword->setPlaceholderText(tr("至少 10 个字符"));
        m_registrationConfirm = new QLineEdit(m_registrationDialog);
        m_registrationConfirm->setObjectName(QStringLiteral("registrationConfirm"));
        m_registrationConfirm->setPlaceholderText(tr("再次输入密码"));
        for (auto* password : {m_registrationPassword, m_registrationConfirm})
        {
            password->setEchoMode(QLineEdit::Password);
            password->setMaxLength(1024);
        }
        form->addRow(tr("用户名"), m_registrationUsername);
        form->addRow(tr("显示名称"), m_registrationDisplayName);
        form->addRow(tr("密码"), m_registrationPassword);
        form->addRow(tr("确认密码"), m_registrationConfirm);
        layout->addLayout(form);
        m_registrationRemember = new QCheckBox(tr("记住登录"), m_registrationDialog);
        layout->addWidget(m_registrationRemember);
        m_registrationStatus = new QLabel(m_registrationDialog);
        m_registrationStatus->setObjectName(QStringLiteral("registrationStatus"));
        m_registrationStatus->setTextFormat(Qt::PlainText);
        m_registrationStatus->setWordWrap(true);
        layout->addWidget(m_registrationStatus);
        auto* actions = new QHBoxLayout;
        auto* cancel = new QPushButton(tr("返回登录"), m_registrationDialog);
        cancel->setObjectName(QStringLiteral("registrationCancelButton"));
        m_registrationSubmit = new QPushButton(tr("注册并登录"), m_registrationDialog);
        m_registrationSubmit->setObjectName(QStringLiteral("registrationSubmitButton"));
        m_registrationSubmit->setProperty("primary", true);
        m_registrationSubmit->setDefault(true);
        cancel->setAutoDefault(false);
        actions->addWidget(cancel);
        actions->addStretch();
        actions->addWidget(m_registrationSubmit);
        layout->addLayout(actions);
        for (auto* edit : {m_registrationUsername, m_registrationPassword, m_registrationConfirm})
            connect(edit, &QLineEdit::textChanged, this, &AccountPanel::updateRegistrationEnabled);
        connect(cancel, &QPushButton::clicked, m_registrationDialog, &QDialog::reject);
        connect(m_registrationDialog, &QDialog::finished, this, [this](int result) {
            m_registrationPassword->clear();
            m_registrationConfirm->clear();
            if (result == QDialog::Rejected)
            {
                m_username->setText(m_registrationUsername->text().trimmed());
                if (m_registrationInFlight)
                {
                    m_registrationInFlight = false;
                    emit logoutRequested();
                }
            }
        });
        connect(m_registrationConfirm, &QLineEdit::returnPressed, m_registrationSubmit, &QPushButton::click);
        connect(m_registrationSubmit, &QPushButton::clicked, this, [this]() {
            if (!m_registrationSubmit->isEnabled()) return;
            m_registrationInFlight = true;
            const QString password = m_registrationPassword->text();
            m_registrationPassword->clear();
            m_registrationConfirm->clear();
            m_registrationStatus->setText(tr("正在注册…"));
            updateRegistrationEnabled();
            emit registrationRequested(m_serverId, m_registrationUsername->text().trimmed(),
                m_registrationDisplayName->text().trimmed(), password, m_registrationRemember->isChecked());
        });
    }
    m_registrationUsername->setText(m_username->text().trimmed());
    m_registrationRemember->setChecked(m_remember->isChecked());
    m_registrationServer->setText(tr("已绑定服务器：%1").arg(m_serverId));
    m_registrationStatus->clear();
    updateRegistrationEnabled();
    m_registrationDialog->open();
    m_registrationUsername->setFocus();
}

void AccountPanel::updateRegistrationEnabled()
{
    if (!m_registrationDialog) return;
    const bool busy = m_registrationInFlight || m_authenticating || m_refreshing;
    for (auto* edit : {m_registrationUsername, m_registrationDisplayName,
                       m_registrationPassword, m_registrationConfirm}) edit->setEnabled(!busy);
    m_registrationRemember->setEnabled(!busy);
    m_registrationSubmit->setText(busy ? tr("正在注册…") : tr("注册并登录"));
    m_registrationSubmit->setEnabled(!busy && m_registrationUsername->text().trimmed().size() >= 3
        && m_registrationPassword->text().size() >= 10
        && m_registrationPassword->text() == m_registrationConfirm->text());
}

void AccountPanel::submitLogin()
{
    if (!m_loginButton->isEnabled()) return;
    const QString password = m_password->text();
    m_password->clear();
    emit loginRequested(m_serverId, m_username->text().trimmed(), password, m_remember->isChecked());
}

void AccountPanel::render(const AccountSessionSnapshot& account,
                          const UserDataSyncSnapshot& sync)
{
    const bool recoverable = account.state == AccountSessionState::Failed && !account.userId.isEmpty();
    const bool signedIn = account.state == AccountSessionState::SignedIn
        || account.state == AccountSessionState::Refreshing || recoverable;
    m_signedIn = signedIn;
    m_authenticating = account.state == AccountSessionState::Authenticating;
    m_refreshing = account.state == AccountSessionState::Refreshing;
    m_stack->setCurrentIndex(signedIn ? 1 : 0);
    const QString name = account.displayName.isEmpty() ? account.userId : account.displayName;
    const QString role = account.roles.contains(QStringLiteral("owner")) ? tr("所有者")
        : account.roles.contains(QStringLiteral("admin")) ? tr("管理员") : tr("用户");
    m_accountLabel->setText(tr("%1 · %2   /   %3").arg(name, role, account.serverId));
    m_accountLabel->setToolTip(tr("%1\n用户 ID：%2").arg(m_accountLabel->text(), account.userId));
    const bool matchingSync = !account.userId.isEmpty() && sync.accountId == account.userId;
    const QString syncError = matchingSync ? sync.errorMessage : QString();
    m_syncLabel->setText(recoverable ? tr("连接中断，点击重试恢复会话")
        : m_refreshing ? tr("正在恢复会话…")
        : !matchingSync ? tr("等待同步")
        : sync.synchronizing ? tr("正在同步…")
        : !syncError.isEmpty() ? tr("同步失败，可重试")
        : sync.pendingCount > 0 ? tr("待同步 %1 项").arg(sync.pendingCount)
        : tr("同步就绪"));
    m_retryButton->setText(recoverable ? tr("重试连接")
        : syncError.isEmpty() ? tr("立即同步") : tr("重试同步"));
    m_retryButton->setVisible(signedIn);
    m_retryButton->setEnabled(signedIn && !m_refreshing && !sync.synchronizing);
    m_inboxButton->setText(matchingSync && sync.unreadInboxCount > 0
        ? tr("站内信（%1）").arg(sync.unreadInboxCount) : tr("站内信"));
    m_loginButton->setText(m_authenticating ? tr("正在登录…") : tr("登录"));
    m_username->setEnabled(!m_authenticating && !m_refreshing);
    m_password->setEnabled(!m_authenticating && !m_refreshing);
    m_remember->setEnabled(!m_authenticating && !m_refreshing);
    m_cancelButton->setVisible(m_authenticating);
    updateLoginEnabled();
    const QString error = !account.errorMessage.isEmpty() ? account.errorMessage : syncError;
    m_errorLabel->setText(error);
    m_errorLabel->setVisible(!error.isEmpty());
    if (m_registrationDialog && m_registrationDialog->isVisible())
    {
        if (account.state == AccountSessionState::SignedIn)
        {
            m_registrationInFlight = false;
            m_registrationDialog->accept();
        }
        else
        {
            if (!m_authenticating) m_registrationInFlight = false;
            m_registrationStatus->setText(m_authenticating ? tr("正在注册…") : account.errorMessage);
            updateRegistrationEnabled();
        }
    }
}

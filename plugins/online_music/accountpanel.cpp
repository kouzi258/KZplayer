#include "accountpanel.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

AccountPanel::AccountPanel(QWidget* parent)
    : QWidget(parent)
    , m_stack(new QStackedWidget(this))
    , m_serverLabel(new QLabel(this))
    , m_accountLabel(new QLabel(this))
    , m_syncLabel(new QLabel(this))
    , m_errorLabel(new QLabel(this))
    , m_username(new QLineEdit(this))
    , m_password(new QLineEdit(this))
    , m_remember(new QCheckBox(tr("记住登录"), this))
    , m_loginButton(new QPushButton(tr("登录"), this))
    , m_logoutButton(new QPushButton(tr("退出"), this))
    , m_retryButton(new QPushButton(tr("重试同步"), this))
{
    setObjectName(QStringLiteral("onlineAccountPanel"));
    setProperty("surfaceRole", QStringLiteral("elevated"));
    m_serverLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_syncLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_errorLabel->setProperty("textRole", QStringLiteral("danger"));
    m_errorLabel->setWordWrap(true);
    m_password->setEchoMode(QLineEdit::Password);
    m_username->setPlaceholderText(tr("用户名"));
    m_password->setPlaceholderText(tr("密码"));
    m_loginButton->setProperty("primary", true);

    auto* signedOut = new QWidget(m_stack);
    auto* signedOutLayout = new QHBoxLayout(signedOut);
    signedOutLayout->setContentsMargins(0, 0, 0, 0);
    signedOutLayout->setSpacing(8);
    signedOutLayout->addWidget(m_serverLabel);
    signedOutLayout->addWidget(m_username);
    signedOutLayout->addWidget(m_password);
    signedOutLayout->addWidget(m_remember);
    signedOutLayout->addWidget(m_loginButton);

    auto* signedIn = new QWidget(m_stack);
    auto* signedInLayout = new QHBoxLayout(signedIn);
    signedInLayout->setContentsMargins(0, 0, 0, 0);
    signedInLayout->setSpacing(10);
    signedInLayout->addWidget(m_accountLabel);
    signedInLayout->addWidget(m_syncLabel);
    signedInLayout->addStretch();
    signedInLayout->addWidget(m_retryButton);
    signedInLayout->addWidget(m_logoutButton);

    m_stack->addWidget(signedOut);
    m_stack->addWidget(signedIn);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 10, 14, 10);
    root->setSpacing(5);
    root->addWidget(m_stack);
    root->addWidget(m_errorLabel);

    connect(m_loginButton, &QPushButton::clicked, this, [this]() {
        emit loginRequested(m_serverId,
                            m_username->text().trimmed(),
                            m_password->text(),
                            m_remember->isChecked());
        m_password->clear();
    });
    connect(m_logoutButton, &QPushButton::clicked,
            this, &AccountPanel::logoutRequested);
    connect(m_retryButton, &QPushButton::clicked,
            this, &AccountPanel::retrySyncRequested);
}

void AccountPanel::setServerId(const QString& serverId)
{
    m_serverId = serverId.trimmed();
    m_serverLabel->setText(m_serverId.isEmpty()
        ? tr("尚未连接服务器")
        : tr("服务器：%1").arg(m_serverId));
    m_loginButton->setEnabled(!m_serverId.isEmpty());
}

void AccountPanel::render(const AccountSessionSnapshot& account,
                          const UserDataSyncSnapshot& sync)
{
    const bool signedIn = account.state == AccountSessionState::SignedIn
        || account.state == AccountSessionState::Refreshing;
    m_stack->setCurrentIndex(signedIn ? 1 : 0);
    m_accountLabel->setText(account.displayName.isEmpty()
        ? account.userId
        : account.displayName);
    m_syncLabel->setText(sync.synchronizing
        ? tr("正在同步")
        : sync.pendingCount > 0
            ? tr("待同步 %1 项").arg(sync.pendingCount)
            : tr("已同步"));
    m_retryButton->setVisible(sync.pendingCount > 0
                              || !sync.errorMessage.isEmpty());
    m_loginButton->setEnabled(!m_serverId.isEmpty()
        && account.state != AccountSessionState::Authenticating);
    const QString error = !sync.errorMessage.isEmpty()
        ? sync.errorMessage : account.errorMessage;
    m_errorLabel->setText(error);
    m_errorLabel->setVisible(!error.isEmpty());
}

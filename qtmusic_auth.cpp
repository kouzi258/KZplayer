#include "qtmusic.h"
#include "qtmusicshell.h"
#include "authmessages.h"
#include "qtmusic_helpers.h"
#include "websocketprotocol.h"

#include <QCheckBox>
#include <QDebug>
#include <QFormLayout>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpacerItem>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

using namespace QtMusicInternal;
void QtMusic::initAuthPage()
{
    authPage = new QWidget(this);
    authPage->setObjectName("authPage");
    authPage->setProperty("modulePage", true);

    auto* rootLayout = new QVBoxLayout(authPage);
    rootLayout->setContentsMargins(36, 20, 36, 24);
    rootLayout->setSpacing(16);

    auto* headerBox = new QFrame(authPage);
    headerBox->setObjectName("authHeaderCard");
    auto* headerLayout = new QVBoxLayout(headerBox);
    headerLayout->setContentsMargins(28, 24, 28, 24);
    headerLayout->setSpacing(6);

    auto* titleLabel = new QLabel("QtMusic 账号中心", headerBox);
    QFont titleFont = titleLabel->font();
    titleFont.setPointSize(20);
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    titleLabel->setObjectName("authTitle");

    auto* subtitleLabel = new QLabel("登录后同步你的收藏、历史和后续云端数据", headerBox);
    subtitleLabel->setObjectName("authSubtitle");

    headerLayout->addWidget(titleLabel);
    headerLayout->addWidget(subtitleLabel);
    rootLayout->addWidget(headerBox);

    auto* card = new QFrame(authPage);
    card->setObjectName("authCard");
    auto* cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(28, 28, 28, 20);
    cardLayout->setSpacing(18);

    authTabs = new QTabWidget(card);

    auto* loginTab = new QWidget(authTabs);
    auto* loginLayout = new QVBoxLayout(loginTab);
    loginLayout->setContentsMargins(8, 8, 8, 8);
    loginLayout->setSpacing(12);

    loginUsernameEdit = makeAuthLineEdit("用户名 / 账号");
    loginPasswordEdit = makeAuthLineEdit("密码", true);
    loginRememberCheck = new QCheckBox("记住我", loginTab);

    auto* loginForm = new QFormLayout;
    loginForm->setLabelAlignment(Qt::AlignLeft);
    loginForm->setFormAlignment(Qt::AlignTop);
    loginForm->setHorizontalSpacing(12);
    loginForm->setVerticalSpacing(14);
    loginForm->addRow("账号", loginUsernameEdit);
    loginForm->addRow("密码", loginPasswordEdit);
    loginLayout->addLayout(loginForm);
    loginLayout->addWidget(loginRememberCheck);

    auto* loginButtonRow = new QHBoxLayout;
    loginButtonRow->setSpacing(12);
    auto* loginBtn = makeAuthButton("登录", true);
    auto* skipBtn = makeAuthButton("跳过登录", false);
    loginButtonRow->addWidget(loginBtn);
    loginButtonRow->addWidget(skipBtn);
    loginLayout->addLayout(loginButtonRow);

    authTabs->addTab(loginTab, "登录");

    auto* registerTab = new QWidget(authTabs);
    auto* registerLayout = new QVBoxLayout(registerTab);
    registerLayout->setContentsMargins(8, 8, 8, 8);
    registerLayout->setSpacing(12);

    registerUsernameEdit = makeAuthLineEdit("用户名");
    registerPasswordEdit = makeAuthLineEdit("密码", true);
    registerConfirmPasswordEdit = makeAuthLineEdit("确认密码", true);
    registerNicknameEdit = makeAuthLineEdit("昵称");
    registerEmailEdit = makeAuthLineEdit("邮箱");
    registerPhoneEdit = makeAuthLineEdit("手机号");

    auto* registerForm = new QFormLayout;
    registerForm->setLabelAlignment(Qt::AlignLeft);
    registerForm->setFormAlignment(Qt::AlignTop);
    registerForm->setHorizontalSpacing(12);
    registerForm->setVerticalSpacing(14);
    registerForm->addRow("用户名", registerUsernameEdit);
    registerForm->addRow("密码", registerPasswordEdit);
    registerForm->addRow("确认密码", registerConfirmPasswordEdit);
    registerForm->addRow("昵称", registerNicknameEdit);
    registerForm->addRow("邮箱", registerEmailEdit);
    registerForm->addRow("手机号", registerPhoneEdit);
    registerLayout->addLayout(registerForm);

    auto* registerButtonRow = new QHBoxLayout;
    registerButtonRow->setSpacing(12);
    auto* registerBtn = makeAuthButton("注册", true);
    auto* goLoginBtn = makeAuthButton("已有账号去登录", false);
    registerButtonRow->addWidget(registerBtn);
    registerButtonRow->addWidget(goLoginBtn);
    registerLayout->addLayout(registerButtonRow);

    authTabs->addTab(registerTab, "注册");

    cardLayout->addWidget(authTabs);

    authStatusLabel = new QLabel(card);
    authStatusLabel->setObjectName("authStatusLabel");
    authStatusLabel->setWordWrap(true);
    authStatusLabel->setMinimumHeight(24);
    authStatusLabel->setText("请先登录或注册 QtMusic 账号");
    cardLayout->addWidget(authStatusLabel);

    rootLayout->addStretch();
    rootLayout->addWidget(card, 0, Qt::AlignHCenter);
    rootLayout->addStretch();

    authPage->setMinimumSize(900, 520);
    ui->stackedWidget->addWidget(authPage);

    connect(loginBtn, &QPushButton::clicked, this, &QtMusic::onAuthLoginClicked);
    connect(registerBtn, &QPushButton::clicked, this, &QtMusic::onAuthRegisterClicked);
    connect(skipBtn, &QPushButton::clicked, this, &QtMusic::onAuthSkipClicked);
    connect(goLoginBtn, &QPushButton::clicked, this, [this]() {
        authTabs->setCurrentIndex(0);
    });
}


void QtMusic::setAuthMode(bool enabled)
{
    authMode = enabled;

    if (enabled)
    {
        currentPage = nullptr;
    }

    if (downloadEntryButton)
    {
        downloadEntryButton->setEnabled(!enabled);
    }
    const QList<BtForm*> btForms = findChildren<BtForm*>();
    for (BtForm* btForm : btForms)
    {
        btForm->setEnabled(!enabled);
        if (enabled)
        {
            btForm->showAnimal(false);
        }
    }
}


void QtMusic::showMainPage()
{
    setAuthMode(false);
    currentPage = ui->localPage;
    ui->stackedWidget->setCurrentWidget(ui->localPage);
    updateBtformAnimal();
}


bool QtMusic::isUserLoggedIn() const
{
    return authSession.isLoggedIn();
}


QString QtMusic::currentLoginUsername() const
{
    return authSession.currentLoginName();
}


void QtMusic::showLoginPage()
{
    if (!networkFeaturesEnabled())
    {
        showMainPage();
        return;
    }

    setAuthMode(true);
    ui->stackedWidget->setCurrentWidget(authPage);
    if (authTabs)
    {
        authTabs->setCurrentIndex(0);
    }

#ifdef HAVE_WEBSOCKETS
    if (wsClient && !wsClient->isConnected() && !wsUrlText.isEmpty())
    {
        wsClient->start(QUrl(wsUrlText));
    }
#endif
}


bool QtMusic::promptLoginRequired(const QString& actionText)
{
    if (!networkFeaturesEnabled())
    {
        showMainPage();
        return false;
    }

    const auto button = QMessageBox::question(
        this,
        tr("需要登录"),
        tr("%1 需要登录后才能使用。是否现在去登录？").arg(actionText),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::Yes);

    if (button == QMessageBox::Yes)
    {
        showLoginPage();
    }
    else
    {
        setAuthMode(false);
        currentPage = ui->localPage;
        ui->stackedWidget->setCurrentWidget(ui->localPage);
        updateBtformAnimal();
    }

    return false;
}


void QtMusic::updateAuthStatus(const QString& text, bool isError)
{
    if (!authStatusLabel)
    {
        return;
    }

    authStatusLabel->setText(text);
    authStatusLabel->setObjectName(isError ? "errorStatus" : "authStatusLabel");
    refreshStyle(authStatusLabel);
}


void QtMusic::sendAuthRequest(const QString& type, const QJsonObject& payload)
{
    const bool sent = sendWebSocketRequest(type, payload, &pendingAuthRequestId);
    if (!sent)
    {
        updateAuthStatus("WebSocket 未连接，请稍后重试", true);
        return;
    }

    pendingAuthType = type;
    updateAuthStatus(type == AuthMessages::loginRequestType() ? "登录请求已发送..." : "注册请求已发送...");
}


bool QtMusic::sendWebSocketRequest(const QString& type, const QJsonObject& payload, QString* requestId)
{
#ifdef HAVE_WEBSOCKETS
    if (!wsClient || !wsClient->isConnected())
    {
        return false;
    }

    const WebSocketProtocol::Request request = WebSocketProtocol::makeRequest(type, payload);

    if (!wsClient->sendMessage(request.message))
    {
        return false;
    }

    if (requestId)
    {
        *requestId = request.requestId;
    }
    return true;
#else
    Q_UNUSED(type);
    Q_UNUSED(payload);
    Q_UNUSED(requestId);
    return false;
#endif
}


void QtMusic::onAuthLoginClicked()
{
    const QString username = loginUsernameEdit ? loginUsernameEdit->text().trimmed() : QString();
    const QString password = loginPasswordEdit ? loginPasswordEdit->text() : QString();

    if (username.isEmpty() || password.isEmpty())
    {
        updateAuthStatus("请输入用户名和密码", true);
        return;
    }

    sendAuthRequest(AuthMessages::loginRequestType(),
                    AuthMessages::loginPayload(username, password));
}


void QtMusic::onAuthRegisterClicked()
{
    const QString username = registerUsernameEdit ? registerUsernameEdit->text().trimmed() : QString();
    const QString password = registerPasswordEdit ? registerPasswordEdit->text() : QString();
    const QString confirmPassword = registerConfirmPasswordEdit ? registerConfirmPasswordEdit->text() : QString();
    const QString nickname = registerNicknameEdit ? registerNicknameEdit->text().trimmed() : QString();
    const QString email = registerEmailEdit ? registerEmailEdit->text().trimmed() : QString();
    const QString phone = registerPhoneEdit ? registerPhoneEdit->text().trimmed() : QString();

    if (username.isEmpty() || password.isEmpty() || confirmPassword.isEmpty())
    {
        updateAuthStatus("请完整填写注册信息", true);
        return;
    }

    if (password != confirmPassword)
    {
        updateAuthStatus("两次密码输入不一致", true);
        return;
    }

    sendAuthRequest(AuthMessages::registerRequestType(),
                    AuthMessages::registerPayload(username, password, nickname, email, phone));
}


void QtMusic::onAuthSkipClicked()
{
    authSession.clearCurrent();
    publishUserSessionChanged();
    externalFavoriteMusicList.clear();
#ifdef HAVE_WEBSOCKETS
    if (wsClient)
    {
        wsClient->stop();
    }
#endif
    showMainPage();
    updateAuthStatus("已跳过登录");
}


void QtMusic::onWebSocketMessageReceived(const QJsonObject& message)
{
    const WebSocketProtocol::Envelope envelope = WebSocketProtocol::parseEnvelope(message);

    const AuthMessages::AuthResult authResult =
        AuthMessages::parseAuthResult(envelope, pendingAuthRequestId);
    if (authResult.handled)
    {
        if (!authResult.matchesRequest)
        {
            return;
        }

        if (!authResult.ok)
        {
            updateAuthStatus(authResult.errorMessage.isEmpty() ? "认证失败" : authResult.errorMessage, true);
            return;
        }

        if (authResult.login)
        {
            const bool rememberLogin = loginRememberCheck && loginRememberCheck->isChecked();
            authSession.applyLogin(authResult.token,
                                   authResult.userId,
                                   authResult.nickname,
                                   authResult.username,
                                   rememberLogin);
            publishUserSessionChanged();

            updateAuthStatus(authResult.nickname.isEmpty() ? "登录成功" : QString("欢迎你，%1").arg(authResult.nickname));
            pendingAuthRequestId.clear();
            pendingAuthType.clear();
            showMainPage();
            return;
        }

        if (authResult.registration)
        {
            updateAuthStatus("注册成功，请切换到登录页继续登录");
            if (authTabs)
            {
                authTabs->setCurrentIndex(0);
                if (registerUsernameEdit && loginUsernameEdit)
                {
                    loginUsernameEdit->setText(registerUsernameEdit->text().trimmed());
                }
            }
            pendingAuthRequestId.clear();
            pendingAuthType.clear();
        }
        return;
    }

}



void QtMusic::initWebSocket()
{
#ifdef HAVE_WEBSOCKETS
    if (!networkFeaturesEnabled())
    {
        return;
    }

    const QUrl wsUrl = QtMusicRuntime::webSocketUrl();
    if (!wsUrl.isValid() || wsUrl.host().isEmpty())
    {
        return;
    }

    wsClient = new WebSocketClient(this);

    wsUrlText = wsUrl.toString();

    connect(wsClient, &WebSocketClient::connected, this, [=]() {
        qInfo() << "WebSocket connected:" << wsUrl.toString();
    });

    connect(wsClient, &WebSocketClient::disconnected, this, [=]() {
        qWarning() << "WebSocket disconnected";
    });

    connect(wsClient, &WebSocketClient::healthReady, this, [=]() {
        qInfo() << "WebSocket health handshake ok";
    });

    connect(wsClient, &WebSocketClient::errorOccurred, this, [=](const QString& err) {
        qWarning() << "WebSocket error:" << err;
    });

    connect(wsClient, &WebSocketClient::messageReceived, this, &QtMusic::onWebSocketMessageReceived);

    wsClient->start(wsUrl);
#endif
}



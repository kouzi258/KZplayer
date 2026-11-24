#include "widgets/pageinsets.h"
#include "widgets/musiclineedit.h"
#include "musicassistantplugin.h"
#include "commandterminalpanel.h"
#include "feedbackterminalpanel.h"
#include "widgets/pagetransitioncontroller.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "music_commands/musiccommandclient.h"
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>

MusicAssistantPlugin::MusicAssistantPlugin(QObject* parent) : QObject(parent) {}
MusicAssistantPlugin::~MusicAssistantPlugin() { cleanup(); }
void MusicAssistantPlugin::setCore(IBasePlugin* core)
{
    m_core = core;
    m_coreObject = dynamic_cast<QObject*>(core);
}
IBasePlugin* MusicAssistantPlugin::core() const { return m_coreObject ? m_core : nullptr; }
IBaseEventBus* MusicAssistantPlugin::eventManager() const { return core() ? core()->eventManager() : nullptr; }
IDatabaseManager* MusicAssistantPlugin::databaseManager() const { return core() ? core()->databaseManager() : nullptr; }
ILogManager* MusicAssistantPlugin::logManager() const { return core() ? core()->logManager() : nullptr; }
IHttpClientManager* MusicAssistantPlugin::httpClientManager() const { return core() ? core()->httpClientManager() : nullptr; }
IConfigManager* MusicAssistantPlugin::configManager() const { return core() ? core()->configManager() : nullptr; }
IThemeManager* MusicAssistantPlugin::themeManager() const { return core() ? core()->themeManager() : nullptr; }

bool MusicAssistantPlugin::initialize()
{
    if (!m_page) buildPage();
    return m_client ? m_client->available() : createClient();
}

bool MusicAssistantPlugin::createClient()
{
    auto* provider = qobject_cast<IHostCapabilityProvider*>(m_coreObject.data());
    QObject* capability = provider ? provider->hostCapability(PluginCapabilities::MusicCommands) : nullptr;
    auto* client = new MusicCommandClient(capability, this);
    if (!client->available()) {
        delete client;
        return false;
    }
    m_client = client;
    if (m_feedback) m_feedback->clearEvents();
    connect(client, &MusicCommandClient::feedback, this, [this](const MusicCommandEvent& event) {
        if (m_command && event.phase == QStringLiteral("accepted"))
            m_command->appendMessage(QStringLiteral("已接收 · request=") + event.requestId);
        if (m_feedback) m_feedback->appendEvent(event);
    });
    connect(client, &MusicCommandClient::inputRejected, this, [this](const QString& error) {
        if (m_command) m_command->appendMessage(QStringLiteral("未发送：") + error);
        if (m_page) if (auto* status = m_page->findChild<QLabel*>(QStringLiteral("musicAssistantQuickStatus"))) {
            status->setText(error); status->show();
        }
    });
    connect(capability, &QObject::destroyed, client, [this] {
        refreshInput();
        if (m_command) m_command->appendMessage(QStringLiteral("宿主命令服务已关闭。"));
    });
    return true;
}

void MusicAssistantPlugin::releaseClient()
{
    if (m_client) {
        m_client->close();
        delete m_client.data();
    }
}

bool MusicAssistantPlugin::startPlugin()
{
    if (m_running) return true;
    if (!initialize()) return false;
    m_running = true;
    m_quiescing = false;
    if (themeManager()) {
        const QString owner = QStringLiteral("qt_music.music_assistant");
        themeManager()->registerWidget(owner, m_page);
        themeManager()->registerWidget(owner, m_command);
        themeManager()->registerWidget(owner, m_feedback);
    }
    refreshInput();
    return true;
}

bool MusicAssistantPlugin::stopPlugin()
{
    m_running = false;
    m_quiescing = false;
    releaseClient();
    if (m_command) m_command->hide();
    if (m_feedback) m_feedback->hide();
    refreshInput();
    return true;
}

void MusicAssistantPlugin::cleanup()
{
    stopPlugin();
    delete m_command.data();
    delete m_feedback.data();
    delete m_page.data();
}

QWidget* MusicAssistantPlugin::widget() const { return m_page; }
QIcon MusicAssistantPlugin::widgetIcon() const { return QIcon(QStringLiteral(":/images/music.png")); }

bool MusicAssistantPlugin::beginQuiesce(const QDeadlineTimer&)
{
    m_quiescing = true;
    refreshInput();
    return true;
}

int MusicAssistantPlugin::pendingOperationCount() const
{
    return m_client && m_client->available() ? m_client->pendingOperationCount() : 0;
}
void MusicAssistantPlugin::cancelPendingOperations() { if (m_client) m_client->cancel(); }

bool MusicAssistantPlugin::resumeAfterRollback()
{
    if (!m_page || !m_running) return false;
    if (!m_quiescing) return m_client && m_client->available();
    // Renew ownership after rollback; a closed runtime owner is never reopened.
    releaseClient();
    if (!createClient()) return false;
    m_quiescing = false;
    refreshInput();
    return true;
}

void MusicAssistantPlugin::refreshInput()
{
    const bool enabled = m_running && !m_quiescing && m_client && m_client->available();
    if (m_page) m_page->setEnabled(enabled);
    if (m_command) m_command->setAcceptingInput(enabled);
}

void MusicAssistantPlugin::buildPage()
{
    auto* page = new QWidget;
    page->setObjectName(QStringLiteral("musicAssistantPage"));
    page->setProperty("pluginPage", true);
    m_page = page;
    m_command = new CommandTerminalPanel(page);
    m_feedback = new FeedbackTerminalPanel(page);
    // Qt::Window children start hidden and closing them only hides the view.
    auto* layout = new QVBoxLayout(page);
    PageInsets::apply(page, 680);
    layout->addStretch(2);
    auto* eyebrow = new QLabel(QStringLiteral("音乐助手"), page);
    eyebrow->setProperty("textRole", QStringLiteral("eyebrow"));
    eyebrow->setAlignment(Qt::AlignCenter);
    layout->addWidget(eyebrow);
    auto* title = new QLabel(QStringLiteral("今天，想听些什么？"), page);
    title->setObjectName(QStringLiteral("assistantWelcome"));
    title->setProperty("textRole", QStringLiteral("title"));
    title->setAlignment(Qt::AlignCenter);
    layout->addWidget(title);
    auto* description = new QLabel(QStringLiteral("搜索曲库、控制播放，或整理你喜欢的歌。"), page);
    description->setWordWrap(true);
    description->setAlignment(Qt::AlignCenter);
    description->setProperty("textRole", QStringLiteral("secondary"));
    layout->addWidget(description);
    layout->addSpacing(12);
    auto* card = new QFrame(page);
    card->setObjectName(QStringLiteral("assistantCommandCard"));
    card->setProperty("surfaceRole", QStringLiteral("panel"));
    auto* composer = new QVBoxLayout(card);
    composer->setContentsMargins(24, 20, 24, 20);
    composer->setSpacing(16);
    auto* input = new MusicLineEdit(card);
    input->setObjectName(QStringLiteral("musicAssistantQuickInput"));
    input->setPlaceholderText(QStringLiteral("输入音乐命令，例如 /status"));
    input->setAccessibleName(QStringLiteral("快捷音乐命令"));
    composer->addWidget(input);
    auto* actions = new QHBoxLayout;
    auto* commands = new QPushButton(QStringLiteral("打开命令终端"), card);
    commands->setObjectName(QStringLiteral("musicAssistantOpenCommand"));
    commands->setProperty("quietAction", true);
    actions->addWidget(commands);
    actions->addStretch();
    auto* send = new QPushButton(QStringLiteral("发送"), card);
    send->setObjectName(QStringLiteral("musicAssistantQuickSend"));
    send->setProperty("primary", true);
    actions->addWidget(send);
    composer->addLayout(actions);
    auto* status = new QLabel(card);
    status->setObjectName(QStringLiteral("musicAssistantQuickStatus"));
    status->setProperty("textRole", QStringLiteral("secondary"));
    status->setWordWrap(true);
    status->hide();
    composer->addWidget(status);
    layout->addWidget(card);
    const auto submit = [this, input, status] {
        const QString command = input->text().trimmed();
        if (command.isEmpty() || !m_running || m_quiescing || !m_client) return;
        if (m_command) m_command->appendMessage(QStringLiteral("> ") + command.left(8192));
        status->hide();
        if (!m_client->submitText(command)) return;
        input->clear();
        if (m_feedback) { m_feedback->show(); m_feedback->raise(); }
    };
    connect(send, &QPushButton::clicked, this, submit);
    connect(input, &MusicLineEdit::submissionRequested, this, submit);
    auto* shortcuts = new QHBoxLayout;
    shortcuts->addStretch();
    for (const auto& item : {qMakePair(QStringLiteral("播放状态"), QStringLiteral("/status")),
                              qMakePair(QStringLiteral("命令帮助"), QStringLiteral("/help"))}) {
        auto* shortcut = new QPushButton(item.first, page);
        shortcuts->addWidget(shortcut);
        connect(shortcut, &QPushButton::clicked, input, [input, command=item.second] {
            input->setText(command); input->setFocus();
        });
    }
    auto* feedback = new QPushButton(QStringLiteral("查看执行反馈"), page);
    feedback->setObjectName(QStringLiteral("musicAssistantOpenFeedback"));
    shortcuts->addWidget(feedback);
    shortcuts->addStretch();
    layout->addLayout(shortcuts);
    auto* note = new QLabel(QStringLiteral("这里使用音乐命令。自然语言对话请打开桌宠聊天。"), page);
    note->setWordWrap(true);
    note->setAlignment(Qt::AlignCenter);
    note->setProperty("textRole", QStringLiteral("secondary"));
    layout->addWidget(note);
    layout->addStretch(3);
    PageTransitionController::watch(page);
    connect(commands, &QPushButton::clicked, this, [this] {
        if (!m_running || m_quiescing || !m_command) return;
        m_command->show(); m_command->raise(); m_command->activateWindow();
    });
    connect(feedback, &QPushButton::clicked, this, [this] {
        if (!m_running || m_quiescing || !m_feedback) return;
        m_feedback->show(); m_feedback->raise(); m_feedback->activateWindow();
    });
    connect(m_command, &CommandTerminalPanel::commandSubmitted, this, [this](const QString& text) {
        if (!m_running || m_quiescing || !m_client) return;
        if (m_command) m_command->appendMessage(QStringLiteral("> ") + text.left(8192));
        m_client->submitText(text);
    });
    connect(m_command, &CommandTerminalPanel::cancellationRequested, this, &MusicAssistantPlugin::cancelPendingOperations);
    refreshInput();
}

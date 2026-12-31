#include "widgets/pageinsets.h"
#include "widgets/musiclineedit.h"
#include "widgets/uimotion.h"
#include "musicassistantplugin.h"
#include "commandterminalpanel.h"
#include "feedbackterminalpanel.h"
#include "widgets/pagetransitioncontroller.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/IHostAssistantChat.h"
#include "interface/IHostAssistantSessions.h"
#include "interface/IHostMusicCommands.h"
#include "interface/PluginCapabilities.h"
#include "music_commands/musiccommandclient.h"
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QPainter>
#include <QVariantAnimation>
#include <cmath>

namespace {
void showReply(QPlainTextEdit* status, const QString& text)
{
    status->setPlainText(text);
    const auto lines = qBound(2, int(text.count('\n')) + 1, 6);
    status->setMaximumHeight(lines * status->fontMetrics().lineSpacing() + 16);
    status->verticalScrollBar()->setValue(0);
    status->show();
}

class AssistantWave final : public QWidget
{
public:
    explicit AssistantWave(QWidget* parent) : QWidget(parent)
    {
        setFixedSize(52, 44);
        m_wave.setObjectName(QStringLiteral("assistantInputWave"));
        m_wave.setDuration(620);
        m_wave.setStartValue(0.0);
        m_wave.setEndValue(1.0);
        connect(&m_wave, &QVariantAnimation::valueChanged, this, [this] {
            if (!UiMotion::enabled(this)) m_wave.stop();
            update();
        });
    }
    void pulse()
    {
        if (UiMotion::enabled(this) && m_wave.state() == QAbstractAnimation::Stopped)
            m_wave.start();
    }
protected:
    void hideEvent(QHideEvent* event) override
    {
        m_wave.stop();
        QWidget::hideEvent(event);
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(palette().color(QPalette::Highlight), 4.2, Qt::SolidLine, Qt::RoundCap));
        const qreal t = m_wave.state() == QAbstractAnimation::Running ? m_wave.currentValue().toReal() : 0;
        int x = 5;
        for (int half : {3, 9, 16, 7, 12, 6, 2}) {
            const auto phase = qBound(0.0, (t - (x - 5) * 0.010) / 0.56, 1.0);
            const auto pulse = std::pow(std::sin(3.14159265 * phase), 2);
            const qreal h = half + (half > 10 ? -8 : 8) * pulse;
            painter.drawLine(QPointF(x, 22 - h), QPointF(x, 22 + h));
            x += 7;
        }
    }
private:
    QVariantAnimation m_wave{this};
};
}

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
    auto* sessions = qobject_cast<IHostAssistantSessions*>(provider->hostCapability(PluginCapabilities::AssistantChat));
    if (sessions) m_chat = sessions->createPrivateChat();
    if (auto* chat = qobject_cast<IHostAssistantChat*>(m_chat.data())) {
        chat->observeChat(this, [this] { refreshChat(); });
        refreshChat();
    }
    if (m_feedback) m_feedback->clearEvents();
    connect(client, &MusicCommandClient::feedback, this, [this](const MusicCommandEvent& event) {
        if (m_command && event.phase == QStringLiteral("accepted"))
            m_command->appendMessage(QStringLiteral("已接收 · request=") + event.requestId);
        if (m_feedback) m_feedback->appendEvent(event);
    });
    connect(client, &MusicCommandClient::inputRejected, this, [this](const QString& error) {
        if (m_command) m_command->appendMessage(QStringLiteral("未发送：") + error);
        if (m_page) if (auto* status = m_page->findChild<QPlainTextEdit*>(QStringLiteral("musicAssistantQuickStatus"))) {
            showReply(status, error);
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
    m_waitingForReply = false;
    m_chatCursor = 0;
    if (m_page) {
        if (auto* send = m_page->findChild<QPushButton*>("musicAssistantQuickSend")) send->setText(tr("发送"));
        if (auto* status = m_page->findChild<QPlainTextEdit*>("musicAssistantQuickStatus")) {
            status->clear();
            status->hide();
        }
    }
    if (m_chat) {
        disconnect(m_chat, nullptr, this, nullptr);
        delete m_chat.data();
    }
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
    return (m_waitingForReply ? 1 : 0)
         + (m_client && m_client->available() ? m_client->pendingOperationCount() : 0);
}
void MusicAssistantPlugin::cancelPendingOperations()
{
    if (auto* chat = qobject_cast<IHostAssistantChat*>(m_chat.data())) chat->cancelReply();
    if (m_client) m_client->cancel();
}

void MusicAssistantPlugin::collectChatFeedback(bool local)
{
    auto* provider = qobject_cast<IHostCapabilityProvider*>(m_coreObject.data());
    auto* host = provider ? qobject_cast<IHostMusicCommands*>(
        provider->hostCapability(PluginCapabilities::MusicCommands)) : nullptr;
    if (!host || !m_feedback || !m_chat) return;
    // Only the private session created by this page. Never forward arguments,
    // result bodies, song references, model text or other sessions' history.
    const auto page = host->readFeedback(m_chat, m_chatCursor, 100);
    m_chatCursor = page.nextSequence;
    QHash<QString, QJsonObject> metadata;
    QList<MusicCommandEvent> events;
    for (auto event : page.events) {
        if (event.phase == "accepted") {
            metadata.insert(event.requestId, {
                {"command", event.data.value("command").toString()},
                {"provider", event.data.value("provider").toString()},
                {"route", local ? tr("本机识别") : tr("模型调用")}});
        }
        event.data = metadata.value(event.requestId);
        events.append(event);
    }
    m_feedback->appendEvents(events);
}

void MusicAssistantPlugin::refreshChat()
{
    auto* chat = qobject_cast<IHostAssistantChat*>(m_chat.data());
    if (!m_page || !chat) return;
    const auto state = chat->chatState();
    const auto samples = state.value("prompts").toArray();
    if (auto* input = m_page->findChild<MusicLineEdit*>("musicAssistantQuickInput")) {
        if (!input->property("hasSent").toBool())
            input->setPlaceholderText(samples.contains(QStringLiteral("把音量调到三十"))
                ? tr("把音量调到三十，再开单曲循环") : tr("想听什么，直接说"));
    }
    auto* note = m_page->findChild<QLabel*>("musicAssistantHint");
    if (note) note->setText(state.value("configured").toBool()
        ? tr("常用操作在本机执行，其他对话使用已配置的模型。")
        : tr("常用操作可离线使用。试试说“你能做什么”。"));
    for (int i = 0; i < 3; ++i) {
        auto* button = m_page->findChild<QPushButton*>("musicAssistantSample" + QString::number(i));
        if (!button) continue;
        button->setVisible(i < samples.size());
        if (i < samples.size()) {
            const auto example = samples.at(i).toString();
            button->setProperty("sample", example);
            button->setText(button->fontMetrics().elidedText(example, Qt::ElideRight, 128));
            button->setToolTip(example);
        }
    }
    auto* status = m_page->findChild<QPlainTextEdit*>("musicAssistantQuickStatus");
    auto* send = m_page->findChild<QPushButton*>("musicAssistantQuickSend");
    if (!status || !send || !m_waitingForReply) return;
    const bool busy = state.value("busy").toBool();
    send->setText(busy ? tr("停止") : tr("发送"));
    QString text = state.value("error").toString();
    if (text.isEmpty() && busy) text = state.value("status").toString();
    if (text.isEmpty() && !busy) {
        const auto history = chat->history();
        if (!history.isEmpty()) text = history.last().toObject().value("reply").toString();
    }
    if (!busy) {
        m_waitingForReply = false;
        collectChatFeedback(state.value("localTurn").toBool());
    }
    showReply(status, text.isEmpty() ? tr("正在处理…") : text);
}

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
    PageInsets::apply(page, 660);
    layout->addStretch(1);
    auto* title = new QLabel(QStringLiteral("音乐助手"), page);
    title->setObjectName(QStringLiteral("assistantWelcome"));
    title->setProperty("textRole", QStringLiteral("title"));
    auto* heading = new QHBoxLayout;
    heading->addStretch();
    auto* wave = new AssistantWave(page);
    heading->addWidget(wave);
    heading->addSpacing(6);
    heading->addWidget(title);
    heading->addStretch();
    layout->addLayout(heading);
    auto* description = new QLabel(QStringLiteral("想听什么，想怎么听，直接告诉我。"), page);
    description->setAlignment(Qt::AlignCenter);
    description->setWordWrap(true);
    description->setProperty("textRole", QStringLiteral("secondary"));
    layout->addWidget(description);
    layout->addSpacing(4);
    auto* card = new QFrame(page);
    card->setObjectName(QStringLiteral("assistantCommandCard"));
    card->setProperty("surfaceRole", QStringLiteral("panel"));
    auto* composer = new QVBoxLayout(card);
    composer->setContentsMargins(22, 14, 22, 14);
    composer->setSpacing(10);
    auto* input = new MusicLineEdit(card);
    input->setObjectName(QStringLiteral("musicAssistantQuickInput"));
    input->setPlaceholderText(QStringLiteral("输入 /help 查看命令"));
    input->setAccessibleName(QStringLiteral("快捷音乐命令"));
    connect(input, &QLineEdit::textChanged, wave, [wave](const QString& value) {
        if (!value.isEmpty()) wave->pulse();
    });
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
    send->setMinimumWidth(90);
    actions->addWidget(send);
    composer->addLayout(actions);
    auto* status = new QPlainTextEdit(card);
    status->setObjectName(QStringLiteral("musicAssistantQuickStatus"));
    status->setAccessibleName(tr("助手回复"));
    status->setReadOnly(true);
    status->setFrameShape(QFrame::NoFrame);
    status->setMinimumHeight(52);
    status->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    status->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    status->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    status->setStyleSheet("QPlainTextEdit#musicAssistantQuickStatus { background: transparent; border: none; padding: 0; }");
    status->hide();
    composer->addWidget(status);
    layout->addWidget(card);
    const auto submit = [this, input, status] {
        const QString command = input->text().trimmed();
        if (command.isEmpty() || !m_running || m_quiescing || !m_client || m_waitingForReply) return;
        if (!command.startsWith('/')) {
            auto* chat = qobject_cast<IHostAssistantChat*>(m_chat.data());
            QString error;
            if (!chat || !chat->sendMessage(command, &error)) {
                showReply(status, error.isEmpty() ? tr("当前只有命令终端可用，请输入 /help。") : error);
                return;
            }
            m_waitingForReply = true;
            input->setProperty("hasSent", true);
            input->setPlaceholderText(tr("继续说，或选择下面的示例"));
            input->clear();
            refreshChat();
            return;
        }
        if (m_command) m_command->appendMessage(QStringLiteral("> ") + command.left(8192));
        status->hide();
        if (!m_client->submitText(command)) return;
        input->clear();
        if (m_feedback) { m_feedback->show(); m_feedback->raise(); }
    };
    connect(send, &QPushButton::clicked, this, [this, submit] {
        if (!m_waitingForReply) { submit(); return; }
        if (auto* chat = qobject_cast<IHostAssistantChat*>(m_chat.data())) chat->cancelReply();
    });
    connect(input, &MusicLineEdit::submissionRequested, this, submit);
    auto* shortcuts = new QHBoxLayout;
    shortcuts->addStretch();
    int sampleIndex = 0;
    for (const auto& item : {qMakePair(QStringLiteral("播放状态"), QStringLiteral("/status")),
                              qMakePair(QStringLiteral("命令帮助"), QStringLiteral("/help")),
                              qMakePair(QString(), QString())}) {
        auto* shortcut = new QPushButton(item.first, page);
        shortcut->setObjectName("musicAssistantSample" + QString::number(sampleIndex++));
        shortcut->setProperty("sample", item.second);
        if (item.second.isEmpty()) shortcut->hide();
        shortcuts->addWidget(shortcut);
        connect(shortcut, &QPushButton::clicked, input, [input, shortcut] {
            input->setText(shortcut->property("sample").toString()); input->setFocus();
        });
    }
    auto* feedback = new QPushButton(QStringLiteral("查看执行反馈"), page);
    feedback->setObjectName(QStringLiteral("musicAssistantOpenFeedback"));
    shortcuts->addWidget(feedback);
    shortcuts->addStretch();
    layout->addLayout(shortcuts);
    auto* note = new QLabel(QStringLiteral("输入 /help 查看可用命令。"), page);
    note->setObjectName(QStringLiteral("musicAssistantHint"));
    note->setAlignment(Qt::AlignCenter);
    note->setWordWrap(true);
    note->setProperty("textRole", QStringLiteral("secondary"));
    layout->addWidget(note);
    layout->addStretch(2);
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

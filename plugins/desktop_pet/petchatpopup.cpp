#include "petchatpopup.h"
#include "petchatbubble.h"
#include "interface/IHostAssistantChat.h"
#include "interface/IHostAssistantPresence.h"
#include "music_commands/musiccommandclient.h"
#include "music_commands/musiccommandcatalog.h"
#include "widgets/musiclineedit.h"
#include "widgets/pagetransitioncontroller.h"

#include <QCloseEvent>
#include <QGuiApplication>
#include <QHash>
#include <QHideEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPlainTextEdit>
#include <QLabel>
#include <QPushButton>
#include <QPropertyAnimation>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

namespace {
QString feedbackText(const MusicCommandEvent& event)
{
    if (event.outcome == QStringLiteral("cancelled")) return QStringLiteral("命令已取消。");
    if (event.outcome != QStringLiteral("succeeded")) return musicCommandErrorText(event.code);
    if (event.data.contains(QStringLiteral("commands"))) {
        QStringList lines{QStringLiteral("当前可用命令：")};
        for (const auto& value : event.data.value(QStringLiteral("commands")).toArray()) {
            const auto command = value.toObject();
            lines.append(QStringLiteral("/%1 — %2").arg(command.value(QStringLiteral("name")).toString(),
                command.value(QStringLiteral("description")).toString()));
        }
        return lines.join(QLatin1Char('\n'));
    }
    const QString state = event.data.value(QStringLiteral("state")).toString().toLower();
    const QHash<QString, QString> labels{
        {QStringLiteral("empty"), QStringLiteral("尚未选择歌曲")},
        {QStringLiteral("idle"), QStringLiteral("未播放")},
        {QStringLiteral("resolving"), QStringLiteral("正在查找音源")},
        {QStringLiteral("recovering"), QStringLiteral("正在恢复播放")},
        {QStringLiteral("unavailable"), QStringLiteral("播放器暂不可用")},
        {QStringLiteral("stopped"), QStringLiteral("已停止")},
        {QStringLiteral("opening"), QStringLiteral("正在打开")},
        {QStringLiteral("buffering"), QStringLiteral("正在缓冲")},
        {QStringLiteral("playing"), QStringLiteral("正在播放")},
        {QStringLiteral("paused"), QStringLiteral("已暂停")},
        {QStringLiteral("failed"), QStringLiteral("播放失败")},
        {QStringLiteral("ended"), QStringLiteral("播放结束")}};
    QStringList lines{QStringLiteral("播放状态：%1").arg(labels.value(state, state.isEmpty() ? QStringLiteral("未知") : state))};
    const QString title = event.data.value(QStringLiteral("title")).toString();
    const QString artist = event.data.value(QStringLiteral("artist")).toString();
    if (!title.isEmpty()) lines.append(title);
    if (!artist.isEmpty()) lines.append(artist);
    return lines.join(QLatin1Char('\n'));
}
}

PetChatPopup::PetChatPopup(QWidget* parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
    setObjectName(QStringLiteral("petChatPopup"));
    setWindowTitle(QStringLiteral("鲸鱼娘 · 音乐助手"));
    setAttribute(Qt::WA_QuitOnClose, false);
    setAutoFillBackground(true);
    // An independent desktop surface must stay opaque even in scene themes.
    setStyleSheet(QStringLiteral(
        "QWidget#petChatPopup { background: palette(window); color: palette(window-text);"
        " border: 1px solid palette(mid); border-radius: 14px; }"));
    setFixedWidth(410);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(10);
    auto* header = new QHBoxLayout;
    auto* title = new QLabel(QStringLiteral("小汐 · 鲸鱼娘"), this);
    title->setProperty("textRole", QStringLiteral("subtitle"));
    header->addWidget(title, 1);
    auto* closeButton = new QPushButton(QStringLiteral("关闭"), this);
    closeButton->setObjectName(QStringLiteral("petChatClose"));
    closeButton->setAccessibleName(QStringLiteral("关闭聊天输入框"));
    header->addWidget(closeButton);
    connect(closeButton, &QPushButton::clicked, this, &QWidget::close);
    layout->addLayout(header);
    m_conversation = new QScrollArea(this);
    m_conversation->setObjectName(QStringLiteral("petChatConversation"));
    m_conversation->setWidgetResizable(true);
    m_conversation->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_conversation->setFrameShape(QFrame::NoFrame);
    m_conversation->setFixedHeight(340);
    m_conversation->setAccessibleName(QStringLiteral("与小汐的聊天记录"));
    layout->addWidget(m_conversation);
    m_feedback = new QLabel(QStringLiteral("可以和我聊聊天，也可以让我帮你找歌～"), this);
    m_feedback->setObjectName(QStringLiteral("petChatFeedback"));
    m_feedback->setTextFormat(Qt::PlainText);
    m_feedback->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_feedback->setWordWrap(true);
    m_feedback->setMaximumHeight(72);
    m_feedback->setProperty("textRole", QStringLiteral("secondary"));
    layout->addWidget(m_feedback);
    m_details = new QPlainTextEdit(this);
    m_details->setObjectName(QStringLiteral("petChatDetails"));
    m_details->setReadOnly(true);
    m_details->setFixedHeight(180);
    m_details->setAccessibleName(QStringLiteral("命令结果，可复制引用"));
    m_details->hide();
    layout->addWidget(m_details);
    m_cancel = new QPushButton(QStringLiteral("停止本轮回复"),this);
    m_cancel->setObjectName(QStringLiteral("petChatCancel"));
    m_cancel->hide();
    connect(m_cancel,&QPushButton::clicked,this,[this] { if (auto* chat = assistant()) chat->cancelReply(); });
    layout->addWidget(m_cancel);
    auto* row = new QHBoxLayout;
    m_input = new MusicLineEdit(this);
    m_input->setObjectName(QStringLiteral("petChatInput"));
    m_input->setAccessibleName(QStringLiteral("给音乐助手的消息或命令"));
    m_input->setPlaceholderText(QStringLiteral("聊点什么，试试“打开本地视频”"));
    m_input->setToolTip(QStringLiteral("可以说：播放视频 + 链接或文件路径、暂停视频、继续视频、停止视频。输入 /help 查看命令。"));
    m_input->setMaxLength(8192);
    row->addWidget(m_input, 1);
    auto* send = new QPushButton(QStringLiteral("发送"), this);
    send->setObjectName(QStringLiteral("petChatSend"));
    send->setMinimumHeight(40);
    send->setProperty("primary",true);
    closeButton->setProperty("quietAction",true);
    row->addWidget(send);
    layout->addLayout(row);
    setFocusProxy(m_input);
    connect(m_input, &MusicLineEdit::submissionRequested, this, [this] { submit(); });
    connect(m_input, &MusicLineEdit::escapePressed, this, &QWidget::close);
    connect(send, &QPushButton::clicked, this, &PetChatPopup::submit);
    if (parentWidget()) parentWidget()->installEventFilter(this);
    refreshChat();
    PageTransitionController::watch(this);
}

PetChatPopup::~PetChatPopup() { setAssistantCapabilityObject(nullptr); closeClient(); }

bool PetChatPopup::requestIdleHeartbeat()
{
    if (!parentWidget() || !parentWidget()->isVisible()) return false;
    auto* presence = qobject_cast<IHostAssistantPresence*>(m_assistantCapability.data());
    return presence && presence->sendIdleHeartbeat();
}

void PetChatPopup::cancelIdleHeartbeat()
{
    if (auto* presence = qobject_cast<IHostAssistantPresence*>(m_assistantCapability.data()))
        presence->cancelIdleHeartbeat();
}

void PetChatPopup::shakeAttention(QWidget* target)
{
    if (!target || !target->isVisible()) return;
    auto* screen = QGuiApplication::screenAt(target->frameGeometry().center());
    if (!screen) screen = QGuiApplication::primaryScreen();
    const QPoint origin = target->pos();
    const QRect area = screen ? screen->availableGeometry() : QRect(origin, target->size());
    auto* shake = new QPropertyAnimation(target, "pos", target);
    shake->setObjectName("petAttentionShake");
    shake->setDuration(480);
    shake->setStartValue(origin);
    for (int i = 1; i < 8; ++i) {
        const int offset = (i % 2 ? 1 : -1) * (i < 5 ? 4 : 2);
        shake->setKeyValueAt(i / 8.0, QPoint(qBound(area.left(), origin.x()+offset,
            qMax(area.left(), area.right()-target->width()+1)), origin.y()));
    }
    shake->setEndValue(origin);
    shake->start(QAbstractAnimation::DeleteWhenStopped);
}

IHostAssistantChat* PetChatPopup::assistant() const
{
    return m_assistantCapability ? qobject_cast<IHostAssistantChat*>(m_assistantCapability.data()) : nullptr;
}

void PetChatPopup::setAssistantCapabilityObject(QObject* capability)
{
    if (m_assistantCapability == capability) return;
    disconnect(m_chatObservation);
    disconnect(m_assistantDestruction);
    if (auto* previous = assistant()) previous->cancelReply();
    m_assistantCapability = capability;
    m_initialRefresh = true;
    m_renderedHistory.clear();
    if (auto* chat = assistant()) {
        m_chatObservation = chat->observeChat(this,[this] { refreshChat(); });
        m_assistantDestruction = connect(capability,&QObject::destroyed,this,[this] { refreshChat(); });
    }
    refreshChat();
    QTimer::singleShot(0,this,&PetChatPopup::showStartupGreeting);
}

void PetChatPopup::refreshChat()
{
    auto* chat = assistant();
    const QJsonArray turns = chat ? chat->history() : QJsonArray();
    const QJsonObject state = chat ? chat->chatState() : QJsonObject();
    m_chatBusy = state.value("busy").toBool();
    const QJsonObject greeting = state.value("greeting").toObject();
    const QByteArray rendered = QJsonDocument(QJsonObject{{"turns",turns},{"greeting",greeting}})
                                    .toJson(QJsonDocument::Compact);
    if (rendered != m_renderedHistory) {
        m_renderedHistory = rendered;
        auto* content = new QWidget;
        auto* rows = new QVBoxLayout(content);
        rows->setContentsMargins(2,4,2,4);
        rows->setSpacing(12);
        rows->setSizeConstraint(QLayout::SetMinAndMaxSize);
        if (!greeting.value("reply").toString().isEmpty()) rows->addWidget(new PetChatBubble(
            greeting.value("reply").toString(),greeting.value("emotion").toString(),false,content),0,Qt::AlignLeft);
        else if (turns.isEmpty()) rows->addWidget(new PetChatBubble(
            QStringLiteral("嗨，我是小汐～想听歌，还是想跟我聊聊今天的事？"),"happy",false,content),0,Qt::AlignLeft);
        for (const auto& value : turns) {
            const auto turn = value.toObject();
            const bool heartbeat = turn.value("kind") == "heartbeat";
            if (heartbeat && turn.value("state") != "complete") continue;
            if (!heartbeat)
                rows->addWidget(new PetChatBubble(turn.value("user").toString(),"none",true,content),0,Qt::AlignRight);
            if (!turn.value("reply").toString().isEmpty()) rows->addWidget(new PetChatBubble(
                turn.value("reply").toString(),turn.value("emotion").toString(),false,content),0,Qt::AlignLeft);
        }
        rows->addStretch();
        const int oldPosition = m_conversation->verticalScrollBar()->value();
        const bool atBottom = oldPosition >= m_conversation->verticalScrollBar()->maximum()-24;
        m_conversation->setWidget(content);
        QTimer::singleShot(0,this,[this,atBottom,oldPosition] {
            auto* bar = m_conversation->verticalScrollBar();
            bar->setValue(atBottom ? bar->maximum() : oldPosition);
        });
    }
    m_cancel->setVisible(state.value("busy").toBool());
    if (!chat) m_feedback->setText(QStringLiteral("当前宿主未提供 AI 聊天。仍可输入 /help 使用音乐命令。"));
    else if (!state.value("writable").toBool()) m_feedback->setText(QStringLiteral("聊天记录处于只读状态，请检查用户数据目录。"));
    else if (!state.value("error").toString().isEmpty()) m_feedback->setText(state.value("error").toString());
    else if (state.value("busy").toBool()) m_feedback->setText(state.value("status").toString());
    else if (!state.value("configured").toBool() && state.value("localTools").toBool())
        m_feedback->setText(QStringLiteral("可直接说“快进半分钟”或“你能做什么”。自由聊天需要模型密钥。"));
    else if (!state.value("configured").toBool()) m_feedback->setText(QStringLiteral("配置用户环境变量 TalkModel Api 后即可聊天。"));
    else m_feedback->setText(QStringLiteral("显示本次启动的对话 · 以往聊天仍保留为记忆"));
    if (!turns.isEmpty()) {
        const auto last = turns.last().toObject();
        const auto id = last.value("id").toString();
        if (last.value("state") == "complete" && id != m_lastReplyId) {
            m_lastReplyId = id;
            if (!m_initialRefresh) {
                const auto text = last.value("reply").toString();
                const auto emotion = last.value("emotion").toString();
                const bool bubble = last.value("bubble").toBool();
                const bool heartbeat = last.value("kind") == "heartbeat";
                emit replyArrived(text,emotion,bubble);
                emit actionRequested(last.value("action").toString("none"), heartbeat);
                if (!isVisible() && (bubble || heartbeat) && parentWidget() && parentWidget()->isVisible())
                    showReplyToast(text,emotion);
                if (heartbeat) shakeAttention(isVisible() ? this : m_replyToast.data());
            }
        }
    }
    m_initialRefresh = false;
    adjustSize();
}

bool PetChatPopup::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && event->type() == QEvent::Show)
        QTimer::singleShot(0,this,&PetChatPopup::showStartupGreeting);
    return QWidget::eventFilter(watched,event);
}

void PetChatPopup::showStartupGreeting()
{
    auto* chat = assistant();
    if (!chat || !parentWidget() || !parentWidget()->isVisible() ||
        m_assistantCapability->property("_qtmusic_pet_greeted").toBool()) return;
    const auto greeting = chat->chatState().value("greeting").toObject();
    const auto text = greeting.value("reply").toString();
    if (text.isEmpty()) return;
    // The host instance survives plugin reloads and visibility toggles. Only a new host startup
    // resets this UI delivery marker; greeting text is never sent as a fake user message.
    m_assistantCapability->setProperty("_qtmusic_pet_greeted",true);
    if (isVisible() || !chat->history().isEmpty()) return;
    const auto emotion = greeting.value("emotion").toString();
    emit replyArrived(text,emotion,true);
    showReplyToast(text,emotion);
}

void PetChatPopup::showReplyToast(const QString& text, const QString& emotion)
{
    delete m_replyToast.data();
    auto* toast = new QWidget(this,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|Qt::WindowDoesNotAcceptFocus);
    m_replyToast = toast;
    toast->setObjectName("petReplyToast");
    toast->setAttribute(Qt::WA_ShowWithoutActivating);
    toast->setAttribute(Qt::WA_TranslucentBackground);
    toast->setAttribute(Qt::WA_QuitOnClose,false);
    auto* outer = new QVBoxLayout(toast);
    outer->setContentsMargins(0,0,0,0);
    auto* card = new QFrame(toast);
    card->setObjectName(QStringLiteral("petReplyCard"));
    card->setStyleSheet(QStringLiteral("QFrame#petReplyCard { background: palette(base);"
                                       " border: 1px solid palette(mid); border-radius: 16px; }"));
    outer->addWidget(card);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(14,12,14,12);
    layout->setSpacing(8);
    auto* header = new QHBoxLayout;
    auto* title = new QLabel(QStringLiteral("小汐的消息"), card);
    title->setProperty("textRole", QStringLiteral("secondary"));
    header->addWidget(title, 1);
    auto* dismiss = new QPushButton(QStringLiteral("关闭"), card);
    dismiss->setObjectName("petReplyClose");
    dismiss->setProperty("quietAction", true);
    dismiss->setAccessibleName(QStringLiteral("关闭小汐的消息"));
    connect(dismiss,&QPushButton::clicked,toast,&QWidget::hide);
    header->addWidget(dismiss);
    layout->addLayout(header);
    const QRect anchor = parentWidget()->frameGeometry();
    auto* screen = QGuiApplication::screenAt(anchor.center());
    if (!screen) screen = QGuiApplication::primaryScreen();
    auto* scroll = new QScrollArea(toast);
    scroll->setObjectName("petReplyScroll");
    scroll->setAccessibleName(QStringLiteral("小汐的完整回复，可滚动查看"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral("QScrollArea#petReplyScroll { background: transparent; }"));
    scroll->viewport()->setAutoFillBackground(false);
    auto* bubble = new PetChatBubble(text,emotion,false);
    bubble->setProperty("toastPresentation", true);
    if (auto* portrait = bubble->findChild<QLabel*>(QStringLiteral("petChatExpression"))) {
        portrait->setPixmap(portrait->pixmap().scaled(36,36,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        portrait->setFixedSize(36,36);
    }
    scroll->setWidget(bubble);
    bubble->setAutoFillBackground(false);
    layout->addWidget(scroll);
    auto* buttons = new QHBoxLayout;
    auto* continueChat = new QPushButton(QStringLiteral("继续聊"),toast);
    continueChat->setToolTip(QStringLiteral("查看完整对话"));
    continueChat->setProperty("quietAction", true);
    buttons->addStretch();
    buttons->addWidget(continueChat);
    layout->addLayout(buttons);
    connect(continueChat,&QPushButton::clicked,this,[this] {
        if (m_replyToast) m_replyToast->hide();
        if (parentWidget()) openNear(parentWidget()->frameGeometry());
    });
    toast->ensurePolished();
    bubble->layout()->activate();
    const int contentHeight = bubble->sizeHint().height();
    const int availableHeight = screen ? screen->availableGeometry().height() : 600;
    const int maximumHeight = qMax(80,qMin(320,availableHeight-buttons->sizeHint().height()-header->sizeHint().height()-56));
    scroll->setFixedSize(bubble->width()+scroll->verticalScrollBar()->sizeHint().width(),
                         qMin(contentHeight,maximumHeight));
    toast->adjustSize();
    if (screen) {
        const QRect area = screen->availableGeometry();
        setFixedWidth(qMin(410,qMax(300,area.width()-24)));
        m_conversation->setFixedHeight(qBound(160,area.height()-280-(m_details->isVisible()?180:0),340));
        adjustSize();
        const int desiredX = anchor.right()+8;
        const int x = desiredX+toast->width()<=area.right() ? desiredX : anchor.left()-toast->width()-8;
        toast->move(qBound(area.left(),x,qMax(area.left(),area.right()-toast->width()+1)),
                    qBound(area.top(),anchor.top(),qMax(area.top(),area.bottom()-toast->height()+1)));
    }
    toast->show();
    // Long replies remain available until dismissed, so users can finish scrolling.
    if (contentHeight <= maximumHeight && text.size() <= 240)
        QTimer::singleShot(12000,toast,&QWidget::hide);
}

void PetChatPopup::setCapabilityObject(QObject* capability)
{
    if (m_capability == capability) return;
    closeClient();
    m_capability = capability;
    if (isVisible()) ensureClient();
}

void PetChatPopup::ensureClient()
{
    if (m_client) return;
    m_details->clear();
    m_details->hide();
    m_client = new MusicCommandClient(m_capability, this);
    connect(m_client, &MusicCommandClient::inputRejected, this, [this](const QString& error) {
        m_feedback->setText(error);
        adjustSize();
    });
    connect(m_client, &MusicCommandClient::feedback, this, [this](const MusicCommandEvent& event) {
        if (event.phase != QStringLiteral("completed")) return;
        const bool structured = !event.data.isEmpty() && !event.data.contains(QStringLiteral("state"));
        m_details->setVisible(structured);
        if (structured) {
            m_details->setPlainText(QString::fromUtf8(QJsonDocument(event.data).toJson(QJsonDocument::Indented)));
            m_feedback->setText(event.outcome == QStringLiteral("partial")
                ? QStringLiteral("部分操作完成，请查看逐项结果。")
                : event.outcome == QStringLiteral("succeeded")
                    ? QStringLiteral("命令已完成。可复制结果中的引用继续操作。")
                    : feedbackText(event));
        } else m_feedback->setText(feedbackText(event).left(2000));
        adjustSize();
    });
}

void PetChatPopup::closeClient()
{
    if (!m_client) return;
    m_client->close();
    delete m_client;
    m_client = nullptr;
}

void PetChatPopup::submit()
{
    const QString text = m_input->text().trimmed();
    if (text.isEmpty()) return;
    if (!text.startsWith(QLatin1Char('/'))) {
        QString error;
        auto* chat = assistant();
        if (chat && chat->sendMessage(text,&error)) {
            m_input->clear();
            m_details->hide();
        } else m_feedback->setText(chat ? error : QStringLiteral("当前宿主未提供 AI 聊天，消息尚未发送。"));
        adjustSize();
        return;
    }
    ensureClient();
    if (!m_client->available()) {
        m_feedback->setText(QStringLiteral("当前宿主未提供音乐命令通道，请使用支持音乐助手的播放器版本。"));
        adjustSize();
        return;
    }
    if (m_client->submitText(text)) {
        m_input->clear();
        m_feedback->setText(QStringLiteral("命令已提交，等待执行反馈…"));
    }
    m_input->setFocus(Qt::OtherFocusReason);
    adjustSize();
}

void PetChatPopup::openNear(const QRect& anchor)
{
    if (m_replyToast) m_replyToast->hide();
    ensureClient();
    adjustSize();
    QScreen* screen = QGuiApplication::screenAt(anchor.center());
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (screen) {
        const QRect area = screen->availableGeometry();
        const int desiredY = anchor.top() - height() - 8;
        const int y = desiredY >= area.top() ? desiredY : anchor.bottom() + 8;
        move(qBound(area.left(), anchor.center().x() - width() / 2, qMax(area.left(), area.right() - width() + 1)),
             qBound(area.top(), y, qMax(area.top(), area.bottom() - height() + 1)));
    }
    show();
    raise();
    activateWindow();
    m_input->setFocus(Qt::OtherFocusReason);
}

void PetChatPopup::shutdown()
{
    if (auto* chat = assistant()) chat->cancelReply();
    if (m_replyToast) m_replyToast->hide();
    closeClient();
    hide();
}

void PetChatPopup::hideEvent(QHideEvent* event)
{
    closeClient();
    QWidget::hideEvent(event);
}

void PetChatPopup::closeEvent(QCloseEvent* event)
{
    hide();
    event->accept();
}

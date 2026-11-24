#include "widgets/pageinsets.h"
#include "commandterminalpanel.h"
#include "widgets/musiclineedit.h"
#include "widgets/pagetransitioncontroller.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

CommandTerminalPanel::CommandTerminalPanel(QWidget* parent)
    : QWidget(parent, Qt::Window)
{
    setObjectName(QStringLiteral("musicAssistantCommandTerminal"));
    setWindowTitle(QStringLiteral("音乐助手 · 命令终端"));
    setProperty("pluginPage", true);
    resize(640, 400);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(14);
    PageInsets::apply(this);
    auto* title = new QLabel(QStringLiteral("命令终端"),this);
    title->setProperty("textRole",QStringLiteral("title"));
    layout->addWidget(title);
    auto* hint = new QLabel(QStringLiteral("输入 /help 查看命令，或 /status 查询播放器。按 Enter 发送。"), this);
    hint->setTextFormat(Qt::PlainText);
    hint->setWordWrap(true);
    hint->setProperty("textRole",QStringLiteral("secondary"));
    layout->addWidget(hint);
    m_history = new QPlainTextEdit(this);
    m_history->setObjectName(QStringLiteral("musicAssistantCommandHistory"));
    m_history->setReadOnly(true);
    m_history->setMaximumBlockCount(300);
    m_history->setAccessibleName(QStringLiteral("命令发送记录"));
    layout->addWidget(m_history, 1);
    auto* row = new QHBoxLayout;
    m_input = new MusicLineEdit(this);
    m_input->setObjectName(QStringLiteral("musicAssistantCommandInput"));
    m_input->setPlaceholderText(QStringLiteral("/status"));
    m_input->setAccessibleName(QStringLiteral("音乐命令"));
    m_send = new QPushButton(QStringLiteral("发送"), this);
    m_send->setObjectName(QStringLiteral("musicAssistantCommandSend"));
    m_send->setProperty("primary",true);
    row->addWidget(m_input, 1);
    row->addWidget(m_send);
    layout->addLayout(row);
    m_cancel = new QPushButton(QStringLiteral("取消待执行命令"), this);
    m_cancel->setProperty("quietAction",true);
    m_cancel->setObjectName(QStringLiteral("musicAssistantCommandCancel"));
    layout->addWidget(m_cancel,0,Qt::AlignLeft);
    PageTransitionController::watch(this);
    const auto send = [this] {
        if (!m_input->isEnabled()) return;
        const QString text = m_input->text();
        if (text.trimmed().isEmpty()) return;
        emit commandSubmitted(text);
    };
    connect(m_send, &QPushButton::clicked, this, send);
    connect(m_input, &MusicLineEdit::submissionRequested, this, send);
    connect(m_cancel, &QPushButton::clicked, this, &CommandTerminalPanel::cancellationRequested);
}

void CommandTerminalPanel::setAcceptingInput(bool accepting)
{
    m_input->setEnabled(accepting);
    m_send->setEnabled(accepting);
    m_cancel->setEnabled(accepting);
}

void CommandTerminalPanel::appendMessage(const QString& message)
{
    m_history->appendPlainText(message);
}

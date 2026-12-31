#include "widgets/pageinsets.h"
#include "feedbackterminalpanel.h"
#include "widgets/musiclineedit.h"
#include "widgets/pagetransitioncontroller.h"
#include <QComboBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QPlainTextEdit>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>
#include <QScrollBar>

FeedbackTerminalPanel::FeedbackTerminalPanel(QWidget* parent)
    : QWidget(parent, Qt::Window)
{
    setObjectName(QStringLiteral("musicAssistantFeedbackTerminal"));
    setWindowTitle(QStringLiteral("音乐助手 · 反馈终端"));
    setProperty("pluginPage", true);
    resize(760, 480);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(14);
    PageInsets::apply(this);
    auto* title = new QLabel(QStringLiteral("执行反馈"),this);
    title->setProperty("textRole",QStringLiteral("title"));
    layout->addWidget(title);
    auto* hint = new QLabel(QStringLiteral("保留本页最近 500 条事件。对话只显示工具名、来源和执行结果，手动命令可查看详细数据。"), this);
    hint->setTextFormat(Qt::PlainText);
    hint->setWordWrap(true);
    hint->setProperty("textRole",QStringLiteral("secondary"));
    layout->addWidget(hint);
    auto* filters = new QHBoxLayout;
    m_sequence = new MusicLineEdit(this);
    m_sequence->setObjectName(QStringLiteral("musicAssistantSequenceFilter"));
    m_sequence->setPlaceholderText(QStringLiteral("最小序列号"));
    m_sequence->setAccessibleName(QStringLiteral("最小序列号"));
    m_sequence->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{0,20}")), m_sequence));
    m_sequence->setMaximumWidth(155);
    m_request = new MusicLineEdit(this);
    m_request->setObjectName(QStringLiteral("musicAssistantRequestFilter"));
    m_request->setPlaceholderText(QStringLiteral("按请求 ID 筛选"));
    m_request->setAccessibleName(QStringLiteral("请求 ID 筛选"));
    m_phase = new QComboBox(this);
    m_phase->setObjectName(QStringLiteral("musicAssistantPhaseFilter"));
    m_phase->setAccessibleName(QStringLiteral("反馈阶段"));
    m_phase->addItem(QStringLiteral("全部阶段"), QString());
    m_phase->addItem(QStringLiteral("已接收"), QStringLiteral("accepted"));
    m_phase->addItem(QStringLiteral("已完成"), QStringLiteral("completed"));
    m_outcome = new QComboBox(this);
    m_outcome->setObjectName(QStringLiteral("musicAssistantOutcomeFilter"));
    m_outcome->setAccessibleName(QStringLiteral("执行结果"));
    m_outcome->addItem(QStringLiteral("全部结果"), QString());
    m_outcome->addItem(QStringLiteral("成功"), QStringLiteral("succeeded"));
    m_outcome->addItem(QStringLiteral("失败"), QStringLiteral("failed"));
    m_outcome->addItem(QStringLiteral("已取消"), QStringLiteral("cancelled"));
    m_outcome->addItem(QStringLiteral("超时"), QStringLiteral("timed_out"));
    m_outcome->addItem(QStringLiteral("被新操作替代"), QStringLiteral("superseded"));
    m_outcome->addItem(QStringLiteral("部分完成"), QStringLiteral("partial"));
    m_request->setClearButtonEnabled(true);
    layout->addWidget(m_request);
    filters->addWidget(m_sequence);
    filters->addWidget(m_phase);
    filters->addWidget(m_outcome);
    filters->addStretch();
    layout->addLayout(filters);
    m_output = new QPlainTextEdit(this);
    m_output->setObjectName(QStringLiteral("musicAssistantFeedbackOutput"));
    m_output->setAccessibleName(QStringLiteral("结构化命令反馈"));
    m_output->setReadOnly(true);
    layout->addWidget(m_output, 1);
    PageTransitionController::watch(this);
    connect(m_sequence, &QLineEdit::textChanged, this, &FeedbackTerminalPanel::renderEvents);
    connect(m_request, &QLineEdit::textChanged, this, &FeedbackTerminalPanel::renderEvents);
    connect(m_phase, &QComboBox::currentIndexChanged, this, &FeedbackTerminalPanel::renderEvents);
    connect(m_outcome, &QComboBox::currentIndexChanged, this, &FeedbackTerminalPanel::renderEvents);
}

void FeedbackTerminalPanel::appendEvent(const MusicCommandEvent& event)
{
    appendEvents({event});
}

void FeedbackTerminalPanel::appendEvents(const QList<MusicCommandEvent>& events)
{
    if (events.isEmpty()) return;
    m_events.append(events);
    while (m_events.size() > 500) m_events.removeFirst();
    renderEvents();
}

void FeedbackTerminalPanel::clearEvents()
{
    m_events.clear();
    renderEvents();
}

void FeedbackTerminalPanel::renderEvents()
{
    const QString requestFilter = m_request->text().trimmed();
    const QString phase = m_phase->currentData().toString();
    const QString outcome = m_outcome->currentData().toString();
    const quint64 minimum = m_sequence->text().toULongLong();
    QStringList rows;
    for (const auto& event : m_events) {
        if (event.sequence < minimum || (!phase.isEmpty() && event.phase != phase)
            || (!outcome.isEmpty() && event.outcome != outcome)
            || (!requestFilter.isEmpty() && !event.requestId.contains(requestFilter))) continue;
        rows.append(QStringLiteral("#%1  request=%2  turn=%3\nphase=%4  outcome=%5  code=%6\n%7")
            .arg(event.sequence).arg(event.requestId, event.turnId, event.phase, event.outcome, event.code,
                QString::fromUtf8(QJsonDocument(event.data).toJson(QJsonDocument::Indented))));
    }
    const QString next = rows.join(QLatin1Char('\n'));
    if (next == m_output->toPlainText()) return;
    auto* scroll = m_output->verticalScrollBar();
    const int previous = scroll->value();
    const bool follow = previous >= scroll->maximum() - 2;
    m_output->setPlainText(next);
    scroll->setValue(follow ? scroll->maximum() : previous);
}

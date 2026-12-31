#include "plugins/music_assistant/musicassistantplugin.h"
#include "plugins/music_assistant/feedbackterminalpanel.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "music_commands/musiccommandruntime.h"
#include "music_assistant/assistantchatruntime.h"
#include <QLabel>
#include "widgets/musiclineedit.h"
#include <QComboBox>
#include <QDir>
#include <QFontDatabase>
#include <QJsonObject>
#include <QPlainTextEdit>
#include <QPluginLoader>
#include <QPushButton>
#include <QScopeGuard>
#include <QTest>
#include <utility>

class MusicAssistantHost final : public QObject, public IBasePlugin, public IHostCapabilityProvider
{
    Q_OBJECT
    Q_INTERFACES(IBasePlugin IHostCapabilityProvider)
public:
    int statusReads = 0;
    QObject* assistant = nullptr;
    MusicCommandRuntime runtime{[this] {
        ++statusReads;
        return QJsonObject{{QStringLiteral("state"), QStringLiteral("paused")},
            {QStringLiteral("title"), QStringLiteral("<b>Test track</b>")}};
    }};
    QObject* hostCapability(const QString& capability) const override
    {
        if (capability == PluginCapabilities::AssistantChat) return assistant;
        return capability == PluginCapabilities::MusicCommands ? const_cast<MusicCommandRuntime*>(&runtime) : nullptr;
    }
    QString name() const override { return {}; }
    QString version() const override { return {}; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override { return nullptr; }
    IBaseEventBus* eventManager() const override { return nullptr; }
    IDatabaseManager* databaseManager() const override { return nullptr; }
    ILogManager* logManager() const override { return nullptr; }
    IHttpClientManager* httpClientManager() const override { return nullptr; }
    IConfigManager* configManager() const override { return nullptr; }
    IThemeManager* themeManager() const override { return nullptr; }
    bool initialize() override { return true; }
    bool startPlugin() override { return true; }
    bool stopPlugin() override { return true; }
    void cleanup() override {}
};

static void sendCommand(QWidget* page, const QString& text)
{
    auto* input = page->findChild<QLineEdit*>(QStringLiteral("musicAssistantCommandInput"));
    auto* send = page->findChild<QPushButton*>(QStringLiteral("musicAssistantCommandSend"));
    QVERIFY(input && send);
    input->setText(text);
    send->click();
}

static QPlainTextEdit* feedbackOutput(QWidget* page)
{
    return page->findChild<QPlainTextEdit*>(QStringLiteral("musicAssistantFeedbackOutput"));
}

class MusicAssistantTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
#ifdef Q_OS_WIN
        const int id = QFontDatabase::addApplicationFont(
            QDir(qEnvironmentVariable("WINDIR")).filePath(QStringLiteral("Fonts/msyh.ttc")));
        if (id >= 0) QApplication::setFont(QFont(QFontDatabase::applicationFontFamilies(id).first(), 10));
#endif
    }
    void separateHiddenViewsKeepReceivingAndNeverResubmit()
    {
        MusicAssistantHost host;
        MusicAssistantPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());
        QWidget* page = plugin.widget();
        page->show();
        auto* commands = page->findChild<QWidget*>(QStringLiteral("musicAssistantCommandTerminal"));
        auto* feedback = page->findChild<QWidget*>(QStringLiteral("musicAssistantFeedbackTerminal"));
        QVERIFY(commands && feedback);
        QVERIFY(!commands->isVisible());
        QVERIFY(!feedback->isVisible());
        auto* openCommands = page->findChild<QPushButton*>(QStringLiteral("musicAssistantOpenCommand"));
        auto* openFeedback = page->findChild<QPushButton*>(QStringLiteral("musicAssistantOpenFeedback"));
        openCommands->click();
        QVERIFY(commands->isVisible());
        QVERIFY(!feedback->isVisible());
        sendCommand(page, QStringLiteral("/status"));
        commands->close();
        QVERIFY(!commands->isVisible());
        QTRY_COMPARE(host.statusReads, 1);
        QTRY_VERIFY(feedbackOutput(page)->toPlainText().contains(QStringLiteral("phase=completed")));
        QVERIFY(feedbackOutput(page)->toPlainText().contains(QStringLiteral("<b>Test track</b>")));
        QVERIFY(feedbackOutput(page)->isReadOnly());
        const QString transcript = feedbackOutput(page)->toPlainText();
        openFeedback->click();
        QVERIFY(feedback->isVisible());
        feedback->close();
        openFeedback->click();
        QCOMPARE(feedbackOutput(page)->toPlainText(), transcript);
        QCOMPARE(host.statusReads, 1);
        openCommands->click();
        sendCommand(page, QStringLiteral("/help"));
        QTRY_COMPARE(plugin.pendingOperationCount(), 0);
        QTRY_VERIFY(feedbackOutput(page)->toPlainText().size() > transcript.size());
        QCOMPARE(host.statusReads, 1);
        plugin.cleanup();
    }

    void invalidInputIsNotExecutedAndQuiesceCanCancel()
    {
        MusicAssistantHost host;
        MusicAssistantPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        QWidget* page = plugin.widget();
        sendCommand(page, QStringLiteral("/status {} && whoami"));
        auto* history = page->findChild<QPlainTextEdit*>(QStringLiteral("musicAssistantCommandHistory"));
        QVERIFY(history->toPlainText().contains(QStringLiteral("未发送")));
        QCOMPARE(host.statusReads, 0);
        QCOMPARE(plugin.pendingOperationCount(), 0);
        sendCommand(page, QStringLiteral("/status"));
        QCOMPARE(plugin.pendingOperationCount(), 1);
        QVERIFY(plugin.beginQuiesce(QDeadlineTimer(1000)));
        QVERIFY(!page->findChild<MusicLineEdit*>(QStringLiteral("musicAssistantCommandInput"))->isEnabled());
        plugin.cancelPendingOperations();
        QTRY_COMPARE(plugin.pendingOperationCount(), 0);
        QCOMPARE(host.statusReads, 0);
        QVERIFY(feedbackOutput(page)->toPlainText().contains(QStringLiteral("CANCELLED")));
        QVERIFY(plugin.resumeAfterRollback());
        QVERIFY(plugin.resumeAfterRollback());
        sendCommand(page, QStringLiteral("/status"));
        QTRY_COMPARE(host.statusReads, 1);
        QTRY_COMPARE(plugin.pendingOperationCount(), 0);
    }

    void quickComposerAcceptsSpeechAndKeepsTerminalSeparate()
    {
        MusicAssistantHost host;
        AssistantModelConfig offline;
        offline.keyReader = [] { return QString(); };
        AssistantChatRuntime assistant(&host.runtime, ":memory:", true, {}, nullptr, offline);
        host.assistant = &assistant;
        MusicAssistantPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        auto* page = plugin.widget();
        auto* input = page->findChild<MusicLineEdit*>("musicAssistantQuickInput");
        auto* send = page->findChild<QPushButton*>("musicAssistantQuickSend");
        auto* status = page->findChild<QPlainTextEdit*>("musicAssistantQuickStatus");
        QVERIFY(input && send && status);
        input->setText("现在放的是什么歌");
        send->click();
        QTRY_COMPARE_WITH_TIMEOUT(host.statusReads, 1, 1000);
        QTRY_VERIFY_WITH_TIMEOUT(status->toPlainText().contains("<b>Test track</b>"), 1000);
        QVERIFY(status->isReadOnly());
        auto* log = feedbackOutput(page);
        QTRY_VERIFY_WITH_TIMEOUT(log->toPlainText().contains("\"command\": \"status\""), 1000);
        QVERIFY(log->toPlainText().contains("outcome=succeeded"));
        QVERIFY(!log->toPlainText().contains("Test track")); // No title, prompt or model data in chat traces.
        const auto firstTrace = log->toPlainText();
        QVERIFY(assistant.sendMessage("查看状态"));
        QTRY_VERIFY(!assistant.chatState().value("busy").toBool());
        QCOMPARE(log->toPlainText(), firstTrace);
        page->resize(660,380);
        page->show();
        QTRY_VERIFY(page->height() <= 380);
        QVERIFY(input->text().isEmpty());
        QCOMPARE(assistant.history().size(), 1); // Only the independent pet message.
        input->setText("一个未知操作");
        send->click();
        QCOMPARE(input->text(), QStringLiteral("一个未知操作"));
        input->setText("查询状态");
        send->click();
        QVERIFY(plugin.pendingOperationCount() > 0);
        plugin.stopPlugin();
        QCoreApplication::processEvents();
        QCOMPARE(host.statusReads, 2);
    }
    void quickComposerSubmitsOnceAndRetainsRejectedInput()
    {
        MusicAssistantHost host;
        MusicAssistantPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        auto* page = plugin.widget();
        auto* input = page->findChild<MusicLineEdit*>("musicAssistantQuickInput");
        auto* send = page->findChild<QPushButton*>("musicAssistantQuickSend");
        QVERIFY(input && send);
        input->setText(QStringLiteral("/status"));
        send->click();
        QVERIFY(input->text().isEmpty());
        QTRY_COMPARE(host.statusReads, 1);
        QTRY_VERIFY(feedbackOutput(page)->toPlainText().contains(QStringLiteral("phase=completed")));
        send->click();
        QCOMPARE(host.statusReads, 1);
        input->setText(QStringLiteral("/status {} && whoami"));
        send->click();
        QVERIFY(!input->text().isEmpty());
        QCOMPARE(host.statusReads, 1);
        QVERIFY(plugin.beginQuiesce(QDeadlineTimer(1000)));
        QVERIFY(!input->isEnabled());
        QVERIFY(!send->isEnabled());
        plugin.cleanup();
    }

    void feedbackFiltersAreLocalAndTranscriptIsBounded()
    {
        FeedbackTerminalPanel panel;
        MusicCommandEvent event;
        event.phase = QStringLiteral("completed");
        event.outcome = QStringLiteral("succeeded");
        event.data = {{QStringLiteral("title"), QStringLiteral("<script>nothing executes</script>")}};
        for (quint64 sequence = 1; sequence <= 502; ++sequence) {
            event.sequence = sequence;
            event.requestId = QStringLiteral("request-%1").arg(sequence);
            panel.appendEvent(event);
        }
        auto* output = panel.findChild<QPlainTextEdit*>();
        QVERIFY(output->toPlainText().startsWith(QStringLiteral("#3 ")));
        QVERIFY(output->toPlainText().contains(QStringLiteral("<script>nothing executes</script>")));
        auto* request = panel.findChild<MusicLineEdit*>(QStringLiteral("musicAssistantRequestFilter"));
        request->setText(QStringLiteral("request-502"));
        QVERIFY(output->toPlainText().startsWith(QStringLiteral("#502 ")));
        QVERIFY(!output->toPlainText().contains(QStringLiteral("#501 ")));
        panel.findChild<QComboBox*>()->setCurrentIndex(1);
        QVERIFY(output->toPlainText().isEmpty());
        panel.findChild<QComboBox*>()->setCurrentIndex(2);
        QVERIFY(!output->toPlainText().isEmpty());
        auto* outcome = panel.findChild<QComboBox*>(QStringLiteral("musicAssistantOutcomeFilter"));
        outcome->setCurrentIndex(2);
        QVERIFY(output->toPlainText().isEmpty());
        outcome->setCurrentIndex(1);
        QVERIFY(!output->toPlainText().isEmpty());
        request->clear();
        panel.findChild<MusicLineEdit*>(QStringLiteral("musicAssistantSequenceFilter"))->setText(QStringLiteral("502"));
        QVERIFY(output->toPlainText().startsWith(QStringLiteral("#502 ")));
        panel.clearEvents();
        QVERIFY(output->toPlainText().isEmpty());
    }

    void pageOrHostCanDisappearBeforeCleanup()
    {
        auto* host = new MusicAssistantHost;
        MusicAssistantPlugin plugin;
        plugin.setCore(host);
        QVERIFY(plugin.startPlugin());
        sendCommand(plugin.widget(), QStringLiteral("/status"));
        delete plugin.widget();
        QVERIFY(!plugin.widget());
        QTRY_COMPARE(plugin.pendingOperationCount(), 0);
        delete host;
        QVERIFY(!plugin.core());
        plugin.cleanup();
        plugin.cleanup();
    }

    void exportReviewViews()
    {
        const QString directory = qEnvironmentVariable("QTMUSIC_ASSISTANT_REVIEW_DIR");
        if (directory.isEmpty()) QSKIP("Optional review screenshot export.");
        const QVariant previousMotion = qApp->property("qtMusicReducedMotion");
        qApp->setProperty("qtMusicReducedMotion", true);
        const auto restoreMotion = qScopeGuard([&] { qApp->setProperty("qtMusicReducedMotion", previousMotion); });
        QVERIFY(QDir().mkpath(directory));
        MusicAssistantHost host;
        MusicAssistantPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        QWidget* page = plugin.widget();
        page->resize(700, 380);
        page->show();
        sendCommand(page, QStringLiteral("/status"));
        QTRY_COMPARE(plugin.pendingOperationCount(), 0);
        QVERIFY(page->grab().save(QDir(directory).filePath(QStringLiteral("assistant-page.png"))));
        for (const auto& entry : {std::pair{"musicAssistantCommandTerminal", "command-terminal.png"},
                                  std::pair{"musicAssistantFeedbackTerminal", "feedback-terminal.png"}}) {
            auto* view = page->findChild<QWidget*>(QString::fromLatin1(entry.first));
            QVERIFY(view);
            view->show();
            QVERIFY(view->grab().save(QDir(directory).filePath(QString::fromLatin1(entry.second))));
        }
    }

    void realPluginLoadsStopsRollsBackAndUnloadsPendingWork()
    {
        MusicAssistantHost host;
        QPluginLoader loader;
        loader.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        loader.setFileName(QString::fromUtf8(QTMUSIC_MUSIC_ASSISTANT_PLUGIN_PATH));
        const auto metadata = loader.metaData().value(QStringLiteral("MetaData")).toObject();
        QCOMPARE(metadata.value(QStringLiteral("id")).toString(), QStringLiteral("qt_music.music_assistant"));
        QCOMPARE(metadata.value(QStringLiteral("defaultEnabled")).toBool(true), false);
        QObject* object = loader.instance();
        QVERIFY2(object, qPrintable(loader.errorString()));
        auto* plugin = qobject_cast<IBasePlugin*>(object);
        auto* ui = qobject_cast<IPluginWidget*>(object);
        auto* lifecycle = qobject_cast<IPluginLifecycleParticipant*>(object);
        QVERIFY(plugin && ui && lifecycle);
        plugin->setCore(&host);
        QVERIFY(plugin->startPlugin());
        sendCommand(ui->widget(), QStringLiteral("/status"));
        QCOMPARE(lifecycle->pendingOperationCount(), 1);
        QVERIFY(lifecycle->beginQuiesce(QDeadlineTimer(1000)));
        lifecycle->cancelPendingOperations();
        QVERIFY(lifecycle->resumeAfterRollback());
        sendCommand(ui->widget(), QStringLiteral("/status"));
        QPointer<QWidget> page = ui->widget();
        QVERIFY(plugin->stopPlugin());
        plugin->cleanup();
        QVERIFY(page.isNull());
        QVERIFY2(loader.unload(), qPrintable(loader.errorString()));
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents();
        QCOMPARE(host.statusReads, 0);
    }
};

QTEST_MAIN(MusicAssistantTest)
#include "tst_musicassistant.moc"

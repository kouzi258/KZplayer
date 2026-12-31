#include "plugins/deepseek_voice/deepseekvoiceplugin.h"
#include "tests/assistant_voice/testvoicebus.h"
#include "interface/IHostAssistantChat.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"
#include "interface/IPluginWidget.h"
#include <QPluginLoader>
#include <QTest>

class VoiceChat : public QObject, public IHostAssistantChat {
    Q_OBJECT
    Q_INTERFACES(IHostAssistantChat)
public:
    QJsonArray turns;
    QJsonArray history() const override { return turns; }
    QJsonObject chatState() const override { return {}; }
    bool sendMessage(const QString&, QString*) override { return true; }
    void cancelReply() override {}
    QMetaObject::Connection observeChat(QObject* context, std::function<void()> callback) override {
        return connect(this, &VoiceChat::changed, context, std::move(callback));
    }
    void update() { emit changed(); }
signals:
    void changed();
};
class VoiceHost : public QObject, public IBasePlugin, public IHostCapabilityProvider {
    Q_OBJECT
    Q_INTERFACES(IBasePlugin IHostCapabilityProvider)
public:
    VoiceChat chat;
    QObject voice;
    TestVoiceBus bus;
    bool petActive = true, enabled = true;
    VoiceHost() { bus.subscribe(PluginEvents::AssistantVoiceSettingsQuery, {this, SLOT(onSettingsQuery(QString,QVariantMap))}); }
    void configure(bool value, bool active = true) {
        enabled = value; petActive = active;
        bus.publish(PluginEvents::AssistantVoiceConfigure, {{"enabled", enabled}, {"active", petActive}});
    }
    QString name() const override { return "test"; }
    QString version() const override { return "1"; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override { return nullptr; }
    QStringList dependencies() const override { return {}; }
    IBaseEventBus* eventManager() const override { return const_cast<TestVoiceBus*>(&bus); }
    IDatabaseManager* databaseManager() const override { return nullptr; }
    ILogManager* logManager() const override { return nullptr; }
    IHttpClientManager* httpClientManager() const override { return nullptr; }
    IConfigManager* configManager() const override { return nullptr; }
    IThemeManager* themeManager() const override { return nullptr; }
    bool initialize() override { return true; }
    bool startPlugin() override { return true; }
    bool stopPlugin() override { return true; }
    void cleanup() override {}
    QObject* hostCapability(const QString& name) const override {
        if (name == PluginCapabilities::AssistantChat) return const_cast<VoiceChat*>(&chat);
        if (name == PluginCapabilities::AssistantVoice) return const_cast<QObject*>(&voice);
        return nullptr;
    }
    int spoken() const { int n = 0; for (const auto& event : bus.events) n += event.type == PluginEvents::AssistantVoiceSpeak; return n; }
public slots:
    void onSettingsQuery(const QString&, const QVariantMap&) { if (petActive) configure(enabled); }
};
static QJsonObject turn(const QString& id, const QString& state = "complete", const QString& kind = "user")
{ return {{"id", id}, {"reply", "hello"}, {"state", state}, {"kind", kind}}; }
class DeepSeekVoiceTest : public QObject {
    Q_OBJECT
private slots:
    void readsOnlyNewCompleteRepliesOnce()
    {
        VoiceHost host; host.chat.turns = {turn("old"), turn("inflight", "pending")};
        DeepSeekVoicePlugin plugin; plugin.setCore(&host); QVERIFY(plugin.startPlugin());
        host.chat.update(); QCOMPARE(host.spoken(), 0);
        host.chat.turns[1] = turn("inflight"); host.chat.update(); QCOMPARE(host.spoken(), 1);
        host.chat.update(); QCOMPARE(host.spoken(), 1);
        host.chat.turns.append(turn("cancel", "cancelled"));
        host.chat.turns.append(turn("error", "error"));
        host.chat.turns.append(turn("heartbeat", "complete", "heartbeat")); host.chat.update();
        QCOMPARE(host.spoken(), 1);
        host.chat.turns.append(turn("new")); host.chat.update(); QCOMPARE(host.spoken(), 2);
        plugin.cleanup(); QCOMPARE(host.bus.subscriberCount(PluginEvents::AssistantVoiceStatus), 0);
    }
    void preferencesStopAndRollbackDoNotReplay()
    {
        VoiceHost host; DeepSeekVoicePlugin plugin; plugin.setCore(&host); QVERIFY(plugin.startPlugin());
        host.configure(false);
        host.chat.turns.append(turn("silent")); host.chat.update(); QCOMPARE(host.spoken(), 0);
        host.configure(true); host.chat.update(); QCOMPARE(host.spoken(), 0);
        host.chat.turns.append(turn("spoken")); host.chat.update(); QCOMPARE(host.spoken(), 1);
        QVERIFY(plugin.pendingOperationCount() > 0);
        QVERIFY(plugin.beginQuiesce(QDeadlineTimer(1000))); QCOMPARE(plugin.pendingOperationCount(), 0);
        host.chat.turns.append(turn("during-pause")); host.chat.update(); QCOMPARE(host.spoken(), 1);
        QVERIFY(plugin.resumeAfterRollback()); host.chat.update(); QCOMPARE(host.spoken(), 1);
        host.chat.turns.append(turn("after")); host.chat.update(); QCOMPARE(host.spoken(), 2);
        QCOMPARE(host.bus.subscriberCount(PluginEvents::AssistantVoiceStatus), 1);
        host.configure(false); QCOMPARE(plugin.pendingOperationCount(), 0);
        plugin.stopPlugin(); host.chat.turns.append(turn("stopped")); host.chat.update(); QCOMPARE(host.spoken(), 2);
    }
    void productionDllDeclaresContractsAndUnloadsCleanly()
    {
        VoiceHost host;
        QPluginLoader loader;
        loader.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        loader.setFileName(QStringLiteral(QTMUSIC_VOICE_PLUGIN_PATH));
        const auto metadata = loader.metaData().value("MetaData").toObject();
        QCOMPARE(metadata.value("id").toString(), QString("qt_music.deepseek_voice"));
        QVERIFY(metadata.value("defaultEnabled").toBool()); QCOMPARE(metadata.value("requires").toArray().size(), 2);
        QVERIFY(!metadata.contains("navigationPlacement"));
        auto* instance = loader.instance(); QVERIFY2(instance, qPrintable(loader.errorString()));
        auto* plugin = qobject_cast<IBasePlugin*>(instance); auto* lifecycle = qobject_cast<IPluginLifecycleParticipant*>(instance);
        QVERIFY(plugin && lifecycle); plugin->setCore(&host); QVERIFY(plugin->startPlugin());
        QVERIFY(!qobject_cast<IPluginWidget*>(instance));
        host.chat.turns.append(turn("live")); host.chat.update(); QCOMPARE(host.spoken(), 1);
        QVERIFY(lifecycle->beginQuiesce(QDeadlineTimer(1000))); QCOMPARE(lifecycle->pendingOperationCount(), 0);
        QVERIFY(plugin->stopPlugin()); plugin->cleanup(); QVERIFY(loader.unload());
        QCOMPARE(host.bus.subscriberCount(PluginEvents::AssistantVoiceStatus), 0);
        host.chat.turns.append(turn("after-unload")); host.chat.update(); QCOMPARE(host.spoken(), 1);
    }
    void candidateCleanupDoesNotCancelActiveGeneration()
    {
        VoiceHost host;
        DeepSeekVoicePlugin active; active.setCore(&host); QVERIFY(active.startPlugin());
        host.chat.turns.append(turn("active")); host.chat.update();
        const int before = host.bus.events.size();
        { DeepSeekVoicePlugin candidate; candidate.setCore(&host); QVERIFY(candidate.initialize()); candidate.cleanup(); }
        QCOMPARE(host.bus.events.size(), before);
        QCOMPARE(active.pendingOperationCount(), 1);
    }
    void requiresActivePetAndCancelsWhenPetStops()
    {
        VoiceHost host; host.petActive = false;
        DeepSeekVoicePlugin plugin; plugin.setCore(&host); QVERIFY(plugin.startPlugin());
        host.chat.turns.append(turn("without-pet")); host.chat.update(); QCOMPARE(host.spoken(), 0);
        host.configure(true); host.chat.update(); QCOMPARE(host.spoken(), 0);
        host.chat.turns.append(turn("with-pet")); host.chat.update(); QCOMPARE(host.spoken(), 1);
        host.configure(true, false); QCOMPARE(plugin.pendingOperationCount(), 0);
        host.chat.turns.append(turn("after-pet-stop")); host.chat.update(); QCOMPARE(host.spoken(), 1);
        host.configure(true); host.chat.update(); QCOMPARE(host.spoken(), 1);
        host.chat.turns.append(turn("restart")); host.chat.update(); QCOMPARE(host.spoken(), 2);
        plugin.stopPlugin(); QVERIFY(plugin.startPlugin()); host.chat.update(); QCOMPARE(host.spoken(), 2);
        host.chat.turns.append(turn("voice-reload")); host.chat.update(); QCOMPARE(host.spoken(), 3);
    }
};
QTEST_MAIN(DeepSeekVoiceTest)
#include "tst_deepseekvoice.moc"

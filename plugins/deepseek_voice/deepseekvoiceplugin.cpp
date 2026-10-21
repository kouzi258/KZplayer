#include "deepseekvoiceplugin.h"
#include "interface/IHostAssistantChat.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"
#include <QUuid>

namespace {
const QString Owner = QStringLiteral("qt_music.deepseek_voice");
const QString Prefix = QStringLiteral("DeepSeekVoice/v1/");
}
DeepSeekVoicePlugin::DeepSeekVoicePlugin(QObject* parent) : QObject(parent) {}
DeepSeekVoicePlugin::~DeepSeekVoicePlugin() { cleanup(); }
void DeepSeekVoicePlugin::setCore(IBasePlugin* value) { m_core = value; m_coreObject = dynamic_cast<QObject*>(value); }
IBasePlugin* DeepSeekVoicePlugin::core() const { return m_coreObject ? m_core : nullptr; }
IBaseEventBus* DeepSeekVoicePlugin::eventManager() const { return core() ? core()->eventManager() : nullptr; }
IDatabaseManager* DeepSeekVoicePlugin::databaseManager() const { return core() ? core()->databaseManager() : nullptr; }
ILogManager* DeepSeekVoicePlugin::logManager() const { return core() ? core()->logManager() : nullptr; }
IHttpClientManager* DeepSeekVoicePlugin::httpClientManager() const { return core() ? core()->httpClientManager() : nullptr; }
IConfigManager* DeepSeekVoicePlugin::configManager() const { return core() ? core()->configManager() : nullptr; }
IThemeManager* DeepSeekVoicePlugin::themeManager() const { return core() ? core()->themeManager() : nullptr; }
IHostAssistantChat* DeepSeekVoicePlugin::chat() const { return qobject_cast<IHostAssistantChat*>(m_chat.data()); }

bool DeepSeekVoicePlugin::initialize()
{
    if (!core() || !eventManager()) return false;
    if (auto* config = configManager()) {
        m_auto = config->get(Prefix + "autoRead", true).toBool();
        m_heartbeat = config->get(Prefix + "readHeartbeat", false).toBool();
        m_volume = qBound(0, config->get(Prefix + "volume", 80).toInt(), 100);
    }
    return true;
}
void DeepSeekVoicePlugin::baseline()
{
    m_seen.clear();
    if (auto* source = chat()) for (const auto& value : source->history()) {
        const auto turn = value.toObject();
        if (turn.value("state") == "complete") m_seen.insert(turn.value("id").toString());
    }
}
bool DeepSeekVoicePlugin::observe()
{
    disconnect(m_observation); disconnect(m_destruction);
    auto* provider = dynamic_cast<IHostCapabilityProvider*>(core());
    m_chat = provider ? provider->hostCapability(PluginCapabilities::AssistantChat) : nullptr;
    if (!chat() || !provider->hostCapability(PluginCapabilities::AssistantVoice)) return false;
    baseline();
    m_observation = chat()->observeChat(this, [this] { readReplies(); });
    m_destruction = connect(m_chat, &QObject::destroyed, this, [this] { cancelPendingOperations(); });
    return true;
}
bool DeepSeekVoicePlugin::startPlugin()
{
    if (m_running) return true;
    if (!initialize() || !observe()) return false;
    m_running = true; m_quiescing = false; m_petActive = false;
    eventManager()->subscribe(PluginEvents::AssistantVoiceStatus, {this, SLOT(onStatus(QString,QVariantMap))});
    eventManager()->subscribe(PluginEvents::AssistantVoiceConfigure, {this, SLOT(onConfigure(QString,QVariantMap))});
    // A running pet responds; otherwise stay inactive until its start event.
    eventManager()->publish(PluginEvents::AssistantVoiceSettingsQuery, {}, IBaseEventBus::PublishMode::Sync);
    return true;
}
bool DeepSeekVoicePlugin::stopPlugin()
{
    if (!m_running && !m_quiescing) return true;
    cancelPendingOperations();
    m_running = false; m_quiescing = false; m_petActive = false;
    disconnect(m_observation); disconnect(m_destruction); m_chat = nullptr;
    if (eventManager()) eventManager()->unsubscribeAll(this);
    return true;
}
void DeepSeekVoicePlugin::cleanup() { stopPlugin(); }
bool DeepSeekVoicePlugin::beginQuiesce(const QDeadlineTimer&)
{
    m_quiescing = true; disconnect(m_observation);
    cancelPendingOperations();
    return true;
}
void DeepSeekVoicePlugin::cancelPendingOperations()
{
    if (!m_running && !m_quiescing && m_pending.isEmpty()) return;
    if (eventManager()) eventManager()->publish(PluginEvents::AssistantVoiceCancel,
                                               {{"ownerId", Owner}}, IBaseEventBus::PublishMode::Sync);
    // Remaining inference and audio callbacks belong to the host, not this DLL.
    m_pending.clear();
}
bool DeepSeekVoicePlugin::resumeAfterRollback()
{
    if (!m_running || !observe()) return false;
    m_quiescing = false;
    eventManager()->publish(PluginEvents::AssistantVoiceSettingsQuery, {}, IBaseEventBus::PublishMode::Sync);
    return true;
}
void DeepSeekVoicePlugin::onConfigure(const QString&, const QVariantMap& payload)
{
    if (!m_running || !payload.contains("enabled") || !payload.contains("active")) return;
    const bool enabled = payload.value("enabled").toBool(), active = payload.value("active").toBool();
    if (m_auto == enabled && m_petActive == active) return;
    m_auto = enabled; m_petActive = active;
    baseline();
    if (!m_auto || !m_petActive) cancelPendingOperations();
}
void DeepSeekVoicePlugin::readReplies()
{
    if (!m_running || m_quiescing || !chat()) return;
    const auto turns = chat()->history();
    QSet<QString> visible;
    for (const auto& value : turns) visible.insert(value.toObject().value("id").toString());
    m_seen.intersect(visible);
    for (const auto& value : turns) {
        const auto turn = value.toObject();
        const auto id = turn.value("id").toString();
        if (id.isEmpty() || turn.value("state") != "complete" || m_seen.contains(id)) continue;
        m_seen.insert(id);
        if (!m_auto || !m_petActive || (turn.value("kind") == "heartbeat" && !m_heartbeat)) continue;
        const auto text = turn.value("reply").toString().trimmed();
        if (!text.isEmpty()) speak(text);
    }
}
void DeepSeekVoicePlugin::speak(const QString& text)
{
    if (!m_running || m_quiescing || !m_auto || !m_petActive || !eventManager()) return;
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_pending.insert(id);
    if (!eventManager()->publish(PluginEvents::AssistantVoiceSpeak,
        {{"ownerId", Owner}, {"requestId", id}, {"text", text}, {"volume", m_volume / 100.}})) m_pending.remove(id);
}
void DeepSeekVoicePlugin::onStatus(const QString&, const QVariantMap& payload)
{
    if (payload.value("ownerId").toString() != Owner) return;
    const auto state = payload.value("state").toString();
    if (state == "completed" || state == "cancelled" || state == "error") m_pending.remove(payload.value("requestId").toString());
}

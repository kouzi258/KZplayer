#include "assistantvoiceruntime.h"
#include "voicewav.h"
#include "interface/PluginEvents.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QMediaDevices>
#include <QRegularExpression>

AssistantVoiceRuntime::AssistantVoiceRuntime(IBaseEventBus* bus, VoiceMcpConfig config, QObject* parent)
    : QObject(parent), m_bus(bus), m_client(std::move(config), this)
{
    m_audioDeadline.setSingleShot(true);
    connect(&m_audioDeadline, &QTimer::timeout, this, [this] {
        finishActive(QStringLiteral("error"), QStringLiteral("音频设备未及时完成朗读，已停止声音。"));
    });
    if (bus) {
        bus->subscribe(PluginEvents::AssistantVoiceSpeak, {this, SLOT(onSpeak(QString,QVariantMap))});
        bus->subscribe(PluginEvents::AssistantVoiceCancel, {this, SLOT(onCancel(QString,QVariantMap))});
        bus->subscribe(PluginEvents::AssistantVoiceQuery, {this, SLOT(onQuery(QString,QVariantMap))});
    }
    connect(&m_client, &VoiceMcpClient::initialized, this, &AssistantVoiceRuntime::pump);
    connect(&m_client, &VoiceMcpClient::segmentReady, this, &AssistantVoiceRuntime::addSegment);
    connect(&m_client, &VoiceMcpClient::synthesisFinished, this, [this](const QString& id, const QJsonObject& result) {
        if (id != m_active.id || id.isEmpty()) { pump(); return; }
        for (const auto& segment : result.value("segments").toArray()) {
            addSegment(id, segment.toObject());
            if (m_active.id != id) return;
        }
        if (m_segments.isEmpty()) { finishActive(QStringLiteral("error"), QStringLiteral("没有生成可播放的语音。")); return; }
        m_generated = true;
        playNext();
    });
    connect(&m_client, &VoiceMcpClient::failed, this, [this](const QString& id, const QString& error) {
        if (!m_active.id.isEmpty() && (id.isEmpty() || id == m_active.id)) finishActive(QStringLiteral("error"), error);
        else if (id.isEmpty()) {
            // Startup failures end queued work once, instead of looping indefinitely.
            const auto queued = m_queue; m_queue.clear();
            for (const auto& job : queued) report(job, QStringLiteral("error"), error);
        }
        if (!m_queue.isEmpty()) QTimer::singleShot(0, this, &AssistantVoiceRuntime::pump);
    });
}
AssistantVoiceRuntime::~AssistantVoiceRuntime() { shutdown(); }

int AssistantVoiceRuntime::pending(const QString& owner) const
{
    int count = m_active.owner == owner && !m_active.id.isEmpty() ? 1 : 0;
    for (const auto& job : m_queue) if (job.owner == owner) ++count;
    return count;
}
void AssistantVoiceRuntime::report(const Job& job, const QString& state, const QString& error)
{
    if (m_bus && !m_stopped) m_bus->publish(PluginEvents::AssistantVoiceStatus,
        {{"ownerId", job.owner}, {"requestId", job.id}, {"state", state}, {"error", error},
         {"pendingCount", pending(job.owner)}});
}
void AssistantVoiceRuntime::onQuery(const QString&, const QVariantMap& payload)
{
    Job job; job.owner = payload.value("ownerId").toString();
    report(job, m_client.ready() ? QStringLiteral("ready") : QStringLiteral("idle"));
}
void AssistantVoiceRuntime::onSpeak(const QString&, const QVariantMap& payload)
{
    if (m_stopped) return;
    Job job{payload.value("ownerId").toString(), payload.value("requestId").toString(),
            payload.value("text").toString().trimmed(), qBound(0., payload.value("volume", .8).toDouble(), 1.)};
    // Copy any string storage originating in a plugin DLL into host-owned memory.
    job.owner.detach(); job.id.detach(); job.text.detach();
    const QRegularExpression safeId(QStringLiteral("^[A-Za-z0-9_-]{1,100}$"));
    if (job.owner.isEmpty() || !safeId.match(job.id).hasMatch() || job.text.isEmpty() || job.text.size() > 2000) {
        report(job, QStringLiteral("error"), QStringLiteral("朗读请求需要有效 ID 和 1–2000 字正文。")); return;
    }
    if (m_active.id == job.id) return;
    for (const auto& queued : m_queue) if (queued.id == job.id) return;
    if (m_queue.size() >= 8) { report(job, QStringLiteral("error"), QStringLiteral("朗读队列已满，请先停止朗读。")); return; }
    m_queue.enqueue(job);
    report(job, QStringLiteral("queued"));
    pump();
}
void AssistantVoiceRuntime::pump()
{
    if (m_stopped || !m_active.id.isEmpty() || m_queue.isEmpty() || m_client.busy()) return;
    if (!m_client.ready()) { m_client.start(); return; }
    m_active = m_queue.dequeue(); m_generated = false; m_segments.clear();
    report(m_active, QStringLiteral("synthesizing"));
    m_client.synthesize(m_active.text, m_active.id);
}
void AssistantVoiceRuntime::addSegment(const QString& id, const QJsonObject& segment)
{
    if (id.isEmpty() || id != m_active.id) return;
    const int index = segment.value("segment_index").toInt(-1);
    if (m_segments.contains(index)) return;
    if (index != m_segments.size() || index >= 64) { finishActive(QStringLiteral("error"), QStringLiteral("语音分段顺序或数量无效。")); return; }
    const QString root = QFileInfo(m_client.config().outputDirectory).canonicalFilePath();
    const QString path = QFileInfo(segment.value("path").toString()).canonicalFilePath();
#ifdef Q_OS_WIN
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    if (root.isEmpty() || path.isEmpty() || !path.startsWith(root + '/', sensitivity) || !path.endsWith(".wav", sensitivity)) {
        finishActive(QStringLiteral("error"), QStringLiteral("语音 MCP 返回了输出目录以外的音频。")); return;
    }
    m_segments.insert(index); m_audio.enqueue(path);
    playNext();
}
void AssistantVoiceRuntime::playNext()
{
    if (m_active.id.isEmpty() || m_sink) return;
    if (m_audio.isEmpty()) { if (m_generated) finishActive(QStringLiteral("completed")); return; }
    VoiceWav wav;
    QString error;
    if (!VoiceWav::read(m_audio.dequeue(), &wav, &error)) { finishActive(QStringLiteral("error"), error); return; }
    const auto device = QMediaDevices::defaultAudioOutput();
    if (device.isNull() || !device.isFormatSupported(wav.format)) {
        finishActive(QStringLiteral("error"), QStringLiteral("当前音频输出设备不能播放 24 kHz PCM16 语音。")); return;
    }
    m_sink = new QAudioSink(device, wav.format, this);
    m_sink->setVolume(m_active.volume);
    auto* sink = m_sink;
    // Keep each segment's input open until its sink has fully shut down. The
    // audio backend may finish a pull after stateChanged(IdleState) returns.
    auto* input = new QBuffer(sink);
    input->setData(wav.pcm); input->open(QIODevice::ReadOnly);
    connect(sink, &QAudioSink::stateChanged, this, [this, sink](QAudio::State state) {
        if (sink != m_sink) return;
        if (state == QAudio::IdleState) {
            stopAudio();
            QTimer::singleShot(0, this, &AssistantVoiceRuntime::playNext);
        } else if (state == QAudio::StoppedState && sink->error() != QAudio::NoError)
            finishActive(QStringLiteral("error"), QStringLiteral("语音播放设备发生错误。"));
    });
    report(m_active, QStringLiteral("playing"));
    if (sink != m_sink) return;
    m_audioDeadline.start(int(wav.pcm.size() / 48) + 5000);
    sink->start(input);
}
void AssistantVoiceRuntime::stopAudio()
{
    m_audioDeadline.stop();
    if (m_sink) {
        auto* sink = m_sink; m_sink = nullptr;
        disconnect(sink, nullptr, this, nullptr); sink->stop(); sink->deleteLater();
    }
}
void AssistantVoiceRuntime::finishActive(const QString& state, const QString& error)
{
    if (m_active.id.isEmpty()) return;
    const auto job = m_active; m_active = {};
    stopAudio(); m_audio.clear(); m_segments.clear(); m_generated = false;
    if (state == "error") m_client.cancel();
    report(job, state, error);
    QTimer::singleShot(0, this, &AssistantVoiceRuntime::pump);
}
void AssistantVoiceRuntime::onCancel(const QString&, const QVariantMap& payload)
{
    const auto owner = payload.value("ownerId").toString();
    QList<Job> removed;
    for (qsizetype i = m_queue.size(); i > 0; --i)
        if (m_queue.at(i - 1).owner == owner) removed.append(m_queue.takeAt(i - 1));
    if (m_active.owner == owner && !m_active.id.isEmpty()) {
        m_client.cancel(); finishActive(QStringLiteral("cancelled"));
    }
    for (const auto& job : removed) report(job, QStringLiteral("cancelled"));
    Job summary; summary.owner = owner;
    report(summary, QStringLiteral("cancelled"));
}
void AssistantVoiceRuntime::shutdown()
{
    if (m_stopped) return;
    m_stopped = true;
    if (m_bus) m_bus->unsubscribeAll(this);
    stopAudio(); m_queue.clear(); m_audio.clear(); m_active = {};
    m_client.shutdown();
}

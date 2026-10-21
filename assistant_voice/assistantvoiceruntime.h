#pragma once
#include "voicemcpclient.h"
#include "interface/IBaseEventBus.h"
#include <QAudioSink>
#include <QBuffer>
#include <QQueue>
#include <QSet>

class AssistantVoiceRuntime final : public QObject {
    Q_OBJECT
public:
    AssistantVoiceRuntime(IBaseEventBus* bus, VoiceMcpConfig config = VoiceMcpConfig::local(), QObject* parent = nullptr);
    ~AssistantVoiceRuntime() override;
    void shutdown();
private slots:
    void onSpeak(const QString&, const QVariantMap& payload);
    void onCancel(const QString&, const QVariantMap& payload);
    void onQuery(const QString&, const QVariantMap& payload);
private:
    struct Job { QString owner, id, text; double volume = .8; };
    void pump();
    void addSegment(const QString& id, const QJsonObject& segment);
    void playNext();
    void stopAudio();
    void finishActive(const QString& state, const QString& error = {});
    void report(const Job& job, const QString& state, const QString& error = {});
    int pending(const QString& owner) const;
    IBaseEventBus* m_bus;
    VoiceMcpClient m_client;
    QQueue<Job> m_queue;
    Job m_active;
    QQueue<QString> m_audio;
    QSet<int> m_segments;
    QAudioSink* m_sink = nullptr;
    QTimer m_audioDeadline;
    bool m_generated = false, m_stopped = false;
};

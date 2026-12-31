#pragma once
#include "music_assistant/assistantchatruntime.h"
#include "music_commands/musiccommandexecutor.h"
#include <QJsonDocument>
#include <cstring>

class FakeReply final : public QNetworkReply
{
  public:
    FakeReply(const QNetworkRequest &request, QByteArray bytes, int status, int delay,
              QObject *parent)
        : QNetworkReply(parent), m_bytes(std::move(bytes))
    {
        setRequest(request);
        setUrl(request.url());
        setOperation(QNetworkAccessManager::PostOperation);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        QTimer::singleShot(delay, this, [this] {
            if (m_aborted)
                return;
            emit readyRead();
            setFinished(true);
            emit finished();
        });
    }
    void abort() override
    {
        m_aborted = true;
    }
    qint64 bytesAvailable() const override
    {
        return m_bytes.size() - m_offset + QIODevice::bytesAvailable();
    }

  protected:
    qint64 readData(char *data, qint64 maximum) override
    {
        const qint64 count = qMin(maximum, qint64(m_bytes.size()) - m_offset);
        if (count <= 0)
            return -1;
        std::memcpy(data, m_bytes.constData() + m_offset, size_t(count));
        m_offset += count;
        return count;
    }

  private:
    QByteArray m_bytes;
    qint64 m_offset = 0;
    bool m_aborted = false;
};
class FakeNetwork final : public QNetworkAccessManager
{
  public:
    QList<QByteArray> replies;
    QList<QJsonObject> requests;
    int status = 200, delay = 0;

  protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request,
                                 QIODevice *body) override
    {
        requests.append(QJsonDocument::fromJson(body->readAll()).object());
        return new FakeReply(request, replies.isEmpty() ? QByteArray("{}") : replies.takeFirst(),
                             status, delay, this);
    }
};
class FakeExecutor final : public MusicCommandExecutor
{
  public:
    QList<MusicCommandRequest> executed;
    qint64 revision = 7;
    QString playbackState = "paused";
    QString playOutcome = "succeeded", playCode = "PLAYING";
    bool failAtVerification = false;
    int volume = 20;
    bool muted = false, changeVolumeAtVerification = false;
    QString mode = "random";
    bool pageAvailable = true;
    QString contextKey() const override
    {
        return "test";
    }
    qint64 controlRevision() const override
    {
        return revision;
    }
    void execute(QObject *, QObject *, const MusicCommandRequest &request,
                 Completion completion) override
    {
        executed.append(request);
        if (request.command == "app.open") {
            completion(pageAvailable ? "succeeded" : "failed", pageAvailable ? "PAGE_OPENED" : "PAGE_UNAVAILABLE",
                {{"page", request.arguments.value("page")}, {"opened", pageAvailable}});
            return;
        }
        if (request.command == "volume.set" || request.command == "mute.set" || request.command == "mode.set") {
            if (request.expectedControlRevision != revision) { completion("failed", "STALE_CONTEXT", {}); return; }
            if (request.command == "volume.set") volume = request.arguments.value("value").toInt();
            if (request.command == "mute.set") muted = request.arguments.value("muted").toBool();
            if (request.command == "mode.set") mode = request.arguments.value("mode").toString();
            ++revision;
            completion("succeeded", "OK", {{"controlRevision", QString::number(revision)},
                {"playbackSessionId", "1"}, {"state", playbackState}, {"volume", volume},
                {"muted", muted}, {"mode", mode}});
            return;
        }
        if (request.command == "play" && request.expectedControlRevision != revision)
        {
            completion("failed", "SUPERSEDED", {});
            return;
        }
        if (request.command == "play")
        {
            ++revision;
            playbackState = playOutcome == "succeeded" ? "playing" : "failed";
            completion(playOutcome, playCode,
                       {{"controlRevision", QString::number(revision)}, {"state", playbackState},
                        {"playbackSessionId", "1"}, {"title", QStringLiteral("测试歌曲")}});
        }
        else if (request.command == "search")
            completion("succeeded", "OK",
                       {{"tracks", QJsonArray{QJsonObject{{"trackRef", "track-test"},
                                                          {"title", "测试歌曲"}}}}});
        else if (request.command == "playlist.create")
            completion("succeeded", "OK", {{"name", request.arguments.value("name")},
                       {"added", 0}, {"skipped", 0}, {"failed", 0}});
        else
        {
            if (failAtVerification && request.command == "status") playbackState = "failed";
            if (changeVolumeAtVerification && request.command == "status") volume = 7;
            completion("succeeded", "OK",
                       {{"state", playbackState}, {"controlRevision", QString::number(revision)},
                        {"volume", volume}, {"muted", muted}, {"mode", mode},
                        {"playbackSessionId", "1"}, {"title", QStringLiteral("测试歌曲")}});
        }
    }
};

static QByteArray completion(const QJsonObject &message, const QString &reason = "stop")
{
    return QJsonDocument(
               QJsonObject{{"choices", QJsonArray{QJsonObject{{"message", message},
                                                              {"finish_reason", reason}}}}})
        .toJson();
}
static QByteArray answer(const QString &text = QStringLiteral("嗨～我是小汐，今天也陪你聊聊！"))
{
    return completion({{"role", "assistant"},
                       {"content", QString::fromUtf8(QJsonDocument(QJsonObject{{"reply", text},
                                                                               {"emotion", "happy"},
                                                                               {"bubble", true}})
                                                         .toJson(QJsonDocument::Compact))}});
}
static QByteArray tool(const QString &name, const QString &arguments = "{}",
                       const QString &id = "call-test")
{
    return completion(
        {{"role", "assistant"},
         {"content", QJsonValue::Null},
         {"tool_calls", QJsonArray{QJsonObject{
                            {"id", id},
                            {"type", "function"},
                            {"function", QJsonObject{{"name", name}, {"arguments", arguments}}}}}}},
        "tool_calls");
}
static AssistantModelConfig config()
{
    AssistantModelConfig config;
    config.keyReader = [] { return QStringLiteral("test-secret-never-persist"); };
    config.turnTimeoutMs = 2000;
    // These tests deliberately exercise the remote model, including invented
    // tool calls, cancellation and retries, even for a locally known phrase.
    config.preferLocalControls = false;
    return config;
}

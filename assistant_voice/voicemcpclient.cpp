#include "voicemcpclient.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcessEnvironment>

namespace {
QJsonObject toolObject(const QJsonObject& result)
{
    if (result.value("structuredContent").isObject()) return result.value("structuredContent").toObject();
    for (const auto& item : result.value("content").toArray()) {
        const auto object = item.toObject();
        if (object.value("type") == "text") {
            const auto parsed = QJsonDocument::fromJson(object.value("text").toString().toUtf8());
            if (parsed.isObject()) return parsed.object();
        }
    }
    return {};
}
QString toolError(const QJsonObject& result)
{
    for (const auto& item : result.value("content").toArray())
        if (item.toObject().value("type") == "text") return item.toObject().value("text").toString();
    return QStringLiteral("语音 MCP 返回错误。");
}
}

VoiceMcpConfig VoiceMcpConfig::local()
{
    VoiceMcpConfig result;
    const QString project = qEnvironmentVariable("DEEPSEEK_VOICE_HOME", QStringLiteral("D:/DeepSeek Voice"));
    QFile settings(QDir(project).filePath(QStringLiteral("local-settings.json")));
    if (settings.open(QIODevice::ReadOnly))
        result.program = QJsonDocument::fromJson(settings.readAll()).object().value("python").toString();
    result.arguments = QStringList{QDir(project).filePath(QStringLiteral("deepseek_voice_mcp.py"))};
    result.outputDirectory = QDir(project).filePath(QStringLiteral("outputs/mcp"));
    return result;
}

VoiceMcpClient::VoiceMcpClient(VoiceMcpConfig config, QObject* parent)
    : QObject(parent), m_config(std::move(config))
{
    m_deadline.setSingleShot(true);
    connect(&m_deadline, &QTimer::timeout, this, [this] {
        if (m_phase == Stopping)
            m_process.kill();
        else if (m_phase != Stopped)
            fail(QStringLiteral("语音 MCP 超时，下次请求会重新启动。"));
    });
#ifdef Q_OS_WIN
    m_process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) { args->flags |= 0x08000000; });
#endif
    connect(&m_process, &QProcess::started, this, [this] {
        if (m_phase == Stopping) {
            m_process.closeWriteChannel();
            return;
        }
        m_phase = Initializing;
        send(QStringLiteral("initialize"), {{"protocolVersion", "2025-11-25"},
            {"capabilities", QJsonObject{}}, {"clientInfo", QJsonObject{{"name", "QtMusic DeepSeek Voice"}, {"version", "1.0.0"}}}});
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &VoiceMcpClient::readOutput);
    // Consume all diagnostics independently; never interpret library logs as protocol.
    connect(&m_process, &QProcess::readyReadStandardError, this, [this] { m_process.readAllStandardError(); });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            processEnded(QStringLiteral("无法启动语音 MCP：%1").arg(m_process.errorString()));
    });
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
        [this](int, QProcess::ExitStatus) { processEnded(QStringLiteral("语音 MCP 进程已退出。")); });
}

VoiceMcpClient::~VoiceMcpClient()
{
    // At final host destruction the event loop may already be gone. Do not
    // leave the child running, and never start another request during teardown.
    m_deadline.stop();
    disconnect(&m_process, nullptr, this, nullptr);
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(250);
    }
}

void VoiceMcpClient::start()
{
    if (m_phase == Stopping) {
        m_restart = true;
        return;
    }
    if (m_phase != Stopped) return;
    m_restart = false;
    if (m_config.program.isEmpty() || !QFileInfo::exists(m_config.program)) {
        emit failed({}, QStringLiteral("未找到本地语音 Python 环境，请检查 DEEPSEEK_VOICE_HOME 和 local-settings.json。"));
        return;
    }
    m_buffer.clear();
    m_phase = Starting;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
    m_process.setProcessEnvironment(environment);
    m_process.setProgram(m_config.program);
    m_process.setArguments(m_config.arguments);
    m_deadline.start(30000);
    m_process.start();
}

void VoiceMcpClient::send(const QString& method, const QJsonObject& params, bool notification)
{
    QJsonObject message{{"jsonrpc", "2.0"}, {"method", method}, {"params", params}};
    if (!notification) { m_wireId = ++m_counter; message.insert("id", double(m_wireId)); }
    m_process.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
}

bool VoiceMcpClient::synthesize(const QString& text, const QString& requestId)
{
    if (!ready()) return false;
    m_requestId = requestId;
    m_phase = Synthesizing;
    send(QStringLiteral("tools/call"), {{"name", "synthesize_speech"},
        {"arguments", QJsonObject{{"text", text}, {"request_id", requestId}}},
        {"_meta", QJsonObject{{"progressToken", requestId}}}});
    m_deadline.start(m_config.timeoutMs);
    return true;
}

void VoiceMcpClient::readOutput()
{
    if (m_phase == Stopped || m_phase == Stopping) { m_process.readAllStandardOutput(); return; }
    m_buffer += m_process.readAllStandardOutput();
    if (m_buffer.size() > 2 * 1024 * 1024) { fail(QStringLiteral("语音 MCP 输出超过协议限制。")); return; }
    while (m_buffer.contains('\n')) {
        const auto lineEnd = m_buffer.indexOf('\n');
        const auto line = m_buffer.left(lineEnd).trimmed();
        m_buffer.remove(0, lineEnd + 1);
        if (line.isEmpty()) continue;
        QJsonParseError parse;
        const auto document = QJsonDocument::fromJson(line, &parse);
        if (parse.error != QJsonParseError::NoError || !document.isObject() || document.object().value("jsonrpc") != "2.0") {
            fail(QStringLiteral("语音 MCP 的标准输出包含无效协议数据。")); return;
        }
        const auto message = document.object();
        if (message.value("method") == "notifications/progress") {
            const auto params = message.value("params").toObject();
            if (m_phase == Synthesizing && params.value("progressToken").toString() == m_requestId) {
                const auto payload = QJsonDocument::fromJson(params.value("message").toString().toUtf8()).object();
                if (payload.value("request_id").toString() == m_requestId && payload.value("segment").isObject())
                {
                    m_deadline.start(m_config.timeoutMs);
                    emit segmentReady(m_requestId, payload.value("segment").toObject());
                }
            }
            continue;
        }
        if (!message.contains("id") || qint64(message.value("id").toDouble(-1)) != m_wireId) continue;
        if (message.contains("error")) { fail(message.value("error").toObject().value("message").toString()); return; }
        const auto result = message.value("result").toObject();
        if (m_phase == Initializing) {
            if (!result.contains("protocolVersion")) { fail(QStringLiteral("语音 MCP 初始化失败。")); return; }
            send(QStringLiteral("notifications/initialized"), {}, true);
            m_phase = Listing;
            send(QStringLiteral("tools/list"), {});
        } else if (m_phase == Listing) {
            bool available = false;
            for (const auto& tool : result.value("tools").toArray())
                available |= tool.toObject().value("name") == "synthesize_speech";
            if (!available) { fail(QStringLiteral("语音 MCP 缺少 synthesize_speech 工具。")); return; }
            m_phase = Checking;
            send(QStringLiteral("tools/call"), {{"name", "get_voice_status"}, {"arguments", QJsonObject{}}});
        } else if (m_phase == Checking) {
            const auto status = toolObject(result);
            if (result.value("isError").toBool() || !status.value("model_available").toBool() || !status.value("prompt_available").toBool()) {
                fail(QStringLiteral("本地模型或选定声线不可用。")); return;
            }
            m_deadline.stop(); m_phase = Idle;
            emit initialized();
        } else if (m_phase == Synthesizing || m_phase == Cancelling) {
            const bool cancelled = m_phase == Cancelling;
            const auto id = m_requestId;
            m_requestId.clear(); m_deadline.stop(); m_phase = Idle;
            if (cancelled) emit failed(id, QStringLiteral("已停止朗读。"));
            else if (result.value("isError").toBool()) emit failed(id, toolError(result));
            else {
                const auto payload = toolObject(result);
                if (payload.value("request_id").toString() != id || !payload.value("segments").isArray())
                    emit failed(id, QStringLiteral("语音 MCP 返回了不匹配的结果。"));
                else emit synthesisFinished(id, payload);
            }
        }
    }
}

void VoiceMcpClient::cancel()
{
    if (m_phase != Synthesizing) return;
    const auto cancelledWireId = m_wireId;
    m_phase = Cancelling;
    send(QStringLiteral("notifications/cancelled"), {{"requestId", double(cancelledWireId)}, {"reason", "Stop speaking"}}, true);
    m_deadline.start(3000);
}

void VoiceMcpClient::shutdown()
{
    m_restart = false;
    if (m_phase == Stopping) return;
    m_deadline.stop();
    m_requestId.clear();
    m_buffer.clear();
    if (m_process.state() == QProcess::NotRunning) {
        m_phase = Stopped;
        return;
    }
    m_phase = Stopping;
    m_deadline.start(500);
    m_process.closeWriteChannel();
}

void VoiceMcpClient::processEnded(const QString& error)
{
    if (m_phase != Stopping) {
        if (m_phase != Stopped) fail(error);
        return;
    }
    m_deadline.stop();
    m_phase = Stopped;
    // Let Qt finish delivering the old process signals before reusing the pipe.
    if (m_restart)
        QTimer::singleShot(0, this, [this] { if (m_restart) start(); });
}

void VoiceMcpClient::fail(const QString& error)
{
    const auto id = m_requestId;
    shutdown();
    emit failed(id, error.isEmpty() ? QStringLiteral("语音 MCP 请求失败。") : error);
}

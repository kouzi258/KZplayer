#include "sleeptimerplugin.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "qtmusic_tool_readme.h"
#include <QDateTime>
#include <QJsonArray>
#include <QUuid>

SleepTimerPlugin::SleepTimerPlugin() {
    m_alarm.setSingleShot(true);
    m_alarm.setTimerType(Qt::PreciseTimer);
    connect(&m_alarm, &QTimer::timeout, this, &SleepTimerPlugin::fire);
}

QByteArray SleepTimerPlugin::toolReadme() const {
    return QByteArray(qtMusicToolReadme);
}
IHostMusicCommands *SleepTimerPlugin::service() const {
    return qobject_cast<IHostMusicCommands *>(m_host.data());
}
IPlaybackBoundary *SleepTimerPlugin::boundary() const {
    return qobject_cast<IPlaybackBoundary *>(m_player.data());
}

bool SleepTimerPlugin::initialize() {
    auto *host = dynamic_cast<IHostCapabilityProvider *>(core());
    if (!host) return false;
    m_host = host->hostCapability(PluginCapabilities::MusicCommands);
    m_player = host->hostCapability(PluginCapabilities::PlaybackBoundary);
    return service() && boundary();
}

bool SleepTimerPlugin::startPlugin() {
    if (m_owner) return true;
    if (!initialize()) return false;
    m_owner = new QObject(this);
    m_cursor = 0;
    m_quiescing = false;
    service()->observeFeedback(m_owner, [this] { drain(); });
    return true;
}

void SleepTimerPlugin::clearAlarm() {
    m_alarm.stop();
    if (boundary()) boundary()->cancelEndStop(this);
    m_action.clear();
    m_display.clear();
    m_playlistRef.clear();
    m_last.clear();
}

bool SleepTimerPlugin::stopPlugin() {
    if (!m_owner) return true;
    m_quiescing = true;
    clearAlarm();
    cancelPendingOperations();
    if (service()) service()->closeOwner(m_owner);
    delete m_owner;
    m_owner = nullptr;
    return true;
}

bool SleepTimerPlugin::beginQuiesce(const QDeadlineTimer &) {
    m_quiescing = true;
    return true;
}

bool SleepTimerPlugin::resumeAfterRollback() {
    m_quiescing = false;
    return m_owner && service() && boundary();
}

int SleepTimerPlugin::pendingOperationCount() const {
    return int(!m_fireId.isEmpty()) + int(!m_lookup.id.isEmpty());
}

void SleepTimerPlugin::cancelPendingOperations() {
    m_lookup = {};
    m_fireId.clear();
    if (m_owner && service()) service()->cancelOwner(m_owner);
}

bool SleepTimerPlugin::submit(const QString &name, const QJsonObject &args, QString &id) {
    if (!m_owner || !service() || m_quiescing) return false;
    MusicCommandRequest request;
    request.turnId = request.requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request.command = name;
    request.arguments = args;
    id = request.requestId;
    if (service()->submit(m_owner, request)) return true;
    id.clear();
    return false;
}

void SleepTimerPlugin::drain() {
    if (!service() || !m_owner) return;
    const auto page = service()->readFeedback(m_owner, m_cursor, 100);
    m_cursor = page.nextSequence;
    for (const auto &event : page.events) {
        if (event.phase != "completed") continue;
        if (event.requestId == m_fireId) {
            m_fireId.clear();
            m_last = event.outcome == "succeeded" ? tr("上次定时已执行。")
                                                  : tr("上次定时未执行，请检查播放状态和歌单。");
        } else if (event.requestId == m_lookup.id) {
            auto pending = std::move(m_lookup);
            m_lookup = {};
            if (!pending.operation || !pending.done || m_quiescing) continue;
            const auto rows = event.data.value("playlists").toArray();
            const auto row = rows.isEmpty() ? QJsonObject{} : rows.first().toObject();
            const auto ref = row.value("playlistRef").toString();
            QString error;
            QJsonObject result;
            if (event.outcome != "succeeded")
                error = event.code;
            else if (rows.size() != 1 || ref.isEmpty() || event.data.value("hasMore").toBool() ||
                     row.value("name").toString().compare(pending.args.value("playlist").toString(),
                                                          Qt::CaseInsensitive))
                error = "TIMER_PLAYLIST_UNRESOLVED";
            else
                result = arm(pending.args, ref, &error);
            pending.done(result, error);
        }
    }
}

void SleepTimerPlugin::fire() {
    const QJsonObject args =
        m_action == "play" ? QJsonObject{{"playlistRef", m_playlistRef}} : QJsonObject{};
    if (!submit(m_action, args, m_fireId)) m_last = tr("定时未执行，播放器暂不可用。");
    m_action.clear();
    m_playlistRef.clear();
}

QJsonObject SleepTimerPlugin::status() const {
    if (boundary() && boundary()->endStopArmed(this))
        return {{"active", true}, {"message", tr("这首歌播完就停，手动换歌会取消。")}};
    if (!m_fireId.isEmpty()) return {{"active", true}, {"message", tr("正在执行定时任务。")}};
    if (!m_alarm.isActive()) return {{"active", false}, {"message", tr("现在没有定时任务。") + m_last}};
    const int seconds = (m_alarm.remainingTime() + 999) / 1000;
    const auto left = seconds >= 60 ? tr("%1 分钟").arg((seconds + 59) / 60) : tr("%1 秒").arg(seconds);
    return {
        {"active", true}, {"seconds", seconds}, {"message", tr("%1，剩余约 %2。").arg(m_display, left)}};
}

QJsonObject SleepTimerPlugin::arm(const QJsonObject &args, const QString &ref, QString *error) {
    const auto now = QDateTime::currentDateTime();
    auto due = now.addSecs(args.value("seconds").toInt());
    if (args.contains("minuteOfDay")) {
        const int minute = args.value("minuteOfDay").toInt(-1);
        due.setTime(QTime(minute / 60, minute % 60));
        if (due <= now) due = due.addDays(1);
    }
    const auto delay = now.msecsTo(due);
    if (!due.isValid() || delay <= 0 || delay > 25 * 3600000) {
        *error = "INVALID_ARGUMENTS";
        return {};
    }
    clearAlarm();
    m_action = ref.isEmpty() ? args.value("action").toString() : QStringLiteral("play");
    m_playlistRef = ref;
    auto label = m_action == "pause" ? tr("暂停音乐") : tr("继续播放");
    if (!ref.isEmpty()) label = tr("播放歌单《%1》").arg(args.value("playlist").toString());
    m_display = (due.date() == now.date() ? tr("今天 ") : tr("明天 ")) + due.time().toString("HH:mm:ss") +
                " " + label;
    m_alarm.start(int(delay));
    return status();
}

QJsonObject SleepTimerPlugin::invokeTool(const QString &name, const QJsonObject &args, QString *error) {
    if (!m_owner || m_quiescing || !service() || !boundary()) {
        *error = "PLUGIN_TOOL_UNAVAILABLE";
        return {};
    }
    if (name == "plugin.timer.status") return status();
    if (pendingOperationCount()) {
        *error = "TIMER_BUSY";
        return {};
    }
    if (name == "plugin.timer.cancel") {
        clearAlarm();
        return {{"active", false}, {"message", tr("已取消电脑上的播放定时。")}};
    }
    if (name == "plugin.timer.end") {
        if (!boundary()->armEndStop(this)) {
            *error = "NO_CURRENT_TRACK";
            return {};
        }
        m_alarm.stop();
        m_action.clear();
        m_playlistRef.clear();
        m_last.clear();
        return status();
    }
    if ((name == "plugin.timer.after" || name == "plugin.timer.at") && !args.contains("playlist") &&
        (args.value("action") == "pause" || args.value("action") == "resume"))
        return arm(args, {}, error);
    *error = "INVALID_ARGUMENTS";
    return {};
}

void SleepTimerPlugin::invokeToolAsync(QObject *operation, const QString &name, const QJsonObject &args,
                                       Completion done) {
    if (!args.contains("playlist")) {
        QString code;
        const auto result = invokeTool(name, args, &code);
        done(result, code);
        return;
    }
    if (pendingOperationCount()) {
        done({}, "TIMER_BUSY");
        return;
    }
    if (!operation || (name != "plugin.timer.after" && name != "plugin.timer.at") ||
        args.value("action") != "resume" || args.value("playlist").toString().trimmed().isEmpty()) {
        done({}, "INVALID_ARGUMENTS");
        return;
    }
    // Lookup and later playback share a private command owner. Account changes
    // invalidate its reference. The timer never stores a media path or token.
    m_lookup = {{}, operation, args, std::move(done)};
    if (!submit("playlist.list", {{"name", args.value("playlist")}, {"limit", 2}}, m_lookup.id)) {
        auto pending = std::move(m_lookup);
        m_lookup = {};
        pending.done({}, "PROVIDER_UNAVAILABLE");
    }
}

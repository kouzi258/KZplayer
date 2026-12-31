#include "assistantchatruntime.h"
#include "directpluginplan.h"
#include "spokenplan.h"
#include "interface/PetReplyActions.h"
#include "music_commands/musiccommandcatalog.h"
#include "music_commands/musiccommandruntime.h"
#include <QFile>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSettings>
#include <QUuid>

static void initializeAssistantResources()
{
    Q_INIT_RESOURCE(assistant);
}
namespace
{
QString environmentValue(const QString &name)
{
    QString value = qEnvironmentVariable(name.toUtf8().constData()).trimmed();
#ifdef Q_OS_WIN
    if (value.isEmpty())
    {
        QSettings environment(QStringLiteral("HKEY_CURRENT_USER\\Environment"),
                              QSettings::NativeFormat);
        value = environment.value(name).toString().trimmed();
    }
#endif
    return value;
}
QString functionName(QString command)
{
    return "music_" + command.replace('.', '_');
}
bool isTransport(const QString &command)
{
    return command == "play" || command == "pause" || command == "resume" || command == "stop" ||
           command == "next" || command == "previous" || command == "volume.set" ||
           command == "mute.set" || command == "mode.set" ||
           command == "video.play" || command == "video.open" || command == "video.pause" ||
           command == "video.resume" || command == "video.stop";
}
struct VideoIntent
{
    QSet<QString> writes, sources;
    QString musicText;
    bool mentioned = false;
};
const QRegularExpression &quotedText()
{
    static const QRegularExpression expression(
        QStringLiteral("“[^”]*”|「[^」]*」|《[^》]*》|\"[^\"]*\"|`[^`]*`|'[^']*'"));
    return expression;
}
bool videoPath(const QString &source)
{
    static const QRegularExpression extension(
        QStringLiteral("\\.(mp4|mkv|avi|mov|flv|webm|wmv|ts|m4v|mpeg|mpg|m3u8)$"),
        QRegularExpression::CaseInsensitiveOption);
    return extension.match(source).hasMatch();
}
bool explicitSource(const QString &source)
{
    static const QRegularExpression url(QStringLiteral("^[a-z][a-z0-9+.-]*://"),
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression local(QStringLiteral("^(?:[a-z]:[\\\\/]|[\\\\/]|\\.{1,2}[\\\\/])"),
                                           QRegularExpression::CaseInsensitiveOption);
    return url.match(source).hasMatch() || local.match(source).hasMatch() || videoPath(source);
}
bool retracted(const QString &clause)
{
    static const QRegularExpression denial(QStringLiteral(
        "没(?:有)?(?:让|叫|说|要求|打算|想要)|不是(?:要|想|让|叫|说)|暂时不|先不|并不想|不许|不准"));
    return denial.match(clause).hasMatch();
}

VideoIntent videoIntent(const QString &text)
{
    VideoIntent result;
    static const QRegularExpression sourceToken(QStringLiteral(
        "[a-z][a-z0-9+.-]*://[^\\s\\\"'`<>“”「」《》，。！？；]+|"
        "[A-Za-z]:[\\\\/][^\\s\\\"'`<>“”「」《》，。！？；]+|"
        "(?<![^\\s])[^\\s\\\"'`<>“”「」《》，。！？；]*[\\\\/][^\\s\\\"'`<>“”「」《》，。！？；]+|"
        "(?<![^\\s])[^\\s\\\"'`<>“”「」《》，。！？；]+\\.(?:mp4|mkv|avi|mov|flv|webm|wmv|ts|m4v|mpeg|mpg|m3u8)(?=$|[\\s，。！？；])"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression videoWord(QStringLiteral("视频|(?<![a-z0-9])(?:mv|video)(?![a-z0-9])"),
                                               QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression excluded(QStringLiteral(
        "不要|别|不(?:要|想|用|必|需要)?(?:.{0,3})(?:播|放|暂停|停止|继续|恢复|打开|选择)|"
        "如果|假如|假设|比如|例如|只是聊天|只想聊天|只聊|怎么|如何|教程|介绍|解释|谈谈|聊聊|"
        "喜欢|听说|她说|他说|这句|意思|讨论|关于|"
        "\\b(don't|do not|never|if|example|just chat|how to)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    // Quoted sources may contain spaces and punctuation. Replace quotes/tokens
    // before splitting clauses, so signed URLs cannot introduce action words.
    QString masked = text;
    QHash<QString, QString> sourceMarkers;
    auto mask = [&](const QRegularExpression &pattern, bool quoted) {
        auto matches = pattern.globalMatch(masked);
        QList<QRegularExpressionMatch> found;
        while (matches.hasNext()) found.append(matches.next());
        for (auto it = found.crbegin(); it != found.crend(); ++it) {
            QString candidate = it->captured();
            if (quoted) candidate = candidate.mid(1, candidate.size() - 2);
            QString replacement = QStringLiteral(" 名称 ");
            if (explicitSource(candidate)) {
                replacement = QStringLiteral(" QTMV_%1 ")
                    .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
                sourceMarkers.insert(replacement.trimmed(), candidate);
            }
            masked.replace(it->capturedStart(), it->capturedLength(), replacement);
        }
    };
    mask(quotedText(), true);
    mask(sourceToken, false);
    const auto trimmed = masked.trimmed();
    const bool question = trimmed.endsWith('?') || trimmed.endsWith(u'？');
    for (const QString &clause : masked.split(QRegularExpression(QStringLiteral("[，。！？；,;\\n]")))) {
        QSet<QString> sources;
        for (auto it = sourceMarkers.cbegin(); it != sourceMarkers.cend(); ++it)
            if (clause.contains(it.key())) sources.insert(it.value());
        if (!videoWord.match(clause).hasMatch() && sources.isEmpty()) {
            if (!question) result.musicText += clause + QStringLiteral("，");
            continue;
        }
        result.mentioned = true;
        if (question || retracted(clause) || excluded.match(clause).hasMatch()) continue;
        const auto matches = [&](const QString &pattern) {
            return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption)
                .match(clause).hasMatch();
        };
        if (matches(QStringLiteral("暂停|\\bpause\\b"))) result.writes.insert("video.pause");
        else if (matches(QStringLiteral("停止|停掉|关掉|\\bstop\\b"))) result.writes.insert("video.stop");
        else if (matches(QStringLiteral("继续|恢复|\\bresume\\b"))) result.writes.insert("video.resume");
        else if (matches(QStringLiteral("打开|选择|挑选|\\bopen\\b")) && sources.isEmpty())
            result.writes.insert("video.open");
        else if (matches(QStringLiteral("播放|放|打开|\\bplay\\b"))) {
            result.writes.insert("video.play");
            result.sources.unite(sources);
        }
    }
    return result;
}
bool claimsPlayback(const QString &reply)
{
    static const QRegularExpression claim(
        QStringLiteral("正在播放|播放中|已经.{0,4}(播放|暂停|停止)|已.{0,4}(播放|暂停|停止)|"
                       "开始播放|恢复播放|继续播放|\\b(now playing|is playing|started playing)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression qualified(
        QStringLiteral("(没有|还没|未|不|无法).{0,4}(播放|暂停|停止)|是否|吗|如果|假如|"
                       "\\b(not|isn't|if)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    for (const auto &clause : reply.split(QRegularExpression(QStringLiteral("[，。！？；,;\\n]"))))
        if (claim.match(clause).hasMatch() && !qualified.match(clause).hasMatch())
            return true;
    return false;
}
} // namespace
QString AssistantModelConfig::environmentKey()
{
    for (const auto &name : {QStringLiteral("TalkModel Api"), QStringLiteral("TALKMODEL_API_KEY"),
                             QStringLiteral("DASHSCOPE_API_KEY")})
    {
        const auto key = environmentValue(name);
        if (!key.isEmpty())
            return key;
    }
    return {};
}
AssistantChatRuntime::AssistantChatRuntime(QObject *commandObject, QString path, bool writable,
                                           std::function<qint64()> revisionReader, QObject *parent,
                                           AssistantModelConfig config,
                                           QNetworkAccessManager *network)
    : QObject(parent), m_commands(commandObject),
      m_history(std::make_unique<ChatHistoryStore>(path, writable)), m_config(std::move(config)),
      m_network(network ? network : new QNetworkAccessManager(this)),
      m_revisionReader(std::move(revisionReader))
{
    initializeAssistantResources();
    m_visibleAfterOrdinal = m_history->lastOrdinal();
    m_sessionId = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    m_startedUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    const int hour = QTime::currentTime().hour();
    const QString salutation = hour < 6 ? QStringLiteral("夜深啦")
                               : hour < 12 ? QStringLiteral("早上好")
                               : hour < 18 ? QStringLiteral("下午好") : QStringLiteral("晚上好");
    m_startupGreeting = {{"id", "greeting-" + m_sessionId},
        {"reply", salutation + QStringLiteral("～小汐来陪你啦！今天想听点什么，还是先和我聊聊天？")},
        {"emotion", "happy"}, {"bubble", true}, {"createdUtc", m_startedUtc}};
    if (!m_config.keyReader)
        m_config.keyReader = &AssistantModelConfig::environmentKey;
    m_deadline.setSingleShot(true);
    connect(&m_deadline, &QTimer::timeout, this, [this] {
        finish(QStringLiteral(
            "等回复等得有点久了，请稍后再试。已经提交的音乐操作可能已生效，可用 /status 查看。"));
    });
    if (auto *host = commands())
        host->observeFeedback(this, [this] { drainFeedback(); });
    if (auto *runtime = qobject_cast<MusicCommandRuntime *>(commandObject))
        connect(runtime, &MusicCommandRuntime::catalogChanged, this,
                &AssistantChatRuntime::changed, Qt::QueuedConnection);
    if (commandObject)
        connect(commandObject, &QObject::destroyed, this, [this] {
            if (m_busy)
                finish(QStringLiteral("音乐服务已关闭，本轮已停止。"));
        });
}
AssistantChatRuntime::~AssistantChatRuntime()
{
    if (m_busy)
        cancelReply();
    abandonNetwork();
    if (auto *host = commands())
        host->closeOwner(this);
}
IHostMusicCommands *AssistantChatRuntime::commands() const
{
    return m_commands ? qobject_cast<IHostMusicCommands *>(m_commands.data()) : nullptr;
}
QObject *AssistantChatRuntime::createPrivateChat()
{
    if (!commands()) return nullptr;
    auto *session = new AssistantChatRuntime(m_commands, QStringLiteral(":memory:"), true,
                                            m_revisionReader, this, m_config, m_network);
    connect(this, &AssistantChatRuntime::contextInvalidated, session, &AssistantChatRuntime::invalidateContext);
    return session;
}
void AssistantChatRuntime::invalidateContext()
{
    m_library.reset();
    cancelReply();
    emit contextInvalidated();
}
QStringList AssistantChatRuntime::availableTools() const
{
    QStringList names;
    if (auto *host = commands())
        for (const auto &entry : host->commandCatalog())
            names.append(entry.toObject().value("name").toString());
    return names;
}
QJsonArray AssistantChatRuntime::history() const
{
    // UI projection only. The persistent archive is still used by context().
    auto turns = m_history->history(60, m_visibleAfterOrdinal);
    for (int i = 0; i < turns.size(); ++i) {
        auto turn = turns.at(i).toObject();
        if (turn.value("kind") == "heartbeat") { turn.insert("user", ""); turns[i] = turn; }
    }
    return turns;
}
QJsonObject AssistantChatRuntime::chatState() const
{
    QJsonArray prompts;
    bool localTools = false;
    if (auto *host = commands()) {
        QMultiMap<int, QString> ordered;
        for (const auto &v : host->commandCatalog()) {
            const auto tool = v.toObject();
            if (tool.value("direct").toArray().isEmpty() && !tool.value("localIntents").toBool()) continue;
            localTools = true;
            const auto examples = tool.value("examples").toArray();
            if (examples.isEmpty() || !examples.first().isString()) continue;
            const auto sample = examples.first().toString().trimmed();
            if (!sample.isEmpty() && sample.size() <= 64 && !sample.startsWith('/'))
                ordered.insert(tool.value("suggest").toInt(100), sample);
        }
        for (const auto &sample : ordered) {
            if (!prompts.contains(sample)) prompts.append(sample);
            if (prompts.size() >= 14) break;
        }
    }
    return {{"busy", m_busy},
            {"configured", !m_config.keyReader().isEmpty()},
            {"localTools", localTools}, {"prompts", prompts}, {"localTurn", m_directTurn},
            {"writable", m_history->writable()},
            {"status", m_status},
            {"error", m_error},
            {"greeting", m_startupGreeting},
            {"model", m_config.model}, {"thinking", true}, {"heartbeat", m_busy && m_heartbeat}};
}
QMetaObject::Connection AssistantChatRuntime::observeChat(QObject *context,
                                                          std::function<void()> callback)
{
    if (!context || !callback)
        return {};
    return connect(this, &AssistantChatRuntime::changed, context, std::move(callback));
}
static QString positiveControlText(QString intent)
{
    if (intent.trimmed().endsWith('?') || intent.trimmed().endsWith(u'？')) return {};
    // Quoted titles/names do not grant actions, but must not block the surrounding request.
    intent.replace(QRegularExpression(
                       QStringLiteral("“[^”]*”|「[^」]*」|《[^》]*》|\"[^\"]*\"|`[^`]*`|'[^']*'")),
                   QStringLiteral(" 名称 "));
    if (QRegularExpression(QStringLiteral("如果|假如|假设|比如|例如|\\b(if|example)\\b"),
                           QRegularExpression::CaseInsensitiveOption)
            .match(intent)
            .hasMatch())
        return {};
    static const QRegularExpression excluded(
        QStringLiteral("不要|别.{0,3}(播|放|暂停|停止|创建|创造|新建|建立|生成|制作|做|建|加歌|切|换|调|静音|打开|开启|取消)|"
                       "不.{0,3}(播|放|暂停|停止|继续|创建|创造|新建|建立|生成|制作|做|建|加歌|切|换|调|静音|打开|开启|取消)|不需要|"
                       "不用|不想|不必|别动|只是聊天|只想聊天|只聊|"
                       "怎么|如何|教程|介绍|解释|这句|讨论|她说|他说|"
                       "\\b(don't|do not|never|if|example|just chat)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    QStringList positive;
    for (const auto &clause : intent.split(QRegularExpression(QStringLiteral("[，。！？；,;\\n]"))))
        if (!retracted(clause) && !excluded.match(clause).hasMatch())
            positive.append(clause);
    return positive.join(QStringLiteral("，"));
}

// Validate the model's arguments as well as the command name. Only this turn's
// positive clauses can choose a destination, direction or value.
static bool controlArgumentsMatch(const QString& intent, const QString& command,
                                  const QJsonObject& args, const QJsonObject& volumeReference)
{
    const auto matches = [&](const QString& pattern) {
        return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption).match(intent).hasMatch();
    };
    if (command == "app.open") {
        const QList<QPair<QString, QString>> destinations{
            {"server", QStringLiteral("服务器|音乐馆|server")},
            {"assistant", QStringLiteral("音乐助手|助手页面|assistant")},
            {"downloads", QStringLiteral("下载管理|downloads")},
            {"plugins", QStringLiteral("插件管理|plugins")},
            {"settings", QStringLiteral("设置|settings")}};
        for (const auto& clause : intent.split(QRegularExpression(QStringLiteral("[，,]")))) {
            if (!QRegularExpression(QStringLiteral("打开|进入|显示|去|查看|\\bopen\\b"),
                    QRegularExpression::CaseInsensitiveOption).match(clause).hasMatch()) continue;
            for (const auto& destination : destinations)
                if (QRegularExpression(destination.second, QRegularExpression::CaseInsensitiveOption).match(clause).hasMatch()) {
                    if (args.value("page") == destination.first) return true;
                    break;
                }
        }
        return false;
    }
    if (command == "mute.set") {
        const bool unmute = matches(QStringLiteral("取消静音|解除静音|关闭静音|恢复声音|打开声音|\\bunmute\\b"));
        return args.value("muted").toBool() != unmute;
    }
    if (command == "mode.set") {
        QSet<QString> modes;
        if (matches(QStringLiteral("单曲循环|repeat one"))) modes.insert("repeat-one");
        if (matches(QStringLiteral("列表循环|repeat all"))) modes.insert("loop");
        if (matches(QStringLiteral("随机播放|shuffle"))) modes.insert("random");
        return modes.size() == 1 && modes.contains(args.value("mode").toString());
    }
    if (command != "volume.set") return true;
    // Restrict number parsing to the volume clause, never a song title or another action.
    QString volumeText;
    for (const auto& clause : intent.split(QRegularExpression(QStringLiteral("[，,]"))))
        if (QRegularExpression(QStringLiteral("音量|声音|volume"), QRegularExpression::CaseInsensitiveOption).match(clause).hasMatch())
            volumeText += clause;
    const auto number = QRegularExpression(QStringLiteral("[-+]?[0-9]+(?:\\.[0-9]+)?|[零一二两三四五六七八九十百]+")).match(volumeText);
    const auto volumeMatches = [&](const QString& pattern) {
        return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption).match(volumeText).hasMatch();
    };
    const bool up = volumeMatches(QStringLiteral("调大|提高|增大|大一|高一|raise|increase"));
    const bool down = volumeMatches(QStringLiteral("调小|降低|减小|小一|低一|lower|decrease"));
    // "一点" indicates a relative adjustment, not an absolute volume of one.
    const bool relative = up != down && !volumeMatches(QStringLiteral("调到|设为|设置为|调为|设置到|调成|到\\s*[0-9零一二两三四五六七八九十百]"));
    if (!relative && number.hasMatch()) {
        const auto token = number.captured();
        bool numeric = false;
        int requested = token.toInt(&numeric);
        if (!numeric) {
            if (token.contains(QRegularExpression(QStringLiteral("[0-9]")))) return false;
            const QString digits = QStringLiteral("零一二三四五六七八九");
            const auto digit = [&](QChar ch) { return ch == QChar(u'两') ? 2 : digits.indexOf(ch); };
            if (token == QStringLiteral("一百")) requested = 100;
            else if (token.size() == 1 && token != QStringLiteral("十")) requested = digit(token[0]);
            else {
                const auto parts = token.split(QChar(u'十'));
                if (parts.size() != 2 || parts[0].size() > 1 || parts[1].size() > 1) return false;
                const int tens = parts[0].isEmpty() ? 1 : digit(parts[0][0]);
                const int units = parts[1].isEmpty() ? 0 : digit(parts[1][0]);
                if (tens < 1 || units < 0) return false;
                requested = tens * 10 + units;
            }
        }
        return args.value("value").toInt() == requested;
    }
    if (number.hasMatch() && !(number.captured() == QStringLiteral("一") && volumeText.contains(QStringLiteral("一点"))))
        return false; // An explicit relative amount needs an exact request, not an invented small step.
    if (!relative || !volumeReference.value("volume").isDouble()) return false;
    const int baseline = volumeReference.value("volume").toInt();
    const int delta = args.value("value").toInt() - baseline;
    return up ? delta >= 0 && delta <= 10 : delta <= 0 && delta >= -10;
}

QSet<QString> AssistantChatRuntime::allowedWrites(const QString &text)
{
    const auto video = videoIntent(text);
    QSet<QString> allowed = video.writes;
    const auto intent = positiveControlText(video.musicText);
    // A disabled or absent device plugin must not redirect a device command
    // to the desktop transport. Device plugins authorize their own arguments.
    static const QRegularExpression device(QStringLiteral("音箱|灵犀板|板子|灵犀"));
    if (device.match(intent).hasMatch()) return allowed;
    const auto matches = [&](const QString &pattern) {
        return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption)
            .match(intent)
            .hasMatch();
    };
    if (matches(QStringLiteral("播放|放(?!入|进|到).{0,4}(歌|音乐|一首|点|首)|来.{0,3}(首|点音乐)|听.{0,3}(首|"
                               "点音乐)|\\bplay\\b")))
        allowed.insert("play");
    if (matches(QStringLiteral("暂停|\\bpause\\b")))
    {
        allowed.insert("pause");
        allowed.remove("play");
    }
    if (matches(QStringLiteral("继续.{0,3}(播|听)|恢复.{0,3}播放|\\bresume\\b")))
    {
        allowed.insert("resume");
        allowed.remove("play");
    }
    if (matches(QStringLiteral("停止.{0,3}(播放|音乐)|停歌|关掉音乐|\\bstop\\b")))
    {
        allowed.insert("stop");
        allowed.remove("play");
    }
    if (matches(QStringLiteral("下一首|下首|切歌|换一首|\\bnext(?: track| song)?\\b"))) {
        allowed.insert("next"); allowed.remove("play");
    }
    if (matches(QStringLiteral("上一首|上首|\\bprevious(?: track| song)?\\b"))) {
        allowed.insert("previous"); allowed.remove("play");
    }
    if (matches(QStringLiteral("(?:音量|声音).{0,8}(?:调|设|大|小|高|低|[0-9])|"
                               "(?:调大|调小|提高|降低|设置).{0,5}(?:音量|声音)|"
                               "\\b(?:set|raise|lower|increase|decrease).{0,15}volume\\b")))
        allowed.insert("volume.set");
    if (matches(QStringLiteral("静音|恢复声音|打开声音|\\b(?:mute|unmute)\\b")))
        allowed.insert("mute.set");
    if (matches(QStringLiteral("(?:开启|切换|改成|改为|设置|用|开始).{0,6}(?:随机播放|单曲循环|列表循环)|"
                               "^(?:请|帮我)?(?:随机播放|单曲循环|列表循环)[，\\s]*$|\\b(?:shuffle|repeat one|repeat all)\\b"))) {
        allowed.insert("mode.set"); allowed.remove("play");
    }
    if (matches(QStringLiteral("(?:打开|进入|显示|去|查看).{0,6}(?:设置|服务器|音乐馆|音乐助手|助手页面|下载管理|插件管理)|"
                               "\\bopen.{0,12}(?:settings|server|assistant|downloads|plugins)\\b")))
        allowed.insert("app.open");
    if (matches(QStringLiteral("(创建|创造|新建|建立|生成|制作|建个|建一|做个|做一|整理).{0,100}歌单|新歌单|\\b("
                               "create|make).{0,100}playlist\\b")))
        allowed.insert("playlist.create");
    if (matches(QStringLiteral("(加|添|放入|收进|收集|整理).{0,100}(歌单|歌曲|首)|歌单.{0,100}(加|"
                               "放入|收集)|歌曲.{0,100}(加入|放进|放入|收进)|\\badd\\b")))
        allowed.insert("playlist.add");
    if (allowed.contains("playlist.add"))
        allowed.insert("playlist.addselection");
    return allowed;
}
void AssistantChatRuntime::preparePluginTools(const QString& text)
{
    m_pluginArguments.clear();
    m_pluginResults.clear();
    m_toolGenerations.clear();
    auto* host = commands();
    if (m_heartbeat || !host) return;
    QString remaining = text;
    const auto clauses = m_controlIntent.split(QRegularExpression(QStringLiteral("[，,]")), Qt::SkipEmptyParts);
    for (const auto& entry : host->commandCatalog()) {
        const auto tool = entry.toObject();
        const auto name = tool.value("name").toString();
        if (tool.contains("generation")) m_toolGenerations.insert(name, tool.value("generation").toString());
        if (name.startsWith("plugin.") && !tool.value("localOnly").toBool())
            m_knownPluginIntents.insert(name, tool);
    }
    // Retain prior intent descriptions only to explain unavailable tools. They
    // cannot grant a write or enter the model catalog after the plugin retires.
    for (auto it = m_knownPluginIntents.cbegin(); it != m_knownPluginIntents.cend(); ++it) {
        const auto& name = it.key();
        for (const auto& rule : it.value().value("intents").toArray()) {
            const auto intent = rule.toObject();
            const QRegularExpression expression(intent.value("match").toString(), QRegularExpression::CaseInsensitiveOption);
            if (expression.pattern().isEmpty() || !expression.isValid()) continue;
            for (const auto& clause : clauses) {
                static const QRegularExpression nonRequest(QStringLiteral(
                    "别|不要|不(?:要|用|调|设|想|是|以)|能不能用.+吗|什么|多少|几倍|支持|查询|查看|吗|么|[?？]"));
                const auto match = expression.match(clause);
                if (!match.hasMatch() || match.captured().isEmpty()) continue;
                remaining.replace(match.captured(), QString(), Qt::CaseInsensitive);
                if (!it.value().value("readOnly").toBool() && nonRequest.match(clause).hasMatch()) continue;
                QJsonValue args = intent.value("arguments").isObject() ? intent.value("arguments") : QJsonValue(QJsonValue::Null);
                const auto numberKey = intent.value("integer").toString();
                const auto textKey = intent.value("text").toString();
                if (!numberKey.isEmpty() || !textKey.isEmpty()) {
                    const auto phrase = match.captured(1).trimmed();
                    if (phrase.isEmpty()) continue;
                    QJsonObject captured = args.toObject();
                    if (!numberKey.isEmpty()) captured.insert(numberKey, DirectPluginPlan::number(phrase));
                    if (!textKey.isEmpty()) captured.insert(textKey, phrase);
                    if (!validateMusicCommand(name,captured,{it.value()}).isEmpty()) continue;
                    args = captured;
                }
                auto& options = m_pluginArguments[name];
                if (!options.contains(args)) options.append(args);
            }
        }
    }
    if (remaining != text) {
        m_allowedWrites = allowedWrites(remaining);
        for (auto it = m_pluginArguments.cbegin(); it != m_pluginArguments.cend(); ++it)
            if (it.value().size() == 1 && m_toolGenerations.contains(it.key())
                && !m_knownPluginIntents.value(it.key()).value("readOnly").toBool()) m_allowedWrites.insert(it.key());
    }
}

QString AssistantChatRuntime::pluginFeedback() const
{
    QStringList rows;
    for (auto it = m_pluginArguments.cbegin(); it != m_pluginArguments.cend(); ++it) {
        const auto result = m_pluginResults.value(it.key());
        if (!m_toolGenerations.contains(it.key())) rows << musicCommandErrorText("PLUGIN_TOOL_UNAVAILABLE");
        else if (it.value().size() > 1) rows << QStringLiteral("请明确本次插件操作使用哪一个参数。");
        else if (result.isEmpty()) rows << QStringLiteral("本次插件操作尚未执行。");
        else if (result.value("outcome") != "succeeded") rows << musicCommandErrorText(result.value("code").toString());
        else rows << result.value("data").toObject().value("message").toString(QStringLiteral("插件操作已完成。"));
    }
    return rows.join('\n');
}

QString AssistantChatRuntime::systemPrompt() const
{
    QFile file(QStringLiteral(":/music_assistant/whale-girl.json"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QStringLiteral("以下 JSON 是你的人设、工具使用规则和最终回复格式，请遵守。\n") +
           QString::fromUtf8(file.readAll()) + QStringLiteral("\n本轮宿主允许的写操作：") +
           QStringList(m_allowedWrites.values()).join(',') +
           QStringLiteral(
               "。未列出的写操作不可用；不明确时请询问用户。明确音量数字必须原值执行；"
               "调大或调小一点须先 status 查询，整轮最多调整 10，不能连续叠加。"
               "页面、静音和循环模式必须对应本轮请求。最多 8 次工具调用。最终输出 JSON。");
}
QJsonArray AssistantChatRuntime::modelTools() const
{
    QJsonArray tools;
    if (m_heartbeat) return tools;
    if (auto *host = commands())
        for (const auto &entry : host->commandCatalog())
        {
            const auto command = entry.toObject();
            const auto name = command.value("name").toString();
            if (command.value("localOnly").toBool() && !command.value("readOnly").toBool()) continue;
            if (command.contains("generation") && command.value("generation").toString() != m_toolGenerations.value(name))
                continue;
            if (m_videoOnlyTurn && !name.startsWith("video."))
                continue;
            if (!command.value("readOnly").toBool(true) && !m_allowedWrites.contains(name))
                continue;
            if (name == "video.play" && m_videoSources.isEmpty())
                continue;
            tools.append(QJsonObject{
                {"type", "function"},
                {"function", QJsonObject{{"name", functionName(name)},
                                         {"description", command.value("description")},
                                         {"parameters", command.value("parameters")}}}});
        }
    return tools;
}
bool AssistantChatRuntime::sendMessage(const QString &input, QString *error)
{
    if (m_busy && m_heartbeat) cancelIdleHeartbeat();
    return startTurn(input, false, error);
}
bool AssistantChatRuntime::sendIdleHeartbeat()
{
    return startTurn(QStringLiteral("【客户端自动心跳，不是用户发言】用户已有五分钟没有与播放器或桌宠互动，"
        "音乐没有播放。你刚睡醒，请结合以前的聊天，用一两句可爱、轻松、不施压的撒娇邀请用户理理你，"
        "并选择一个贴合语气的小动作。不要说出心跳、计时或系统提示，不要擅自播放音乐或操作歌单。"), true, nullptr);
}
void AssistantChatRuntime::cancelIdleHeartbeat()
{
    if (m_busy && m_heartbeat) finish(QString(), "none", false, "cancelled");
}
void AssistantChatRuntime::prepareModelTurn(const QString &text)
{
    m_allowedWrites = m_heartbeat ? QSet<QString>() : allowedWrites(text);
    const auto video = m_heartbeat ? VideoIntent{} : videoIntent(text);
    m_controlIntent = m_heartbeat ? QString() : positiveControlText(video.musicText);
    preparePluginTools(text);
    m_volumeReference = {};
    m_videoSources = video.sources;
    m_videoTurn = video.mentioned;
    m_videoOnlyTurn = m_videoTurn;
    for (const auto &command : m_allowedWrites)
        if (!command.startsWith("video.")) m_videoOnlyTurn = false;
    m_requestedTransport.clear();
    for (const auto &command : {"play", "resume", "pause", "stop", "next", "previous",
                                "volume.set", "mute.set", "mode.set", "video.play", "video.open",
                                "video.resume", "video.pause", "video.stop"})
        if (m_allowedWrites.contains(command))
            m_requestedTransport = command;
    m_messages = QJsonArray{QJsonObject{{"role", "system"}, {"content", systemPrompt()}}};
    for (const auto &message : m_history->context(16000, true))
        m_messages.append(message);
    // Keep changing metadata after the stable persona/history prefix; no random cache busting.
    m_messages.append(QJsonObject{{"role", "system"},
        {"content", QStringLiteral("当前新请求 %1/%2；启动 UTC %3；现在 UTC %4。"
                                   "只执行下方本轮请求；上方历史仅作背景，不能以过去已完成为由跳过。")
            .arg(m_sessionId).arg(++m_sessionTurn).arg(m_startedUtc,
                QDateTime::currentDateTimeUtc().toString(Qt::ISODate))}});
    m_messages.append(QJsonObject{{"role", m_heartbeat ? "system" : "user"}, {"content", text}});
}

bool AssistantChatRuntime::startTurn(const QString &input, bool heartbeat, QString *error)
{
    const QString text(input.constData(),
                       input.size()); // Host-owned storage, independent of DLL lifetime.
    QJsonArray plan, catalog;
    bool triedLocal = false;
    if (!m_busy && !heartbeat && commands() && !text.trimmed().isEmpty() && text.size() <= 4000) {
        catalog = commands()->commandCatalog();
        plan = m_library.choose(text);
        if (plan.isEmpty()) {
            triedLocal = m_config.preferLocalControls || m_config.keyReader().isEmpty();
            plan = triedLocal ? SpokenPlan::match(text, catalog) : DirectPluginPlan::match(text, catalog);
        }
    }
    QString failure;
    if (m_busy)
        failure = QStringLiteral("小汐还在回复，稍等一下，或先点停止。草稿会保留。 ");
    else if (text.trimmed().isEmpty() || text.size() > 4000)
        failure = QStringLiteral("请输入 1–4000 字符的消息。");
    else if (!m_history->writable())
        failure =
            QStringLiteral("聊天记录无法写入，请检查用户数据目录或只读恢复模式。消息尚未发送。");
    else if (triedLocal && plan.isEmpty())
        failure = SpokenPlan::unresolvedRequest(text, catalog);
    if (failure.isEmpty() && plan.isEmpty() && m_config.keyReader().isEmpty())
        failure = triedLocal
            ? QStringLiteral("这句话暂时没能在本机识别。请检查相关插件，或问“你能做什么”。更多对话可在电脑上配置 TalkModel Api 或 DASHSCOPE_API_KEY。")
            : QStringLiteral("请在电脑上配置 TalkModel Api 或 DASHSCOPE_API_KEY 后重试。");
    else if (failure.isEmpty() && plan.isEmpty() && (m_config.endpoint.scheme() != "https" || m_config.endpoint.host().isEmpty() ||
             !m_config.endpoint.userInfo().isEmpty()))
        failure = QStringLiteral("模型接口必须是有效的 HTTPS 地址。");
    if (!failure.isEmpty())
    {
        if (error)
            *error = failure;
        return false;
    }
    m_turn = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_heartbeat = heartbeat;
    m_responseAction = "none";
    // A complete local plan never needs model prompts or prior dialogue.
    if (plan.isEmpty()) prepareModelTurn(text);
    if (!m_history->beginTurn(m_turn, text, heartbeat ? "heartbeat" : "user"))
    {
        if (error)
            *error = QStringLiteral("保存聊天记录失败，消息尚未发送。");
        return false;
    }
    m_busy = true;
    m_formatRepair = false;
    m_actionRepair = false;
    m_requireTool = false;
    m_verifyingPlayback = false;
    m_transportCommand.clear();
    m_transportResult = {};
    m_pageResult = {};
    m_lastToolFailure = {};
    m_error.clear();
    m_tools = {};
    m_writeResults.clear();
    m_toolCount = 0;
    m_pendingRequest.clear();
    m_revision = m_revisionReader ? m_revisionReader() : -1;
    m_deadline.start(m_config.turnTimeoutMs);
    m_directTurn = !plan.isEmpty();
    if (!heartbeat) m_library.reset();
    m_directReplies.clear();
    if (m_directTurn) {
        m_allowedWrites.clear();
        m_pluginArguments.clear();
        m_pluginResults.clear();
        m_toolGenerations.clear();
        m_videoSources.clear();
        m_videoOnlyTurn = false; // Every local step has already matched one complete clause.
        const auto prompt = m_library.clarification(plan);
        if (!prompt.isEmpty()) {
            m_directReplies.append(prompt);
            plan = {};
        }
        m_tools = plan;
        for (const auto &value : plan) {
            const auto item = value.toObject();
            const auto name = item.value("name").toString();
            if (name == "video.play") m_videoSources = videoIntent(text).sources;
            m_allowedWrites.insert(name);
            m_toolGenerations.insert(name, item.value("generation").toString());
        }
        const auto turn = m_turn;
        QTimer::singleShot(0,this,[this,turn]{if (m_busy && m_turn==turn)runNextTool();});
    } else requestCompletion();
    return true;
}
void AssistantChatRuntime::requestCompletion()
{
    if (!m_busy)
        return;
    const QString key = m_config.keyReader();
    if (key.isEmpty())
    {
        finish(QStringLiteral("模型密钥已不可用，本轮已停止。"));
        return;
    }
    if (QJsonDocument(m_messages).toJson(QJsonDocument::Compact).size() > 192 * 1024)
    {
        finish(QStringLiteral("这轮搜索结果太多啦，请缩小范围再试。已完成的操作会保留。"));
        return;
    }
    QJsonObject payload{
        {"model", m_config.model}, {"messages", m_messages},
        {"stream", false},         {"enable_thinking", true},
        {"max_tokens", 8192},      {"response_format", QJsonObject{{"type", "json_object"}}}};
    const auto tools = m_formatRepair ? QJsonArray() : modelTools();
    if (!tools.isEmpty())
    {
        payload.insert("tools", tools);
        payload.insert("tool_choice", m_requireTool ? "required" : "auto");
    }
    m_requireTool = false;
    QNetworkRequest request(m_config.endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Authorization", "Bearer " + key.toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(120000);
    m_response.clear();
    auto *reply = m_network->post(request, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    m_reply = reply;
    m_status = QStringLiteral("小汐正在想怎么回答你…");
    connect(reply, &QIODevice::readyRead, this, [this, reply] {
        if (m_reply != reply)
            return;
        m_response += reply->readAll();
        if (m_response.size() > 2 * 1024 * 1024)
            finish(QStringLiteral("模型回复超出大小限制，本轮已停止。"));
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (m_reply != reply)
            return;
        m_reply = nullptr;
        m_response += reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto networkError = reply->error();
        reply->deleteLater();
        if (status != 200 || networkError != QNetworkReply::NoError)
        {
            QString message;
            if (status == 401 || status == 403)
                message = QStringLiteral("模型鉴权失败，请检查 TalkModel Api 密钥与工作空间权限。");
            else if (status == 429)
                message = QStringLiteral("模型请求额度或频率受限，请稍后再试。");
            else if (status == 400 || status == 404)
                message = QStringLiteral(
                    "接口拒绝请求，请检查模型名称及 Chat Completions、JSON 和工具调用支持。");
            else
                message =
                    QStringLiteral("暂时连不上模型服务（HTTP %1），请检查网络后重试。").arg(status);
            // Provider error bodies can echo headers or prompts; never display or persist them.
            finish(message);
            return;
        }
        if (m_response.size() > 2 * 1024 * 1024)
        {
            finish(QStringLiteral("模型回复超出大小限制。"));
            return;
        }
        consumeResponse(m_response);
    });
    emit changed();
}
void AssistantChatRuntime::consumeResponse(const QByteArray &bytes)
{
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(bytes, &parseError);
    const auto choices = document.object().value("choices").toArray();
    if (parseError.error != QJsonParseError::NoError || choices.isEmpty())
    {
        finish(QStringLiteral("模型返回格式不完整，请重试。"));
        return;
    }
    const auto choice = choices.first().toObject();
    const auto message = choice.value("message").toObject();
    const auto calls = message.value("tool_calls").toArray();
    if (!calls.isEmpty())
    {
        if (m_heartbeat) { finish(QStringLiteral("心跳不能执行音乐操作。")); return; }
        if (m_formatRepair)
        {
            finish(
                QStringLiteral("回复格式修正未完成。已经执行的音乐操作会保留，请查询歌单确认。"));
            return;
        }
        if (choice.value("finish_reason") != "tool_calls" || calls.size() + m_toolCount > 8)
        {
            finish(QStringLiteral("本轮工具调用不完整或超过 8 次限制，已停止继续操作。"));
            return;
        }
        QSet<QString> ids;
        for (const auto &value : calls)
        {
            const auto call = value.toObject();
            const auto id = call.value("id").toString();
            if (id.isEmpty() || id.size() > 256 || ids.contains(id) ||
                call.value("type") != "function")
            {
                finish(QStringLiteral("模型工具调用格式不正确，未执行。"));
                return;
            }
            ids.insert(id);
        }
        // Only fully received tool_calls are executable; JSON reply text is never interpreted.
        m_messages.append(QJsonObject{
            {"role", "assistant"}, {"content", message.value("content")}, {"tool_calls", calls},
            {"reasoning_content", message.value("reasoning_content").toString()}});
        m_tools = calls;
        runNextTool();
        return;
    }
    if (choice.value("finish_reason") != "stop")
    {
        finish(QStringLiteral("模型回复被截断或未正常结束，请缩短问题后重试。"));
        return;
    }
    const auto result =
        QJsonDocument::fromJson(message.value("content").toString().toUtf8(), &parseError).object();
    const auto reply = result.value("reply").toString().trimmed();
    if (parseError.error != QJsonParseError::NoError || reply.isEmpty() || reply.size() > 2000)
    {
        if (!m_formatRepair)
        {
            m_formatRepair = true;
            m_messages.append(
                QJsonObject{{"role", "assistant"},
                            {"content", message.value("content").toString().left(8000)},
                            {"reasoning_content", message.value("reasoning_content").toString()}});
            m_messages.append(QJsonObject{
                {"role", "system"},
                {"content",
                 QStringLiteral(
                     "音乐操作已经结束，禁止再次调用任何工具。仅将最终说明改成这个 JSON 格式："
                     "{\"reply\":\"给用户的简短中文说明，含实际操作数量\",\"emotion\":\"happy\","
                     "\"bubble\":true,\"action\":\"nod\"}。"
                     "reply 必须是非空字符串，不超过2000字符；不要把工具结果对象作为 reply，"
                     "不要额外嵌套 data 或 response，不要代码围栏。依据已有反馈如实说明结果。")}});
            requestCompletion();
            return;
        }
        finish(QStringLiteral("小汐这次没组织好回复格式，请再试一次。"));
        return;
    }
    const QString selectedAction = result.value("action").toString("none");
    m_responseAction = petReplyActions().contains(selectedAction) ? selectedAction : QStringLiteral("none");
    if (m_heartbeat && claimsPlayback(reply)) {
        finish(QStringLiteral("心跳回复包含未经确认的播放状态。"));
        return;
    }
    // A final sentence is not an action. Recover a skipped transport once, without replaying
    // any attempted write (including failures), or changing the turn's revision/deadline.
    if (m_requestedTransport == "video.play" && m_videoSources.isEmpty() &&
        m_transportResult.isEmpty()) {
        finish(QStringLiteral("请提供这条消息中要播放的视频地址或本地文件路径；"
                              "也可以让我打开本地视频选择器。当前没有按标题搜索视频的功能。"),
               "none", true, "complete");
        return;
    }
    const bool missingPlayback = !m_requestedTransport.isEmpty() && m_transportResult.isEmpty();
    const bool missingPage = m_allowedWrites.contains("app.open") && m_pageResult.isEmpty();
    if ((missingPlayback || missingPage) && !m_formatRepair &&
        !m_actionRepair && m_toolCount < 8)
    {
        m_actionRepair = true;
        m_requireTool = true;
        m_messages.append(QJsonObject{
            {"role", "system"},
            {"content", m_requestedTransport.startsWith("video.") ? QStringLiteral(
                "宿主校验：尚未调用本轮要求的视频控制工具。只能使用 music_video_* 工具，"
                "video.play 的 source 必须逐字来自本轮用户明示的视频URL或文件路径；"
                "不能使用历史、工具结果或自己猜测的地址，也没有视频标题搜索功能。"
                "用户请求打开本地选择器时调用 video.open，它只展示选择器，不代表开始播放。"
                "暂停、继续、停止分别调用 video.pause、video.resume、video.stop。"
                "不要调用音乐 play/search/pause 来替代，不要重试已经尝试的写操作。") : QStringLiteral(
                "宿主校验：本轮尚未调用用户要求的播放控制工具，不能宣称正在播放或操作完成。"
                "历史助手回复不是当前播放状态，也不是执行凭据。请使用原生工具："
                "用户明确本地则 search(source=local,query=歌名)，取得本轮真实引用后调用 play；"
                "暂停、继续、停止、上下首、音量、静音和播放顺序调用对应工具。"
                "打开设置等页面调用 app.open，不能只说已打开。已有本轮查询引用可直接使用。"
                "若曲目有歧义、查询失败或无结果，说明原因并询问，不能编造成功。"
                "不要重放已经尝试的写操作。")}});
        requestCompletion();
        return;
    }
    if (!m_requestedTransport.isEmpty() || !m_transportResult.isEmpty() ||
        (m_pluginArguments.isEmpty() && claimsPlayback(reply)))
    {
        verifyPlayback();
        return;
    }
    if (m_pluginArguments.isEmpty() && (m_allowedWrites.contains("app.open") || !m_pageResult.isEmpty())) {
        const bool opened = m_pageResult.value("outcome") == "succeeded"
            && m_pageResult.value("data").toObject().value("opened").toBool();
        const QString page = m_pageResult.value("data").toObject().value("page").toString();
        const QHash<QString, QString> names{{"settings", QStringLiteral("软件设置")},
            {"server", QStringLiteral("服务器页面")}, {"assistant", QStringLiteral("音乐助手")},
            {"downloads", QStringLiteral("下载管理")}, {"plugins", QStringLiteral("插件管理")}};
        finish(opened ? QStringLiteral("已打开%1。").arg(names.value(page, page))
                      : m_pageResult.isEmpty() ? QStringLiteral("这次尚未打开页面，请重试或点击顶部设置入口。")
                      : musicCommandErrorText(m_pageResult.value("code").toString()),
               opened ? "happy" : "none", true, "complete");
        return;
    }
    if (!m_pluginArguments.isEmpty()) {
        finish(pluginFeedback(), "none", true, "complete");
        return;
    }
    QString emotion = result.value("emotion").toString();
    const QStringList valid{"none", "happy", "angry", "sad", "joy", "surprised", "cry"};
    if (!valid.contains(emotion))
        emotion = "none";
    finish(reply, emotion, result.value("bubble").toBool(true), "complete");
}
void AssistantChatRuntime::runNextTool()
{
    if (!m_busy)
        return;
    if (m_tools.isEmpty())
    {
        if (m_directTurn) finish(m_directReplies.join('\n'), "none", true, "complete");
        else requestCompletion();
        return;
    }
    const auto call = m_tools.takeAt(0).toObject();
    if (m_directTurn) m_directStep = call;
    ++m_toolCount;
    m_toolCallId = call.value("id").toString();
    const auto function = call.value("function").toObject();
    const auto rawArguments = m_directTurn
        ? QJsonDocument(call.value("args").toObject()).toJson(QJsonDocument::Compact)
        : function.value("arguments").toString().toUtf8();
    QJsonParseError parseError;
    const auto arguments = QJsonDocument::fromJson(rawArguments, &parseError);
    m_pendingCommand.clear();
    m_pendingDigest.clear();
    bool readOnly = true;
    QJsonObject selected;
    if (auto *host = commands())
        for (const auto &entry : host->commandCatalog())
        {
            const auto command = entry.toObject();
            if (m_directTurn ? command.value("name") == call.value("name")
                             : functionName(command.value("name").toString()) == function.value("name").toString())
            {
                selected = command;
                m_pendingCommand = command.value("name").toString();
                readOnly = command.value("readOnly").toBool(true);
                break;
            }
        }
    QString error;
    if (m_pendingCommand.isEmpty()) {
        for (auto it = m_toolGenerations.cbegin(); it != m_toolGenerations.cend(); ++it)
            if (functionName(it.key()) == function.value("name").toString()) m_pendingCommand = it.key();
        error = m_pendingCommand.isEmpty() && !m_directTurn ? "UNKNOWN_COMMAND" : "PLUGIN_TOOL_UNAVAILABLE";
    } else if (selected.contains("generation") && selected.value("generation").toString() != m_toolGenerations.value(m_pendingCommand))
        error = "PLUGIN_TOOL_UNAVAILABLE";
    else if (rawArguments.size() > 8192 || parseError.error != QJsonParseError::NoError ||
             !arguments.isObject())
        error = "INVALID_ARGUMENTS";
    else if (!readOnly && ((!m_directTurn && selected.value("localOnly").toBool())
                            || !m_allowedWrites.contains(m_pendingCommand)))
        error = "USER_INTENT_REQUIRED";
    else if (m_videoOnlyTurn && !m_pendingCommand.startsWith("video."))
        error = "USER_INTENT_REQUIRED";
    else
        error = validateMusicCommand(m_pendingCommand, arguments.object(), {selected});
    if (error.isEmpty() && m_pluginArguments.contains(m_pendingCommand)) {
        const auto options = m_pluginArguments.value(m_pendingCommand);
        if (!options.contains(QJsonValue::Null) && !options.contains(arguments.object()))
            error = "CONTROL_ARGUMENT_NOT_AUTHORIZED";
    }
    if (error.isEmpty() && m_pendingCommand == "video.play" &&
        !m_videoSources.contains(arguments.object().value("source").toString()))
        error = "VIDEO_SOURCE_NOT_AUTHORIZED";
    if (error.isEmpty() && !m_directTurn && !controlArgumentsMatch(m_controlIntent, m_pendingCommand, arguments.object(), m_volumeReference))
        error = "CONTROL_ARGUMENT_NOT_AUTHORIZED";
    if (!error.isEmpty())
    {
        appendToolResult({{"outcome", "failed"}, {"code", error}});
        return;
    }
    if (!readOnly && !m_directTurn)
    {
        m_pendingDigest =
            m_pendingCommand + QString::fromUtf8(arguments.toJson(QJsonDocument::Compact));
        if (m_writeResults.contains(m_pendingDigest))
        {
            appendToolResult(m_writeResults.value(m_pendingDigest));
            return;
        }
    }
    MusicCommandRequest request;
    request.requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request.turnId = m_turn;
    request.command = m_pendingCommand;
    request.arguments = arguments.object();
    request.expectedControlRevision = m_pendingCommand.startsWith("video.") ? -1 : m_revision;
    m_pendingRequest = request.requestId;
    m_status =
        QStringLiteral("正在处理播放请求（%1/8）：%2").arg(m_toolCount).arg(m_pendingCommand);
    if (!commands() || !commands()->submit(this, request, &error))
    {
        m_pendingRequest.clear();
        appendToolResult(
            {{"outcome", "failed"}, {"code", error.isEmpty() ? "PROVIDER_UNAVAILABLE" : error}});
        return;
    }
    emit changed();
    drainFeedback();
}
void AssistantChatRuntime::drainFeedback()
{
    if (m_draining)
        return;
    m_draining = true;
    if (auto *host = commands())
    {
        while (true)
        {
            const auto page = host->readFeedback(this, m_cursor, 100);
            m_cursor = page.nextSequence;
            if (page.gap && m_busy)
            {
                finish(QStringLiteral("命令反馈已过期，本轮停止。请查询状态后再试。"));
                break;
            }
            if (page.events.isEmpty())
                break;
            for (const auto &event : page.events)
            {
                if (!m_busy || event.requestId != m_pendingRequest || event.phase != "completed")
                    continue;
                if (m_verifyingPlayback)
                {
                    m_pendingRequest.clear();
                    finishPlaybackReply({{"outcome", event.outcome}, {"code", event.code},
                                         {"data", event.data}});
                    continue;
                }
                if (event.outcome == "succeeded" && (isTransport(m_pendingCommand) || m_directTurn) &&
                    !m_pendingCommand.startsWith("video.") && !m_pendingCommand.startsWith("plugin.") &&
                    m_pendingCommand != "status" &&
                    event.data.contains("controlRevision"))
                    m_revision = event.data.value("controlRevision").toVariant().toLongLong();
                m_pendingRequest.clear();
                appendToolResult(
                    {{"outcome", event.outcome}, {"code", event.code}, {"data", event.data}});
            }
        }
    }
    m_draining = false;
}
void AssistantChatRuntime::appendToolResult(const QJsonObject &result)
{
    if (!m_busy)
        return;
    if (m_pluginArguments.contains(m_pendingCommand)) m_pluginResults.insert(m_pendingCommand, result);
    if (m_directTurn) {
        if (result.value("outcome") != "succeeded") {
            m_directReplies.append(musicCommandErrorText(result.value("code").toString()));
            m_tools = {}; // Never apply volume/timer to an unrelated song after a failed handoff.
        } else {
            const auto data = result.value("data").toObject();
            if (!m_library.receive(m_directStep, data, m_tools, m_directReplies))
                m_directReplies.append(SpokenPlan::receipt(m_pendingCommand, data));
        }
        const auto turn = m_turn;
        QTimer::singleShot(0, this, [this, turn] {
            if (m_busy && m_turn == turn) runNextTool();
        });
        return;
    }
    if (m_pendingCommand == "status" && result.value("outcome") == "succeeded" && m_volumeReference.isEmpty())
        m_volumeReference = result.value("data").toObject();
    if (!m_pendingDigest.isEmpty())
        m_writeResults.insert(m_pendingDigest, result);
    if (isTransport(m_pendingCommand))
    {
        m_transportCommand = m_pendingCommand;
        m_transportResult = result;
    }
    if (m_pendingCommand == "app.open") m_pageResult = result;
    if (result.value("outcome") != "succeeded")
        m_lastToolFailure = result;
    m_pendingDigest.clear();
    const auto body = QJsonDocument(result).toJson(QJsonDocument::Compact);
    if (body.size() > 48 * 1024)
    {
        finish(QStringLiteral("音乐结果太多，请缩小查询范围。已完成的操作会保留。"));
        return;
    }
    m_messages.append(QJsonObject{
        {"role", "tool"}, {"tool_call_id", m_toolCallId}, {"content", QString::fromUtf8(body)}});
    const auto turn = m_turn;
    QTimer::singleShot(0, this, [this, turn] {
        if (m_busy && m_turn == turn)
            runNextTool();
    });
}
void AssistantChatRuntime::verifyPlayback()
{
    // This host-owned read never grants write access or updates the user's revision token.
    m_verifyingPlayback = true;
    MusicCommandRequest request;
    request.requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request.turnId = m_turn;
    request.command = (m_transportCommand.startsWith("video.") ||
                       m_requestedTransport.startsWith("video.") ||
                       (m_requestedTransport.isEmpty() && m_videoTurn)) ? "video.status" : "status";
    m_videoTurn = request.command == "video.status";
    m_pendingRequest = request.requestId;
    m_status = QStringLiteral("正在核对播放器的实际状态…");
    QString error;
    if (!commands() || !commands()->submit(this, request, &error))
    {
        m_pendingRequest.clear();
        finishPlaybackReply({{"outcome", "failed"}, {"code", "PROVIDER_UNAVAILABLE"}});
        return;
    }
    emit changed();
    drainFeedback();
}
void AssistantChatRuntime::finishPlaybackReply(const QJsonObject &statusResult)
{
    const auto current = statusResult.value("data").toObject();
    const auto state = current.value("state").toString();
    const auto title = current.value("title").toString();
    const QString player = m_videoTurn ? QStringLiteral("视频播放器") : QStringLiteral("播放器");
    const QString song = title.isEmpty() ? (m_videoTurn ? QStringLiteral("当前视频") : QStringLiteral("当前歌曲"))
                                        : QStringLiteral("《%1》").arg(title);
    QString actual;
    if (statusResult.value("outcome") != "succeeded" || state.isEmpty() || state == "unavailable")
        actual = QStringLiteral("暂时无法读取%1状态，不能确认播放成功。").arg(player);
    else if (state == "playing")
        actual = QStringLiteral("%1当前正在播放%2。").arg(player, song);
    else if (state == "paused")
        actual = QStringLiteral("%1当前已暂停%2。").arg(player, song);
    else if (state == "opening" || state == "buffering" || state == "resolving" || state == "recovering")
        actual = m_videoTurn ? QStringLiteral("视频播放器仍在加载视频，尚未确认开始播放。")
                             : QStringLiteral("播放器仍在加载音源，尚未确认开始播放。");
    else if (state == "failed" || state == "error")
        actual = m_videoTurn ? QStringLiteral("视频播放器反馈播放失败，请检查视频来源。")
                             : QStringLiteral("播放器反馈播放失败，请检查音源。");
    else
        actual = QStringLiteral("%1当前未在播放。").arg(player);

    const auto receipt = m_transportResult.value("data").toObject();
    const QString transport = m_transportCommand.section('.', -1);
    const QString expected = transport == "pause" ? "paused"
                             : transport == "stop" ? "stopped" : "playing";
    const bool openedDialog = m_transportCommand == "video.open" &&
                              m_transportResult.value("code") == "DIALOG_OPENED";
    const QString controlField = m_transportCommand == "volume.set" ? "volume"
        : m_transportCommand == "mute.set" ? "muted" : m_transportCommand == "mode.set" ? "mode" : QString();
    const bool settingMatches = !controlField.isEmpty() && receipt.contains(controlField)
        && current.contains(controlField) && receipt.value(controlField) == current.value(controlField);
    const bool confirmed = !m_transportResult.isEmpty() &&
        m_transportResult.value("outcome") == "succeeded" &&
        statusResult.value("outcome") == "succeeded" &&
        (openedDialog || (controlField.isEmpty() ? state == expected : settingMatches)) &&
        receipt.contains("controlRevision") && current.contains("controlRevision") &&
        receipt.contains("playbackSessionId") && current.contains("playbackSessionId") &&
        receipt.value("controlRevision").toVariant().toLongLong() ==
            current.value("controlRevision").toVariant().toLongLong() &&
        receipt.value("playbackSessionId") == current.value("playbackSessionId");
    QString explanation;
    if (!m_transportResult.isEmpty() && m_transportResult.value("outcome") != "succeeded")
        explanation = (m_videoTurn ? QStringLiteral("这次视频控制未成功：%1\n")
                                  : QStringLiteral("这次播放控制未成功：%1\n"))
                          .arg(musicCommandErrorText(m_transportResult.value("code").toString()));
    else if (!m_transportResult.isEmpty() && !confirmed)
        explanation = QStringLiteral("操作后的播放器状态已经变化或无法核实，不能确认本次请求已完成。\n");
    else if (m_transportResult.isEmpty() && !m_requestedTransport.isEmpty())
    {
        explanation = QStringLiteral("这次没有提交播放控制命令，尚未完成你的请求。\n");
        if (!m_lastToolFailure.isEmpty())
            explanation += musicCommandErrorText(m_lastToolFailure.value("code").toString()) + '\n';
        else
            explanation += m_videoTurn ? QStringLiteral("请提供本轮的视频地址或文件路径后再试。\n")
                                       : QStringLiteral("请确认歌曲名、歌手或来源后再试。\n");
    }
    else if (confirmed && openedDialog) {
        explanation = QStringLiteral("已打开本地视频选择器，请选择要播放的文件。打开选择器本身不会开始播放。");
        actual.clear();
    }
    else if (confirmed)
        explanation = QStringLiteral("操作已确认～");
    if (!controlField.isEmpty() && statusResult.value("outcome") == "succeeded" && current.contains(controlField)) {
        if (controlField == "volume") actual = QStringLiteral("当前音量为 %1%。").arg(current.value("volume").toInt());
        else if (controlField == "muted") actual = current.value("muted").toBool()
            ? QStringLiteral("当前已静音。") : QStringLiteral("当前已取消静音。");
        else {
            const QHash<QString, QString> modes{{"loop", QStringLiteral("列表循环")},
                {"random", QStringLiteral("随机播放")}, {"repeat-one", QStringLiteral("单曲循环")}};
            actual = QStringLiteral("当前播放顺序为%1。").arg(modes.value(current.value("mode").toString(), QStringLiteral("未知")));
        }
    }
    // Mixed requests (for example, create a playlist and play it) retain their real receipts.
    QStringList playlistReplies;
    auto digests = m_writeResults.keys();
    digests.sort();
    for (const auto &digest : digests)
    {
        if (!digest.startsWith("playlist."))
            continue;
        const auto result = m_writeResults.value(digest);
        const auto data = result.value("data").toObject();
        if (result.value("outcome") != "succeeded" && result.value("outcome") != "partial")
        {
            playlistReplies.append(QStringLiteral("歌单操作未完成：%1")
                .arg(musicCommandErrorText(result.value("code").toString())));
            continue;
        }
        int added = data.value("added").toInt(), skipped = data.value("skipped").toInt();
        int failed = data.value("failed").toInt();
        if (!data.contains("added"))
            for (const auto &item : data.value("items").toArray())
            {
                const auto outcome = item.toObject().value("outcome").toString();
                added += outcome == "added";
                skipped += outcome == "skipped";
                failed += outcome == "failed";
            }
        const QString label = digest.startsWith("playlist.create{")
            ? QStringLiteral("已创建歌单《%1》").arg(data.value("name").toString())
            : QStringLiteral("歌单加歌结果");
        playlistReplies.append(QStringLiteral("%1：新增 %2、跳过 %3、失败 %4。")
                               .arg(label).arg(added).arg(skipped).arg(failed));
    }
    if (m_allowedWrites.contains("app.open") || !m_pageResult.isEmpty()) {
        const bool opened = m_pageResult.value("outcome") == "succeeded"
            && m_pageResult.value("data").toObject().value("opened").toBool();
        playlistReplies.append(opened ? QStringLiteral("请求的页面已打开。")
            : m_pageResult.isEmpty() ? QStringLiteral("请求的页面尚未打开。")
            : musicCommandErrorText(m_pageResult.value("code").toString()));
    }
    if (!m_pluginArguments.isEmpty()) playlistReplies.append(pluginFeedback());
    const QString prefix = playlistReplies.isEmpty() ? QString() : playlistReplies.join('\n') + '\n';
    finish(prefix + explanation + actual, confirmed ? "happy" : "none", true, "complete");
}
void AssistantChatRuntime::abandonNetwork()
{
    if (!m_reply)
        return;
    auto *reply = m_reply.data();
    m_reply = nullptr;
    disconnect(reply, nullptr, this, nullptr);
    reply->abort();
    reply->deleteLater();
}
void AssistantChatRuntime::finish(const QString &reply, const QString &emotion, bool bubble,
                                  const QString &state)
{
    if (!m_busy)
        return;
    m_busy = false;
    m_deadline.stop();
    abandonNetwork();
    if (auto *host = commands())
        host->cancelOwner(this);
    m_pendingRequest.clear();
    m_tools = {};
    m_messages = {};
    m_response.clear();
    m_status.clear();
    m_error.clear();
    if (!m_history->finishTurn(m_turn, reply, emotion, m_heartbeat || bubble, state,
                               state == "complete" ? m_responseAction : QStringLiteral("none")))
        m_error = QStringLiteral("回复保存失败，请检查磁盘空间。已提交的音乐操作可能已生效。");
    emit changed();
}
void AssistantChatRuntime::cancelReply()
{
    if (m_busy && !m_heartbeat) m_library.reset();
    finish(QStringLiteral("这次先停在这里。已提交的音乐操作可能已生效，可用 /status 查看。"),
           "none", false, "cancelled");
}

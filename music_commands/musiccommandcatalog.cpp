#include "musiccommandcatalog.h"
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <cmath>

QJsonArray readToolDefinitions(QByteArray text)
{
    if (text.size() > 256 * 1024) return {};
    text.replace("\r\n", "\n");
    const QByteArray marker = "```qtmusic-tools\n";
    const auto begin = text.indexOf(marker);
    if (begin < 0 || (begin && text[begin - 1] != '\n')) return {};
    const auto end = text.indexOf("\n```", begin + marker.size());
    if (end < 0) return {};
    return QJsonDocument::fromJson(text.mid(begin + marker.size(), end - begin - marker.size())).array();
}

bool validPluginToolSchema(const QJsonObject& schema)
{
    if (schema.value("type") != "object" || !schema.value("properties").isObject()
        || schema.value("additionalProperties") != false || !schema.value("required").isArray()) return false;
    const auto properties = schema.value("properties").toObject();
    for (const auto& key : schema.value("required").toArray())
        if (!key.isString() || !properties.contains(key.toString())) return false;
    for (const auto& value : properties) {
        const auto rule = value.toObject();
        const auto type = rule.value("type").toString();
        if (type != "string" && type != "boolean" && type != "integer" && type != "number") return false;
    }
    return true;
}

// Check both static arguments and captured fields when a plugin is registered.
// Dynamic values are checked again against the full schema at invocation.
bool validPluginToolRules(const QJsonObject& tool)
{
    const auto schema = tool.value("parameters").toObject();
    const auto properties = schema.value("properties").toObject();
    const auto name = tool.value("name").toString();
    const auto prefix = tool.value("localPrefix").toString();
    if (tool.contains("localPrefix") && (!tool.value("localPrefix").isString()
        || !QRegularExpression(prefix).isValid() || QRegularExpression(prefix).captureCount() != 0))
        return false;
    for (const auto key : {"intents", "direct"}) {
        if (!tool.contains(key)) continue;
        const auto rules = tool.value(key).toArray();
        if (rules.isEmpty() || rules.size() > 128) return false;
        for (const auto& value : rules) {
            const auto rule = value.toObject();
            const auto pattern = rule.value("match").toString();
            if (pattern.isEmpty() || pattern.size() + prefix.size() > 480) return false;
            const QRegularExpression re(pattern);
            if (!re.isValid() || re.match(QString()).hasMatch()) return false;
            if (rule.contains("arguments") && !rule.value("arguments").isObject()) return false;
            const auto constants = rule.value("arguments").toObject();
            QSet<QString> captured;
            for (const auto field : {"integer", "duration", "clock", "text", "title"}) {
                if (!rule.contains(field)) continue;
                const auto target = rule.value(field).toString();
                const auto type = properties.value(target).toObject().value("type").toString();
                const bool title = qstrcmp(field, "title") == 0;
                const bool text = title || qstrcmp(field, "text") == 0;
                if (target.isEmpty() || constants.contains(target) || captured.contains(target)
                    || type != (text ? "string" : "integer") || re.captureCount() < (title ? 2 : 1)
                    || (!title && !captured.isEmpty())
                    || (title && !rule.contains("duration") && !rule.contains("clock"))) return false;
                captured.insert(target);
            }
            if (rule.contains("negative") && (!rule.value("negative").isBool()
                || (!rule.contains("integer") && !rule.contains("duration")))) return false;
            if (qstrcmp(key, "intents") == 0 && (rule.contains("clock") || rule.contains("duration"))
                && !tool.value("localOnly").toBool()) return false;
            QJsonArray required;
            for (const auto& field : schema.value("required").toArray())
                if (!captured.contains(field.toString())) required.append(field);
            auto fixedSchema = schema;
            fixedSchema.insert("required", required);
            const QJsonObject fixed{{"name", name}, {"parameters", fixedSchema}};
            if (!validateMusicCommand(name, constants, {fixed}).isEmpty()) return false;
        }
    }
    return true;
}

static QJsonArray bundledDefinitions(const QString& resource)
{
    Q_INIT_RESOURCE(toolreadmes);
    QFile file(resource);
    return file.open(QIODevice::ReadOnly) ? readToolDefinitions(file.readAll()) : QJsonArray{};
}

QJsonArray musicCommandCatalog(bool includeTools, bool includeVideo)
{
    static const auto host = bundledDefinitions(QStringLiteral(":/qtmusic/tools/host"));
    static const auto bindings = bundledDefinitions(QStringLiteral(":/qtmusic/tools/volume"));
    static const auto video = bundledDefinitions(QStringLiteral(":/qtmusic/tools/video"));
    QJsonArray commands;
    for (const auto& item : host) {
        const auto name = item.toObject().value("name").toString();
        if (includeTools || name == "help" || name == "status") commands.append(item);
    }
    if (includeTools) for (const auto& item : bindings) commands.append(item);
    if (includeVideo) for (const auto& item : video) commands.append(item);
    return commands;
}

QString validateMusicCommand(const QString& command, const QJsonObject& arguments)
{
    return validateMusicCommand(command, arguments, musicCommandCatalog(true, true));
}
QString validateMusicCommand(const QString& command, const QJsonObject& arguments, const QJsonArray& catalog)
{
    QJsonObject schema;
    for (const auto& value : catalog)
        if (value.toObject().value("name").toString() == command) schema = value.toObject().value("parameters").toObject();
    if (schema.isEmpty()) return "UNKNOWN_COMMAND";
    const auto properties = schema.value("properties").toObject();
    for (const auto& required : schema.value("required").toArray())
        if (!arguments.contains(required.toString())) return "INVALID_ARGUMENTS";
    for (auto it = arguments.begin(); it != arguments.end(); ++it) {
        if (!properties.contains(it.key())) return "INVALID_ARGUMENTS";
        const auto rule = properties.value(it.key()).toObject();
        const auto type = rule.value("type").toString();
        if (type == "number" && (!it->isDouble() || !std::isfinite(it->toDouble())
            || (rule.contains("minimum") && it->toDouble() < rule.value("minimum").toDouble())
            || (rule.contains("maximum") && it->toDouble() > rule.value("maximum").toDouble()))) return "INVALID_ARGUMENTS";
        if (type == "string" && (!it->isString() || it->toString().size() > rule.value("maxLength").toInt(256)
            || it->toString().trimmed().size() < rule.value("minLength").toInt())) return "INVALID_ARGUMENTS";
        if (rule.contains("enum") && !rule.value("enum").toArray().contains(*it)) return "INVALID_ARGUMENTS";
        if (type == "integer" && (!it->isDouble() || it->toDouble() != it->toInt(-1)
            || (rule.contains("minimum") && it->toInt() < rule.value("minimum").toInt()) || (rule.contains("maximum") && it->toInt() > rule.value("maximum").toInt()))) return "INVALID_ARGUMENTS";
        if (type == "boolean" && !it->isBool()) return "INVALID_ARGUMENTS";
        if (type == "array") {
            if (!it->isArray() || it->toArray().size() < 1 || it->toArray().size() > 50) return "INVALID_ARGUMENTS";
            for (const auto& item : it->toArray())
                if (!item.isString() || item.toString().trimmed().isEmpty() || item.toString().size() > 256) return "INVALID_ARGUMENTS";
        }
    }
    if (command == "play" && arguments.size() != 1) return "INVALID_ARGUMENTS";
    if (command == "seek" && arguments.size() != 1) return "INVALID_ARGUMENTS";
    if (command == "tracks.select") {
        const bool tag = arguments.value("kind") == "tag";
        if (tag && (arguments.value("source") != "server" || !arguments.contains("tagRef") || arguments.contains("query") || arguments.contains("artist"))) return "INVALID_ARGUMENTS";
        if (!tag && (!arguments.contains("query") || arguments.contains("tagRef"))) return "INVALID_ARGUMENTS";
        if (arguments.contains("artist") && arguments.value("kind") != "album") return "INVALID_ARGUMENTS";
    }
    return {};
}
QString musicCommandErrorText(const QString& code)
{
    if (code == "THEME_UNAVAILABLE") return QStringLiteral("未能切换到指定主题，请先查看可用主题。");
    if (code == "NO_BOUND_VIDEO") return QStringLiteral("没有找到这首歌可播放的 MV，请先在 MV 页面检查绑定。");
    if (code == "TIMER_PLAYLIST_UNRESOLVED") return QStringLiteral("没有匹配到唯一的歌单，请核对歌单名。原定时保持不变。");
    if (code == "TIMER_BUSY") return QStringLiteral("正在处理另一个定时任务，请稍后重试。");
    if (code == "SEEK_OUT_OF_RANGE") return QStringLiteral("这个时间超出了歌曲长度，进度没有改变。");
    if (code == "SEEK_UNAVAILABLE") return QStringLiteral("当前音源还不能跳转，请稍后再试。");
    if (code == "QUEUE_OUT_OF_RANGE") return QStringLiteral("播放队列中没有这个序号。可以先说“看看播放队列”。");
    if (code == "FAVORITE_FAILED") return QStringLiteral("收藏状态未保存，请检查歌曲是否已入库，或稍后再试。");
    if (code == "BOARD_OFFLINE") return QStringLiteral("灵犀音箱未连接。请检查 USB2 串口和板子电源。");
    if (code == "BOARD_TIMEOUT" || code == "BOARD_BUSY") return QStringLiteral("还没有收到音箱确认，请先查一下灵犀音箱状态。");
    if (code == "BOARD_MISSING") return QStringLiteral("另一端没有这首本地歌曲，已保留原端播放。请先同步歌单。");
    if (code == "BOARD_NO_SONG") return QStringLiteral("请先在电脑上播放一首已同步到音箱的本地歌曲。");
    if (code == "BOARD_SONG_MISSING") return QStringLiteral("音箱当前曲库没有匹配的歌。可以问我“音箱里有哪些歌”。");
    if (code == "BOARD_AMBIGUOUS") return QStringLiteral("音箱里有多首匹配的歌曲。请再说一次完整歌名，或指定第几首。");
    if (code == "BOARD_READING") return QStringLiteral("音箱还在读取曲库，等曲目加载完再按歌名点播。");
    if (code == "BOARD_CHANGED") return QStringLiteral("电脑已经切歌，本次接力已取消。");
    if (code == "BOARD_NO_MEDIA") return QStringLiteral("此音源没有可播放的歌单，请检查 TF 卡或切回板载曲库。");
    if (code == "BOARD_LOCAL_ONLY") return QStringLiteral("请先把灵犀音箱切回独立播放模式。");
    if (code == "BOARD_RANGE") return QStringLiteral("这个数值超出范围，请检查歌曲编号、进度或音量。");
    if (code.startsWith("BOARD_")) return QStringLiteral("灵犀音箱没有完成操作，请检查设备状态。");
    if (code == "PLUGIN_TOOL_UNAVAILABLE") return QStringLiteral("插件工具已停用或已更新，请重新发起请求。");
    if (code == "RATE_UNAVAILABLE") return QStringLiteral("当前音源无法修改播放速度。");
    if (code == "PAGE_UNAVAILABLE") return QStringLiteral("该页面暂不可用，请打开设置或插件管理检查对应功能。");
    if (code == "USER_INTENT_REQUIRED") return QStringLiteral("本轮没有明确授权这项操作，请直接说明要执行的控制。");
    if (code == "CONTROL_ARGUMENT_NOT_AUTHORIZED") return QStringLiteral("命令参数与本轮要求不符。请明确目标页面、音量数值、静音或循环模式；小幅调整音量需先查询当前状态。");
    if (code == "VIDEO_UNAVAILABLE") return QStringLiteral("MV 播放器插件未启用或正在重新加载，请在插件管理中启用后重试。");
    if (code == "INVALID_VIDEO_SOURCE") return QStringLiteral("视频来源无效，请提供可访问的视频直链或存在的本地文件路径。");
    if (code == "NO_CURRENT_VIDEO") return QStringLiteral("尚未打开视频，请提供视频地址或说“打开本地视频”。");
    if (code == "VIDEO_PLAYBACK_FAILED") return QStringLiteral("视频播放失败，请检查文件格式、服务器连接或访问权限。");
    if (code == "VIDEO_COMMAND_FAILED") return QStringLiteral("视频播放器未能确认这次操作，请检查播放器后重试。");
    if (code == "INVALID_VIDEO_ARGUMENTS") return QStringLiteral("视频命令参数无效：播放需提供 source，其余控制不需要参数。");
    if (code == "VIDEO_SOURCE_NOT_AUTHORIZED") return QStringLiteral("没有使用未经你指定的视频来源，请在本条消息中提供完整视频链接或本地路径。");
    if (code == "VIDEO_TIMEOUT") return QStringLiteral("等待视频播放器超时，尚未确认操作成功，可查询视频状态。");
    if (code == "UNKNOWN_COMMAND") return QStringLiteral("未知命令，请用 /help 查看当前命令目录。");
    if (code == "INVALID_ARGUMENTS") return QStringLiteral("参数缺失、类型错误或超出范围，请用 /help 查看参数要求。");
    if (code == "STALE_CONTEXT" || code == "SUPERSEDED") return QStringLiteral("账户或播放状态已改变，请重新查询后操作。");
    if (code == "UNKNOWN_REFERENCE") return QStringLiteral("引用无效或已过期，请重新搜索或查询歌单。");
    if (code == "SERVER_UNAVAILABLE") return QStringLiteral("没有可用的已配对音乐馆连接。");
    if (code == "AUTH_REQUIRED") return QStringLiteral("音乐馆鉴权已失效，请重新连接或登录。");
    if (code == "CERTIFICATE_MISMATCH") return QStringLiteral("音乐馆证书与已配对指纹不一致。");
    if (code == "TIMEOUT") return QStringLiteral("等待结果超时；已提交的播放可能继续打开，请查询 /status。");
    if (code == "PLAYBACK_FAILED" || code == "TRACK_UNAVAILABLE") return QStringLiteral("歌曲暂时无法播放，请检查音源和播放器状态。");
    if (code == "CATALOG_NOT_SYNCED") return QStringLiteral("歌曲尚未同步到本地音乐馆目录，请刷新音乐馆后重试。");
    if (code == "SELECTION_TOO_LARGE") return QStringLiteral("匹配结果超过1000首或检索范围过大，请缩小到具体专辑或标签。本次未创建或修改歌单。");
    if (code == "EMPTY_SELECTION") return QStringLiteral("没有匹配的歌曲，本次未创建或修改歌单。");
    if (code == "READ_ONLY") return QStringLiteral("当前资料库处于只读模式，不能修改歌单。");
    if (code == "DATABASE_ERROR") return QStringLiteral("资料库操作失败，本次事务未提交。");
    if (code == "NO_CURRENT_TRACK" || code == "EMPTY_PLAYLIST") return QStringLiteral("没有可播放的当前歌曲或歌单内容。");
    if (code == "INVALID_SYNTAX") return QStringLiteral("请输入 /命令 或 /命令 {JSON参数}，每次一行。");
    if (code == "INPUT_TOO_LARGE") return QStringLiteral("输入超过 8 KiB，请缩短后发送。");
    if (code == "OWNER_CLOSED") return QStringLiteral("命令会话已关闭，请重新打开。");
    if (code == "QUEUE_FULL") return QStringLiteral("待执行命令已满，请稍后再试。");
    if (code == "SESSION_FULL") return QStringLiteral("本次命令会话已满，请关闭并重新打开会话。");
    if (code == "REQUEST_ID_CONFLICT") return QStringLiteral("请求编号已被不同内容使用。");
    if (code == "PROVIDER_UNAVAILABLE") return QStringLiteral("宿主命令通道不可用。");
    if (code == "INVALID_REQUEST") return QStringLiteral("命令请求格式无效。");
    return code;
}

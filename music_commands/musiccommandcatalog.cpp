#include "musiccommandcatalog.h"

namespace {
QJsonObject textField(int maximum = 256) { return {{"type", "string"}, {"minLength", 1}, {"maxLength", maximum}}; }
QJsonObject integerField(int minimum, int maximum) { return {{"type", "integer"}, {"minimum", minimum}, {"maximum", maximum}}; }
}
QJsonArray musicCommandCatalog(bool includeTools, bool includeVideo)
{
    QJsonArray commands;
    const auto add = [&](QString name, QString description, QJsonObject properties = {},
                         QJsonArray required = {}, bool readOnly = true) {
        commands.append(QJsonObject{{"name",name}, {"description",description}, {"readOnly",readOnly},
            {"parameters",QJsonObject{{"type","object"},{"properties",properties},
                {"required",required},{"additionalProperties",false}}}});
    };
    add("help", QStringLiteral("列出当前可用命令"));
    add("status", QStringLiteral("读取播放器当前状态"));
    if (includeVideo) {
        add("video.status", QStringLiteral("读取 MV 视频播放器的实际状态，与音乐播放器状态独立；不返回文件路径或播放链接。"));
        add("video.play", QStringLiteral("播放用户本轮明确提供的视频直链或本地文件路径；原样使用 source，不能猜测地址或按视频标题搜索。没提供路径/链接时询问用户，或按用户要求用 video.open 选本地文件。"),
            {{"source", textField(4096)}}, {"source"}, false);
        add("video.open", QStringLiteral("打开 MV 播放器的本地视频文件选择框，等待用户选文件。返回打开选择框并不代表视频已播放。"), {}, {}, false);
        add("video.pause", QStringLiteral("暂停当前视频，不操作音乐播放队列。"), {}, {}, false);
        add("video.resume", QStringLiteral("继续当前视频；没有已打开视频时需要用户提供来源。"), {}, {}, false);
        add("video.stop", QStringLiteral("停止当前视频，不操作音乐播放队列。"), {}, {}, false);
    }
    if (!includeTools) return commands;
    const QJsonObject source{{"type","string"},{"enum",QJsonArray{"local","server"}}};
    const QJsonObject server{{"type","string"},{"enum",QJsonArray{"server"}}};
    add("search", QStringLiteral("按标题、作者、专辑搜索本地或已配对音乐馆"),
        {{"source",source},{"query",textField()},{"limit",integerField(1,50)},{"offset",integerField(0,10000)}}, {"source","query"});
    add("tags.search", QStringLiteral("查询音乐馆已审核标准标签"),
        {{"source",server},{"query",textField()},{"limit",integerField(1,50)},{"offset",integerField(0,10000)}}, {"query"});
    add("tags.tracks", QStringLiteral("按一个真实标签检索音乐馆歌曲"),
        {{"source",server},{"tagRef",textField()},{"limit",integerField(1,50)},{"offset",integerField(0,10000)}}, {"tagRef"});
    add("track.get", QStringLiteral("读取已返回歌曲的元数据"), {{"trackRef",textField()}}, {"trackRef"});
    add("tracks.select", QStringLiteral("收集一个标签、专辑或歌手的全部歌曲，宿主自动分页并按字段精确匹配，返回 selectionRef 和数量，不播放。最多1000首；专辑可用 artist 限定同名专辑。标签仅支持 server，先 tags.search 取得 tagRef。"),
        {{"source",source},{"kind",QJsonObject{{"type","string"},{"enum",QJsonArray{"tag","album","artist"}}}},
         {"query",textField()},{"tagRef",textField()},{"artist",textField()}}, {"source","kind"});
    add("play", QStringLiteral("播放 trackRef 或 playlistRef，必须且只能指定一个"),
        {{"trackRef",textField()},{"playlistRef",textField()}}, {}, false);
    add("pause", QStringLiteral("暂停播放"), {}, {}, false);
    add("resume", QStringLiteral("继续播放"), {}, {}, false);
    add("stop", QStringLiteral("停止播放"), {}, {}, false);
    add("next", QStringLiteral("切换到当前队列的下一首，并等待播放器确认开始播放。"), {}, {}, false);
    add("previous", QStringLiteral("切换到当前队列的上一首，并等待播放器确认开始播放。"), {}, {}, false);
    add("volume.set", QStringLiteral("将音乐音量设为 0 到 100；用户说调大或调小时先用 status 读取当前音量，再小幅调整。返回实际音量，不控制视频音量。"),
        {{"value", integerField(0, 100)}}, {"value"}, false);
    add("mute.set", QStringLiteral("设置音乐静音；muted=true 静音，false 恢复声音。"),
        {{"muted", QJsonObject{{"type", "boolean"}}}}, {"muted"}, false);
    add("mode.set", QStringLiteral("设置播放顺序：loop 列表循环、random 随机播放、repeat-one 单曲循环。"),
        {{"mode", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"loop", "random", "repeat-one"}}}}}, {"mode"}, false);
    add("app.open", QStringLiteral("打开软件页面：settings 总设置，server 服务器，assistant 音乐助手，downloads 下载管理，plugins 插件管理。页面不可用时报告失败，不开启插件或更改连接。"),
        {{"page", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"settings", "server", "assistant", "downloads", "plugins"}}}}}, {"page"}, false);
    add("server.status", QStringLiteral("读取音乐馆连接状态、同步状态和曲目数量，不返回地址、凭据或证书。"));
    add("playlist.list", QStringLiteral("列出当前账户可访问的歌单"),
        {{"limit",integerField(1,50)},{"offset",integerField(0,10000)}});
    add("playlist.get", QStringLiteral("查询歌单内容"),
        {{"playlistRef",textField()},{"limit",integerField(1,50)},{"offset",integerField(0,10000)}}, {"playlistRef"});
    add("playlist.create", QStringLiteral("创建命名歌单；可传 selectionRef 在同一事务中加入整批歌曲。默认封面为内置 bg.png，无需传封面。持久化请求去重，不播放。"),
        {{"name",textField(128)},{"description",QJsonObject{{"type","string"},{"maxLength",1024}}},
         {"selectionRef",textField()}}, {"name"}, false);
    add("playlist.addselection", QStringLiteral("把 tracks.select 返回的全部歌曲一次加入已有歌单，自动去重，返回 added/skipped/failed 数量，不改变名称或封面，不播放。"),
        {{"playlistRef",textField()},{"selectionRef",textField()}}, {"playlistRef","selectionRef"}, false);
    add("playlist.add", QStringLiteral("批量加歌并逐项报告 added/skipped/failed"),
        {{"playlistRef",textField()},{"trackRefs",QJsonObject{{"type","array"},{"minItems",1},{"maxItems",50},{"items",textField()}}}}, {"playlistRef","trackRefs"}, false);
    return commands;
}
QString validateMusicCommand(const QString& command, const QJsonObject& arguments)
{
    QJsonObject schema;
    for (const auto& value : musicCommandCatalog(true, true))
        if (value.toObject().value("name").toString() == command) schema = value.toObject().value("parameters").toObject();
    if (schema.isEmpty()) return "UNKNOWN_COMMAND";
    const auto properties = schema.value("properties").toObject();
    for (const auto& required : schema.value("required").toArray())
        if (!arguments.contains(required.toString())) return "INVALID_ARGUMENTS";
    for (auto it = arguments.begin(); it != arguments.end(); ++it) {
        if (!properties.contains(it.key())) return "INVALID_ARGUMENTS";
        const auto rule = properties.value(it.key()).toObject();
        const auto type = rule.value("type").toString();
        if (type == "string" && (!it->isString() || it->toString().size() > rule.value("maxLength").toInt(256)
            || it->toString().trimmed().size() < rule.value("minLength").toInt())) return "INVALID_ARGUMENTS";
        if (rule.contains("enum") && !rule.value("enum").toArray().contains(*it)) return "INVALID_ARGUMENTS";
        if (type == "integer" && (!it->isDouble() || it->toDouble() != it->toInt(-1)
            || it->toInt() < rule.value("minimum").toInt() || it->toInt() > rule.value("maximum").toInt())) return "INVALID_ARGUMENTS";
        if (type == "boolean" && !it->isBool()) return "INVALID_ARGUMENTS";
        if (type == "array") {
            if (!it->isArray() || it->toArray().size() < 1 || it->toArray().size() > 50) return "INVALID_ARGUMENTS";
            for (const auto& item : it->toArray())
                if (!item.isString() || item.toString().trimmed().isEmpty() || item.toString().size() > 256) return "INVALID_ARGUMENTS";
        }
    }
    if (command == "play" && arguments.contains("trackRef") == arguments.contains("playlistRef")) return "INVALID_ARGUMENTS";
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

#include "spokenlibrary.h"
#include "directpluginplan.h"

namespace {
QJsonObject step(const QString &name, const QJsonObject &args = {}, const QString &binding = {}) {
    QJsonObject result{{"name", name}, {"args", args}};
    if (!binding.isEmpty()) result.insert("bind", binding);
    return result;
}

QString source(const QString &name) {
    return name == QStringLiteral("服务器") || name == QStringLiteral("音乐馆") ? "server" : "local";
}

QString label(QString name) {
    name = name.trimmed();
    if (name.startsWith(u'《') && name.endsWith(u'》')) return name.mid(1, name.size() - 2).trimmed();
    return name;
}

QJsonObject findPlaylist(const QString &name) {
    return step("playlist.list", {{"name", name}, {"limit", 2}}, "playlistRef");
}

QJsonArray collection(const QString &origin, const QString &kind, const QString &query, const QString &name,
                      bool create) {
    auto select = step("tracks.select", {{"source", source(origin)}, {"kind", kind}, {"query", query}},
                       "selectionRef");
    if (create) return {select, step("playlist.create", {{"name", name}})};
    return {findPlaylist(name), select, step("playlist.addselection")};
}

QStringList describe(const QJsonArray &rows) {
    QStringList lines;
    for (const auto &v : rows) {
        const auto row = v.toObject();
        QStringList labels{row.value("title").toString().left(64)};
        for (const auto &key : {"artist", "album"}) {
            const auto text = row.value(key).toString().left(48);
            if (!text.isEmpty()) labels << text;
        }
        lines << QStringLiteral("%1. %2").arg(lines.size() + 1).arg(labels.join(QStringLiteral(" · ")));
    }
    return lines;
}
}

QJsonArray SpokenLibrary::plan(const QStringList &clauses, int &index) {
    const auto &text = clauses.at(index);
    static const QRegularExpression details(
        QStringLiteral("^(?:查看|查询|看看|告诉我)(本地|音乐馆|服务器)?(?:歌曲?)?《([^《》]+)》(?:的)?(?:"
                       "歌曲?)?(?:详情|信息|资料)$"));
    const auto info = details.match(text);
    if (info.hasMatch()) {
        return {step("search",
                     {{"source", source(info.captured(1))},
                      {"query", info.captured(2).trimmed()},
                      {"limit", 50}},
                     "trackRef"),
                step("track.get")};
    }
    static const QRegularExpression tag(QStringLiteral(
        "^(搜索|查找|搜|查看|看看|播放|听听|把|将)(?:服务器|音乐馆)标签《([^《》]+)》"
        "(?:下|里)?(?:的)?(?:所有|全部)?(?:歌曲?)?(?:(?:做成|整理成|创建成)歌单《([^《》]+)》)?$"));
    const auto tagged = tag.match(text);
    if (tagged.hasMatch()) {
        const auto action = tagged.captured(1);
        const bool create = action == "把" || action == "将";
        if (create != tagged.hasCaptured(3)) return {};
        const QJsonObject query{{"query", tagged.captured(2).trimmed()}, {"limit", 50}};
        if (action.startsWith("搜") || action == "查找") return {step("tags.search", query)};
        const auto lookup = step("tags.search", query, "tagRef");
        if (action == "查看" || action == "看看") return {lookup, step("tags.tracks", {{"limit", 10}})};
        const auto select = step("tracks.select", {{"source", "server"}, {"kind", "tag"}}, "selectionRef");
        if (create)
            return {lookup, select, step("playlist.create", {{"name", tagged.captured(3).trimmed()}})};
        return {lookup, select, step("play")};
    }
    static const QRegularExpression position(
        QStringLiteral("^(?:播放|播|听|放)(?:我的)?歌单《([^《》]+)》(?:里|中)?的?第([0-"
                       "9零一二三四五六七八九十百两]{1,5})首(?:歌)?$"));
    const auto item = position.match(text);
    if (item.hasMatch()) {
        const int row = DirectPluginPlan::number(item.captured(2));
        if (row < 1 || row > 10001) return {};
        return {findPlaylist(item.captured(1).trimmed()),
                step("playlist.get", {{"offset", row - 1}, {"limit", 1}}, "trackRef"), step("play")};
    }
    static const QRegularExpression create(
        QStringLiteral("^(?:创建|新建|建|建立|做|生成)(?:一个|个|一张|张)?(?:叫做?|名为)?"
                       "(?:歌单(?:叫做?|名为)?(《[^《》]+》|[\\x{3400}-\\x{9fff}A-Za-z0-9]{1,48})|"
                       "(《[^《》]+》|[\\x{3400}-\\x{9fff}A-Za-z0-9]{1,48}?)(?:的)?歌单)$"));
    auto m = create.match(text);
    if (m.hasMatch()) {
        const auto name = label(m.hasCaptured(1) ? m.captured(1) : m.captured(2));
        if (name.isEmpty() || name.size() > 128) return {};
        // Creation with a collection is one database transaction. A failed
        // collection must not leave a newly created empty playlist.
        if (index + 1 < clauses.size()) {
            static const QRegularExpression fill(
                QStringLiteral("^(?:并|再)?把(本地|服务器|音乐馆)?(?:所有|全部)?(?:歌手)?(《[^《》]+》|["
                               "\\x{3400}-\\x{9fff}A-Za-z0-9]+?)"
                               "的(?:所有|全部)?歌曲?(?:都)?(?:放进|放入|加入|添加到)(?:这个|该)?歌单$"));
            const auto next = fill.match(clauses.at(index + 1));
            if (next.hasMatch()) {
                ++index;
                return collection(next.captured(1), "artist", label(next.captured(2)), name, true);
            }
        }
        // "建一个周杰伦歌单" can name an empty list or request an artist
        // collection. A quoted name, explicit naming verb or fill clause
        // already resolves this distinction.
        if (clauses.size() == 1 && m.hasCaptured(2) && !m.captured(2).startsWith(u'《') &&
            !text.contains(QStringLiteral("叫")) && !text.contains(QStringLiteral("名为")))
            return {QJsonObject{{"askPlaylist", name}}};
        return {step("playlist.create", {{"name", name}})};
    }
    static const QRegularExpression collect(QStringLiteral(
        "^(?:把|将)?(本地|服务器|音乐馆)?(?:的)?(歌手|专辑)(《[^《》]+》|[\\x{3400}-\\x{9fff}A-Za-z0-9]{1,"
        "64}?)"
        "(?:的)?(?:全部|所有)?(?:歌曲?)?(?:都)?(做成|创建成|建成|整理成|加入|添加到|放进|放入)"
        "(?:一个|已有|名为)?歌单(?:叫做?|名为)?《([^《》]+)》$"));
    m = collect.match(text);
    if (m.hasMatch()) {
        const bool make = m.captured(4).endsWith(QStringLiteral("成"));
        return collection(m.captured(1), m.captured(2) == QStringLiteral("专辑") ? "album" : "artist",
                          label(m.captured(3)), m.captured(5).trimmed(), make);
    }
    static const QRegularExpression playlist(QStringLiteral(
        "^(播放|放|播|听|查看|看看|列出|打开)(?:一下)?(?:我的)?"
        "(?:歌单(《[^《》]+》|[\\x{3400}-\\x{9fff}A-Za-z0-9]{1,48})|"
        "(《[^《》]+》|[\\x{3400}-\\x{9fff}A-Za-z0-9]{1,48}?)的?歌单)$"));
    m = playlist.match(text);
    if (m.hasMatch()) {
        const bool play = QStringList{"播放", "放", "播", "听"}.contains(m.captured(1));
        return {findPlaylist(label(m.hasCaptured(2) ? m.captured(2) : m.captured(3))),
                step(play ? "play" : "playlist.get")};
    }
    static const QRegularExpression current(
        QStringLiteral("^(?:把|将)?(?:这首|当前|正在播放的(?:这首)?)(?:歌|歌曲)?(?:加到|加入|加进|放入|"
                       "放进|放到|添加到|收进)(?:我的)?"
                       "(?:歌单(《[^《》]+》|[\\x{3400}-\\x{9fff}A-Za-z0-9]{1,48})|"
                       "(《[^《》]+》)(?:歌单)?|([\\x{3400}-\\x{9fff}A-Za-z0-9]{1,48}?)的?歌单)(?:里|里面)?$"));
    m = current.match(text);
    if (m.hasMatch())
        return {findPlaylist(label(m.captured(m.lastCapturedIndex()))), step("track.current", {}, "trackRefs"),
                step("playlist.add")};
    static const QRegularExpression add(
        QStringLiteral("^(?:把|将)?(本地|音乐馆|服务器)?(?:歌曲?)?《([^《》]+)》(?:加入|加进|加到|放入|"
                       "收进|添加到)(?:我的)?歌单《([^《》]+)》$"));
    m = add.match(text);
    if (m.hasMatch()) {
        return {findPlaylist(m.captured(3).trimmed()),
                step("search",
                     {{"source", source(m.captured(1))}, {"query", m.captured(2).trimmed()}, {"limit", 50}},
                     "trackRefs"),
                step("playlist.add")};
    }
    static const QRegularExpression artistSearch(QStringLiteral(
        "^(?:搜一下|搜索|搜搜|查找|找一下|找找|找一?首|搜)(本地|服务器|音乐馆)?(?:歌手)?"
        "(《[^《》]+》|[\\x{3400}-\\x{9fff}A-Za-z0-9]{1,48}?)(?:演唱|唱)?的(?:全部|所有)?歌曲?$"));
    m = artistSearch.match(text);
    if (m.hasMatch())
        return {step("search", {{"source", source(m.captured(1))}, {"query", label(m.captured(2))},
                                {"limit",50}})};
    static const QRegularExpression artist(
        QStringLiteral("^(?:播放|放|播|我想听|想听|听听)(本地|服务器|音乐馆)?(?:歌手)?(《[^《》]+》|[\\x{"
                       "3400}-\\x{9fff}A-Za-z0-9]{1,48}?)"
                       "(?:演唱|唱)?的(?:所有|全部)?(?:歌|歌曲|音乐)$"));
    m = artist.match(text);
    if (m.hasMatch())
        return {
            step("tracks.select",
                 {{"source", source(m.captured(1))}, {"kind", "artist"}, {"query", label(m.captured(2))}},
                 "selectionRef"),
            step("play")};
    static const QRegularExpression find(QStringLiteral(
        "^(播放|放一首|放首|放|播|来一首|来首|我想听|想听|听一下|听听|搜一下|搜索|搜搜|查找|找一下|找找|搜)"
        "(本地|服务器|音乐馆)?(?:里|上)?(?:的)?(?:歌曲?|音乐)?"
        "(?:([^《》]{1,48}?)(?:演唱|唱)?的)?(《[^《》]+》|[\\x{3400}-\\x{9fff}A-Za-z0-9]{1,64})$"));
    m = find.match(text);
    if (m.hasMatch()) {
        const bool play = !m.captured(1).contains(QRegularExpression(QStringLiteral("搜|查|找")));
        const auto title = label(m.captured(4));
        static const QRegularExpression nonTitle(QStringLiteral(
            "^第.+首|^歌单|播放列表|队列|^点|^首歌|^一首|^歌$|^歌曲$|^音乐$|^这个|^那首|^完|^这首|定时|"
            "音量|静音|倍速|速度|进度|快进|暂停|继续|循环|随机|换歌|视频|音箱|上一首|下一首|"
            "比当前|快一点|慢一点|当前播放|列表|打开|查一下|^正在|哪一首|是什么歌|^状态|^歌词|"
            "可以吗|好吗|怎么样|多少|是什么|[mM][vV]"));
        if (title.isEmpty() || (!m.captured(4).startsWith(u'《') && nonTitle.match(title).hasMatch()))
            return {};
        auto query = step("search", {{"source", source(m.captured(2))}, {"query", title}, {"limit", 50}},
                          play ? "trackRef" : "");
        query.insert("artist", m.captured(3).trimmed());
        if (play) return {query, step("play")};
        return {query};
    }
    return {};
}

QJsonArray SpokenLibrary::choose(QString text) const {
    if (m_expiry.hasExpired() || (m_choices.isEmpty() && m_pendingName.isEmpty())) return {};
    text = text.trimmed();
    text.remove(QRegularExpression(QStringLiteral("[。！!]+$")));
    if (text == "算了" || text == "取消" || text == "不要了") return {QJsonObject{{"dismissChoice", true}}};
    if (!m_pendingName.isEmpty()) {
        static const QRegularExpression empty(
            QStringLiteral("^(?:只(?:要|建|创建)?|建(?:一个)?)?空歌单(?:就好|就行|吧)?$|^就叫这个名字$"));
        static const QRegularExpression artist(QStringLiteral(
            "^(?:按歌手收集|按歌手(?:建单|整理)|(?:把)?(?:他|她|这位歌手|这个歌手)的(?:所有|全部)?"
            "歌曲?(?:都)?(?:放进去|加进去|加入歌单)|全部放进去)(?:吧)?$"));
        if (empty.match(text).hasMatch()) return {step("playlist.create", {{"name", m_pendingName}})};
        if (artist.match(text).hasMatch())
            return collection("本地", "artist", m_pendingName, m_pendingName, true);
        return {};
    }
    static const QRegularExpression number(
        QStringLiteral("^(?:(?:请|帮我)?(?:播放|选|播|放|听|就要|来))?第([0-9一二三四五六七八九十两]{1,3})"
                       "首(?:歌)?[！。!]?$"));
    const auto m = number.match(text.trimmed());
    if (!m.hasMatch()) return {};
    const int n = DirectPluginPlan::number(m.captured(1));
    if (n < 1 || n > m_choices.size()) return {};
    return {step("play", {{"trackRef", m_choices[n - 1]}})};
}

QString SpokenLibrary::clarification(const QJsonArray &plan) {
    if (plan.size() != 1) return {};
    const auto item = plan.first().toObject();
    if (item.value("dismissChoice").toBool()) return QStringLiteral("好，已取消这次选择。");
    const auto name = item.value("askPlaylist").toString();
    if (name.isEmpty()) return {};
    m_pendingName = name;
    m_expiry = QDeadlineTimer(120000);
    return QStringLiteral("想建一个叫《%1》的空歌单，还是把本地曲库中歌手“%1”的歌都放进去？\n"
                          "可以回“空歌单”“按歌手收集”或“算了”。")
        .arg(name);
}

void SpokenLibrary::reset() {
    m_choices = {};
    m_pendingName.clear();
    m_expiry = QDeadlineTimer();
}

bool SpokenLibrary::receive(const QJsonObject &current, const QJsonObject &data, QJsonArray &remaining,
                            QStringList &replies) {
    const auto name = current.value("name").toString();
    const auto binding = current.value("bind").toString();
    const auto args = current.value("args").toObject();
    const auto stop = [&](const QString &reason) {
        replies << reason;
        remaining = {};
        return true;
    };
    QString ref;
    if (name == "tags.search") {
        const auto query = args.value("query").toString();
        QStringList names;
        QStringList matches;
        for (const auto &item : data.value("tags").toArray()) {
            const auto row = item.toObject();
            const auto title = row.value("title").toString().trimmed();
            names << title;
            if (!title.compare(query, Qt::CaseInsensitive)) matches << row.value("tagRef").toString();
        }
        if (names.isEmpty()) return stop(QStringLiteral("音乐馆里没有找到标签《%1》。").arg(query));
        if (binding.isEmpty()) {
            replies << names.mid(0, 10).join(QStringLiteral(" · "));
            return true;
        }
        if (matches.size() != 1 || data.value("hasMore").toBool())
            return stop(QStringLiteral("请确认完整且唯一的标签名。找到的标签有 %1。")
                            .arg(names.mid(0, 10).join(QStringLiteral(" · "))));
        ref = matches.first();
    } else if (name == "playlist.get" && binding == "trackRef") {
        const auto rows = data.value("tracks").toArray();
        if (rows.size() != 1)
            return stop(QStringLiteral("歌单里没有第 %1 首。").arg(args.value("offset").toInt() + 1));
        ref = rows.first().toObject().value("trackRef").toString();
    } else if (name == "search" || name == "playlist.get" || name == "tags.tracks") {
        const auto query = args.value("query").toString();
        const auto artist = current.value("artist").toString();
        QJsonArray rows, exact;
        for (const auto &v : data.value("tracks").toArray()) {
            const auto row = v.toObject();
            if (!artist.isEmpty() &&
                artist.compare(row.value("artist").toString().trimmed(), Qt::CaseInsensitive))
                continue;
            rows.append(row);
            if (!query.compare(row.value("title").toString().trimmed(), Qt::CaseInsensitive))
                exact.append(row);
        }
        const bool more = data.value("hasMore").toBool();
        if (rows.isEmpty())
            return stop(name == "tags.tracks"    ? QStringLiteral("这个标签下暂时没有歌曲。")
                        : name == "playlist.get" ? QStringLiteral("这个歌单暂时没有歌曲。")
                        : more                   ? QStringLiteral("候选太多，请补充完整歌名。")
                                                 : QStringLiteral("没有找到《%1》。").arg(query));
        if (!binding.isEmpty() && !more && exact.size() == 1) {
            ref = exact.first().toObject().value("trackRef").toString();
        } else {
            if (!exact.isEmpty()) rows = exact;
            while (rows.size() > 10)
                rows.removeLast();
            const bool details =
                !remaining.isEmpty() && remaining.first().toObject().value("name") == "track.get";
            if (binding != "trackRefs" && !details) {
                m_choices = {};
                for (const auto &v : rows)
                    m_choices.append(v.toObject().value("trackRef"));
                m_expiry = QDeadlineTimer(120000);
            }
            const auto question = details ? QStringLiteral("请确认完整且唯一的歌名。")
                                  : binding == "trackRefs"
                                      ? QStringLiteral("请指定完整歌名，暂未加入歌单。")
                                      : QStringLiteral("想听第几首？可以说“播放第一首”。");
            const auto result = describe(rows).join('\n') + '\n' + question;
            if (!binding.isEmpty()) return stop(result);
            replies << result;
            return true;
        }
    } else if (name == "track.current") {
        ref = data.value("trackRef").toString();
    } else if (name == "playlist.list") {
        const auto rows = data.value("playlists").toArray();
        if (binding.isEmpty()) {
            QStringList names;
            for (const auto &v : rows)
                names << v.toObject().value("name").toString();
            replies << (names.isEmpty() ? QStringLiteral("当前没有歌单。")
                                        : names.join(QStringLiteral(" · ")));
            return true;
        }
        if (rows.size() != 1 || data.value("hasMore").toBool())
            return stop(rows.isEmpty()
                            ? QStringLiteral("没找到歌单《%1》。").arg(args.value("name").toString())
                            : QStringLiteral("有多个同名歌单，请先在歌单页确认。"));
        ref = rows.first().toObject().value("playlistRef").toString();
    } else if (name == "tracks.select") {
        if (!data.value("complete").toBool()) return stop(QStringLiteral("曲目没有收集完整，已停止。"));
        ref = data.value("selectionRef").toString();
    } else if (name == "playlist.create") {
        auto result = QStringLiteral("已创建歌单《%1》").arg(data.value("name").toString());
        if (data.contains("added"))
            result += QStringLiteral("，加入 %1 首").arg(data.value("added").toInt());
        replies << result + QStringLiteral("。");
        ref = data.value("playlistRef").toString();
    } else if (name == "playlist.add" || name == "playlist.addselection") {
        int added = data.value("added").toInt(), skipped = data.value("skipped").toInt();
        for (const auto &v : data.value("items").toArray()) {
            if (v.toObject().value("outcome") == "added") ++added;
            if (v.toObject().value("outcome") == "skipped") ++skipped;
        }
        replies << QStringLiteral("已加入 %1 首，跳过重复歌曲 %2 首。").arg(added).arg(skipped);
        return true;
    } else
        return false;
    if (binding.isEmpty()) return true;
    if (ref.isEmpty()) return stop(QStringLiteral("没有取得有效的曲库记录，后续操作已停止。"));
    // Only supply pre-declared reference slots to the immediately dependent step.
    // The tool response can never introduce a command, argument name or free text.
    for (int i = 0; i < remaining.size(); ++i) {
        auto target = remaining.at(i).toObject();
        const auto command = target.value("name").toString();
        if (binding == "playlistRef" &&
            (command == "search" || command == "tracks.select" || command == "track.current"))
            continue;
        auto params = target.value("args").toObject();
        if (binding == "trackRefs")
            params.insert(binding, QJsonArray{ref});
        else
            params.insert(binding, ref);
        target.insert("args", params);
        remaining.replace(i, target);
        return true;
    }
    return stop(QStringLiteral("后续步骤已失效，请重新发起请求。"));
}

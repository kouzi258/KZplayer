#include "spokenplan.h"
#include "directpluginplan.h"
#include "spokenlibrary.h"

namespace {
int durationSeconds(const QString &text) {
    if (text == QStringLiteral("一刻钟")) return 900;
    if (text == QStringLiteral("三刻钟")) return 2700;
    if (text == QStringLiteral("半分钟") || text == QStringLiteral("半分")) return 30;
    if (text == QStringLiteral("半小时") || text == QStringLiteral("半个小时")) return 1800;
    static const QRegularExpression clock(QStringLiteral("^([0-9]{1,4})[:：]([0-5][0-9])$"));
    auto m = clock.match(text);
    if (m.hasMatch()) return m.captured(1).toInt() * 60 + m.captured(2).toInt();
    static const QRegularExpression units(
        QStringLiteral("^(?:([0-9零一二三四五六七八九十百两]{1,5})(?:个)?小时)?"
                       "(?:([0-9零一二三四五六七八九十百两]{1,5})分(?:钟)?)?"
                       "(?:([0-9零一二三四五六七八九十百两]{1,5})秒(?:钟)?|(半))?$"));
    m = units.match(text);
    if (!m.hasMatch() || text.isEmpty()) return -1;
    const auto part = [&](int i) { return m.hasCaptured(i) ? DirectPluginPlan::number(m.captured(i)) : 0; };
    const int h = part(1), min = part(2), sec = part(3);
    if (h < 0 || h > 24 || min < 0 || sec < 0 || (m.hasCaptured(1) && min > 59) ||
        ((m.hasCaptured(1) || m.hasCaptured(2)) && sec > 59))
        return -1;
    if (m.hasCaptured(4) && !m.hasCaptured(1) && !m.hasCaptured(2)) return -1;
    return h * 3600 + min * 60 + sec + (m.hasCaptured(4) ? (m.hasCaptured(2) ? 30 : 1800) : 0);
}
int minuteOfDay(QString text) {
    static const QRegularExpression clock(QStringLiteral("^([0-9]{1,2})[:：]([0-5][0-9])$"));
    auto m = clock.match(text);
    if (m.hasMatch()) return m.captured(1).toInt() * 60 + m.captured(2).toInt();
    static const QRegularExpression spoken(
        QStringLiteral("^(早上|上午|中午|下午|晚上|夜里|凌晨)?(.{1,3})点(?:(半)|(.{1,3}?)分?)?$"));
    m = spoken.match(text);
    if (!m.hasMatch()) return -1;
    const auto period = m.captured(1);
    int h = DirectPluginPlan::number(m.captured(2));
    const int min = m.hasCaptured(3) ? 30 : m.hasCaptured(4) ? DirectPluginPlan::number(m.captured(4)) : 0;
    if (h < 0 || h >= 24 || min < 0 || min >= 60 || (!period.isEmpty() && h > 12)) return -1;
    if (period == "下午" || period == "晚上" || period == "夜里" || period == "中午") {
        if (h < 12)
            h += 12;
        else if (period == "晚上" || period == "夜里")
            h = 0;
    } else if (h == 12 && !period.isEmpty())
        h = 0;
    return h * 60 + min;
}
QString clockText(qint64 ms) {
    const auto s = qMax<qint64>(0, ms / 1000);
    return QStringLiteral("%1:%2").arg(s / 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'));
}
QStringList splitRequest(QString text) {
    if (text.size() > 512 || text.contains('\n') || text.contains('@')) return {};
    text = text.trimmed();
    text.remove(QRegularExpression(QStringLiteral("^(?:你好[，, ]*)?(?:小汐[，, ]*)?")));
    text.remove(QRegularExpression(QStringLiteral("[。！!]+$")));
    // Quoted titles may themselves contain punctuation or ordering words.
    QStringList titles;
    static const QRegularExpression quoted(
        QStringLiteral("《([^《》]+)》|“([^“”]+)”|\"([^\"]+)\"|「([^「」]+)」"));
    if (text.contains(QChar(0x1f))) return {};
    for (auto it = quoted.globalMatch(text); it.hasNext();) {
        const auto raw = it.next().captured();
        titles.append(QStringLiteral("《%1》").arg(raw.mid(1, raw.size() - 2)));
    }
    text.replace(quoted, QChar(0x1f));
    text.remove(QRegularExpression("\\s+"));
    // Only fixed, unambiguous politeness / boundary forms are rewritten.
    // Quoted titles have already been masked above.
    text.replace(QRegularExpression(QStringLiteral("^(?:能|能不能|可以)帮我(.+)吗$")), QStringLiteral("\\1"));
    text.replace(QRegularExpression(QStringLiteral("^这首(?:歌)?(?:播|放)完就别播了$")),
                 QStringLiteral("播完这首就停"));
    if (text.contains(
            QRegularExpression(QStringLiteral("《|》|“|”|「|」|\"|别|不要|不用|不想|不能|不许|先不|没让|"
                                              "不是让|假如|如果|是否|能否|例如|比如|怎么|如何|什么意思"))))
        return {};
    text.remove(QRegularExpression(QStringLiteral("[?？]+$")));
    auto clauses = text.split(
        QRegularExpression(QStringLiteral("(?:[,，。；;、]+(?:然后|接着|再|并且|并|顺便)?|然后|接着再|并且|"
                                          "(?:再|并|顺便)(?=把|将|快进|快退|后退|倒退|打开|开|关|给我|收|"
                                          "加|切|调|改|跳|静音|换|暂停|继续|放|播放|上[一首]|下[一首]))")),
        Qt::KeepEmptyParts);
    if (clauses.size() == 2 && (clauses.first() == "这首好听" || clauses.first() == "这首歌真好听") &&
        clauses.last().startsWith("收藏"))
        clauses.removeFirst();
    if (clauses.size() > 6) return {};
    for (auto &part : clauses) {
        part.remove(QRegularExpression(QStringLiteral(
            "^(?:(?:麻烦(?:你)?|请(?:你)?|帮我|给我|先|再|顺便|然后|接着|最后|请帮我)){1,5}")));
        part.remove(QRegularExpression(QStringLiteral("(?:吧|谢谢)$")));
        if (part.isEmpty()) return {};
        while (part.contains(QChar(0x1f))) {
            if (titles.isEmpty()) return {};
            part.replace(part.indexOf(QChar(0x1f)), 1, titles.takeFirst());
        }
    }
    return clauses;
}
QJsonObject matchClause(const QString &clause, const QJsonArray &catalog) {
    QJsonObject selected;
    for (const auto &value : catalog) {
        const auto tool = value.toObject();
        if (!tool.value("localTargets").toArray().isEmpty()) continue;
        const auto name = tool.value("name").toString();
        const auto rules = tool.value(tool.value("localIntents").toBool() ? "intents" : "direct").toArray();
        for (const auto &r : rules) {
            const auto rule = r.toObject();
            const auto expression = rule.value("match").toString();
            const auto prefix = tool.value("localPrefix").toString();
            const auto pattern = prefix.isEmpty() ? expression : prefix + "(?:" + expression + ")";
            if (expression.isEmpty() || pattern.size() > 480 || pattern.contains('@')) continue;
            const QRegularExpression re(QRegularExpression::anchoredPattern(pattern),
                                        QRegularExpression::CaseInsensitiveOption);
            const auto m = re.match(clause);
            if (!m.hasMatch()) continue;
            auto args = rule.value("arguments").toObject();
            if (rule.contains("text")) {
                const auto value = m.captured(1).trimmed();
                if (value.isEmpty()) continue;
                args.insert(rule.value("text").toString(), value);
            }
            if (rule.contains("clock")) {
                const int minute = minuteOfDay(m.captured(1));
                if (minute < 0 || minute >= 1440) continue;
                args.insert(rule.value("clock").toString(), minute);
            }
            if (rule.contains("title")) {
                const auto title = m.captured(2).trimmed();
                if (title.isEmpty()) continue;
                args.insert(rule.value("title").toString(), title);
            }
            if (rule.contains("integer") || rule.contains("duration")) {
                const bool duration = rule.contains("duration");
                const auto captured = m.captured(1).isEmpty() ? m.captured(2) : m.captured(1);
                const int n = duration ? durationSeconds(captured) : DirectPluginPlan::number(captured);
                if (n < 0) continue;
                args.insert(rule.value(duration ? "duration" : "integer").toString(),
                            rule.value("negative").toBool() ? -n : n);
            }
            if (!validateMusicCommand(name, args, {tool}).isEmpty()) return {};
            const QJsonObject step{
                {"name", name}, {"args", args}, {"generation", tool.value("generation")}};
            if (!selected.isEmpty() && selected != step) return {};
            selected = step;
        }
    }
    return selected;
}
QString modeLabel(const QString &mode) {
    if (mode == "loop") return QStringLiteral("列表循环");
    if (mode == "repeat-one") return QStringLiteral("单曲循环");
    if (mode == "random") return QStringLiteral("随机播放");
    return {};
}
}
QJsonArray SpokenPlan::match(const QString &input, const QJsonArray &catalog) {
    const auto trimmed = input.trimmed();
    const bool question = trimmed.endsWith('?') || trimmed.endsWith(u'？');
    if (!question) {
        if (const auto board = DirectPluginPlan::match(input, catalog); !board.isEmpty()) return board;
    }
    QJsonArray plan;
    const auto clauses = splitRequest(input);
    QSet<QString> available;
    for (const auto &value : catalog)
        available.insert(value.toObject().value("name").toString());
    for (int i = 0; i < clauses.size(); ++i) {
        const auto &clause = clauses.at(i);
        if (!plan.isEmpty() && plan.last().toObject().value("name") == "playlist.create" &&
            (clause == "播放这个歌单" || clause == "播放它" || clause == "直接播放")) {
            if (!available.contains("play")) return {};
            auto producer = plan.last().toObject();
            producer.insert("bind", "playlistRef");
            plan.replace(plan.size() - 1, producer);
            plan.append(QJsonObject{{"name", "play"}, {"args", QJsonObject{}}});
            continue;
        }
        QString normalized = clause;
        if (!plan.isEmpty() && plan.last().toObject().value("name") == "volume.set" &&
            clause.contains(QRegularExpression(QStringLiteral("^改(?:为|成|到)[0-9]{1,3}%?$"))))
            normalized.prepend(QStringLiteral("音量"));
        const auto direct = matchClause(normalized, catalog);
        if (!direct.isEmpty()) {
            plan.append(direct);
            continue;
        }
        const auto library = SpokenLibrary::plan(clauses, i);
        if (!library.isEmpty()) {
            for (const auto &action : library) {
                const auto step = action.toObject();
                if (step.contains("askPlaylist"))
                    return !question && clauses.size() == 1 && available.contains("playlist.create") &&
                                   available.contains("tracks.select")
                               ? library
                               : QJsonArray{};
                if (!available.contains(step.value("name").toString())) return {};
                plan.append(step);
            }
            continue;
        }
        return {};
    }
    if (question) {
        for (const auto &v : catalog) {
            const auto definition = v.toObject();
            if (definition.value("readOnly").toBool()) continue;
            for (const auto &s : plan)
                if (s.toObject().value("name") == definition.value("name")) return {};
        }
    }
    return plan.size() <= 8 ? plan : QJsonArray{};
}

QString SpokenPlan::unresolvedRequest(const QString &input, const QJsonArray &catalog) {
    static const QRegularExpression quiet(QStringLiteral("^(?:小汐[，, ]*)?(?:请|麻烦|帮我)?安静一下(?:吧)?[。！!]?$"));
    if (quiet.match(input.trimmed()).hasMatch()) {
        for (const auto &v : catalog)
            if (v.toObject().value("name") == "mute.set")
                return QStringLiteral("想暂停播放，还是想让音乐继续走进度但不出声？请说“暂停”或“静音”。");
        return QStringLiteral("要暂停音乐吗？可以说“暂停”。音量控制插件当前不可用。");
    }
    QString plain = input.left(4000);
    plain.remove(QRegularExpression(QStringLiteral("《[^《》]*》|“[^“”]*”|\"[^\"]*\"|「[^「」]*」")));
    // A delayed request is never an authorization to act immediately, even
    // after the relevant plugin was disabled or a time value was out of range.
    static const QRegularExpression delayed(QStringLiteral(
        "(?:小时|分钟|秒钟?|分|一会儿?|稍|以后|之后|过会儿?)\\s*(?:以|之)?后|"
        "(?:[0-9零一二三四五六七八九十两]点|[0-9]{1,2}[:：][0-9]{2})(?=.{0,12}(?:播|暂停|停止|放歌|切歌|"
        "静音|播放))|"
        "(?:明天|后天|定时|稍后|等会|等一下|一会儿|播完|听完|放完|结束后|等到|刻钟|过.{1,7}(?:小时|分|秒))"
        ".{0,16}(?:停|播|放|切歌|静音|关音乐|继续)|"
        "(?:暂停|停歌|停播|静音|继续播放|播放音乐|停止播放).{0,6}(?:小时|分钟|秒钟?|刻钟)"));
    if (delayed.match(plain).hasMatch() &&
        plain.contains(QRegularExpression(
            QStringLiteral("暂停|停止|停歌|播放|放歌|切歌|静音|关音乐|播完|听完|放完|下一首|继续"))))
        return QStringLiteral(
            "没有执行即时操作。请检查播放定时插件及时间，例如“十分钟后暂停”或“晚上八点播放歌单《晚风》”。");
    if (plain.trimmed().endsWith('?') || plain.trimmed().endsWith(u'？')) return {};
    const auto clauses = splitRequest(input);
    if (clauses.size() > 1) {
        QSet<QString> writers;
        for (const auto &value : catalog) {
            const auto tool = value.toObject();
            if (!tool.value("readOnly").toBool()) writers.insert(tool.value("name").toString());
        }
        for (int i = 0; i < clauses.size(); ++i) {
            const auto direct = matchClause(clauses.at(i), catalog);
            const auto steps = direct.isEmpty() ? SpokenLibrary::plan(clauses, i) : QJsonArray{direct};
            for (const auto &step : steps) {
                if (writers.contains(step.toObject().value("name").toString()))
                    return QStringLiteral(
                        "有一步未能确认，整句尚未执行。请检查插件或分开说，也可以问“你能做什么”。");
            }
        }
    }
    return {};
}

QString SpokenPlan::receipt(const QString &command, const QJsonObject &data) {
    const auto message = data.value("message").toString();
    if (!message.isEmpty()) return message;
    const auto title = data.value("title").toString();
    const auto mode = modeLabel(data.value("mode").toString());
    const auto volume = QStringLiteral("音量 %1%").arg(data.value("volume").toInt());
    if (command == "video.open") return QStringLiteral("已打开视频选择器，请在电脑上选择文件。");
    if (command == "video.pause") return QStringLiteral("已暂停 MV。");
    if (command == "video.stop") return QStringLiteral("已停止播放 MV。");
    if (command == "video.current" || command == "video.resume" || command == "video.play")
        return title.isEmpty() ? QStringLiteral("正在播放 MV。")
                               : QStringLiteral("正在播放 MV《%1》。").arg(title);
    if (command == "video.status") {
        const auto state = data.value("state").toString();
        const auto label = state == "playing"     ? QStringLiteral("播放中")
                           : state == "paused"    ? QStringLiteral("已暂停")
                           : state == "buffering" ? QStringLiteral("缓冲中")
                           : state == "opening"   ? QStringLiteral("正在打开")
                                                  : QStringLiteral("未播放");
        return QStringLiteral("MV %1 · %2 · %3 / %4")
            .arg(label, title, clockText(data.value("positionMs").toInteger()),
                 clockText(data.value("durationMs").toInteger()));
    }
    if (command == "volume.set" || command == "volume.adjust")
        return volume +
               (data.value("muted").toBool() ? QStringLiteral("，当前仍是静音。") : QStringLiteral("。"));
    if (command == "mute.set")
        return data.value("muted").toBool() ? QStringLiteral("已静音。")
                                            : QStringLiteral("已解除静音，%1。").arg(volume);
    if (command == "mode.set") return QStringLiteral("已切换为%1。").arg(mode);
    if (command == "pause") return QStringLiteral("已暂停播放。");
    if (command == "stop") return QStringLiteral("已停止播放。");
    if (command == "seek")
        return QStringLiteral("进度 %1 / %2。")
            .arg(clockText(data.value("positionMs").toInteger()),
                 clockText(data.value("durationMs").toInteger()));
    if (command == "favorite.set")
        return (data.value("liked").toBool() ? QStringLiteral("已收藏《%1》。")
                                             : QStringLiteral("已取消收藏《%1》。"))
            .arg(title);
    if (command == "track.get") {
        QStringList fields{QStringLiteral("《%1》").arg(title)};
        for (const auto key : {"artist", "album"})
            if (!data.value(key).toString().isEmpty()) fields << data.value(key).toString();
        if (data.value("durationMs").toInteger() > 0)
            fields << clockText(data.value("durationMs").toInteger());
        fields << (data.value("source") == "server" ? QStringLiteral("音乐馆")
                                                    : QStringLiteral("本地曲库"));
        return fields.join(QStringLiteral(" · "));
    }
    if (command == "queue.list") {
        QStringList lines;
        for (const auto &v : data.value("tracks").toArray()) {
            const auto item = v.toObject();
            lines << QStringLiteral("%1. %2%3")
                         .arg(item.value("number").toInt())
                         .arg(item.value("title").toString(),
                              item.value("current").toBool() ? QStringLiteral("（当前）") : QString());
        }
        if (lines.isEmpty()) return QStringLiteral("播放队列为空。");
        return QStringLiteral("播放队列共 %1 首\n%2")
            .arg(data.value("total").toInt())
            .arg(lines.join('\n'));
    }
    if (command == "resume" || command == "play" || command == "previous" || command == "next" ||
        command == "queue.play" || command == "library.play")
        return title.isEmpty() ? QStringLiteral("正在播放音乐。")
                               : QStringLiteral("正在播放《%1》。").arg(title);
    if (command == "status") {
        const auto state = data.value("state").toString();
        QString label = state == "playing"   ? QStringLiteral("正在播放")
                        : state == "paused"  ? QStringLiteral("已暂停")
                        : state == "stopped" ? QStringLiteral("已停止")
                        : state == "failed"  ? QStringLiteral("播放失败")
                                             : QStringLiteral("当前歌曲");
        QStringList lines;
        if (title.isEmpty())
            lines << QStringLiteral("当前没有歌曲。");
        else {
            lines << label + QStringLiteral("《%1》").arg(title);
            if (!data.value("artist").toString().isEmpty()) lines << data.value("artist").toString();
        }
        if (data.contains("volume")) lines << volume;
        if (data.value("durationMs").toInteger() > 0) {
            const auto current = data.value("positionMs").toInteger();
            const auto total = data.value("durationMs").toInteger();
            lines << clockText(current) + " / " + clockText(total)
                  << QStringLiteral("剩余 %1").arg(clockText(total - current));
        }
        if (data.value("muted").toBool()) lines << QStringLiteral("已静音");
        if (!mode.isEmpty()) lines << mode;
        return lines.join(QStringLiteral(" · "));
    }
    if (command == "server.status") {
        QStringList names;
        for (const auto &v : data.value("servers").toArray()) {
            const auto server = v.toObject();
            names << QStringLiteral("%1%2，%3 首")
                         .arg(server.value("displayName").toString(), server.value("state") == "online"
                                                                          ? QStringLiteral("在线")
                                                                          : QStringLiteral("未连接"))
                         .arg(server.value("trackCount").toInt());
        }
        return names.isEmpty() ? QStringLiteral("没有已连接的音乐馆。") : names.join('\n');
    }
    if (command == "app.open") return QStringLiteral("已打开相应页面。");
    if (command == "help") {
        QStringList examples;
        for (const auto &tool : data.value("commands").toArray()) {
            const auto samples = tool.toObject().value("examples").toArray();
            if (!samples.isEmpty()) examples << samples.first().toString();
        }
        examples.removeAll(QStringLiteral("你能做什么"));
        return QStringLiteral("可以用“然后”把几步连起来。试试下面的说法。\n• %1")
            .arg(examples.join(QStringLiteral("\n• ")));
    }
    return QStringLiteral("已完成操作。");
}

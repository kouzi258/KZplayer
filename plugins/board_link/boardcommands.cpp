#include "boardlinkplugin.h"
#include "boardaliases.h"
#include "interface/IPhonePlayback.h"
#include <QRegularExpression>
#include <utility>

void BoardLinkPlugin::send(Delivery delivery, const QByteArray& frame, Reply done, int timeout)
{
    if (delivery == Delivery::Blocking)
        done(m_link.request(frame, timeout));
    else
    {
        m_link.requestAsync(frame, std::move(done), timeout);
        // A cancelled observation cannot recall a command already on the wire.
        if (m_toolOperation && m_link.busy() && frame != "STATUS")
            m_toolOperation->setProperty("submitted", true);
    }
}

void BoardLinkPlugin::transfer(Delivery delivery, bool toBoard, Reply done)
{
    const auto pc = playback()->dispatch({{"op", "state"}});
    send(delivery, "STATUS", [this, delivery, toBoard, pc, done](const QJsonObject& board) {
        if (!board.value("ok").toBool())
            return done(board);
        auto* host = playback();
        if (!host || !m_started)
            return done({{"error", "offline"}});
        const auto id = pc.value("id").toString();
        if (toBoard)
        {
            static const QRegularExpression valid(QStringLiteral("^[a-f0-9]{64}$"));
            if (!valid.match(id).hasMatch() || !pc.value("playing").toBool())
                return done({{"error", "no_song"}});
            const int volume = qBound(0, board.value("localVolume").toInt(20), 100);
            return playOnBoard(delivery, id, id, volume, done);
        }
        // A user may have selected another track while STATUS was in flight.
        const auto current = host->dispatch({{"op", "state"}});
        if (current.value("id") != pc.value("id") || current.value("playing") != pc.value("playing"))
            return done({{"error", "changed"}});
        playOnPc(delivery, board, done);
    });
}

void BoardLinkPlugin::playOnBoard(Delivery delivery, const QString& id, const QString& boardId,
                                  int volume, Reply done)
{
    auto* host = playback();
    if (!host || !m_started)
        return done({{"error", "offline"}});
    const auto current = host->dispatch({{"op", "state"}});
    if (current.value("id") != id || !current.value("playing").toBool())
        return done({{"error", "changed"}});
    const auto position = qMax(0, current.value("position").toInt());
    const auto frame = "HANDOFF " + boardId.toLatin1() + ' ' + QByteArray::number(position) + ' ' +
                       QByteArray::number(volume);
    send(delivery, frame, [this, delivery, id, boardId, volume, done](const QJsonObject& reply) {
        auto* pc = playback();
        if (pc && id == boardId && reply.value("error") == "missing")
        {
            const auto match = BoardAliases::match(BoardAliases::receipts(), pc, id, true);
            if (!match.isEmpty() && match != id)
                return playOnBoard(delivery, id, match, volume, done);
        }
        if (!reply.value("ok").toBool())
            return done(reply);
        if (reply.value("id") != boardId || !reply.value("playing").toInt())
            return done({{"error", "not_ready"}});
        // Stop the original player only after the exact ID is playing on the speaker.
        if (!pc || !pc->dispatch({{"op", "state"}}).value("playing").toBool() ||
            pc->dispatch({{"op", "take"}, {"id", id}}).contains("error"))
            return send(delivery, "PAUSE", [done](const QJsonObject&) { done({{"error", "changed"}}); });
        done(reply);
    }, 1250);
}

void BoardLinkPlugin::playOnPc(Delivery delivery, const QJsonObject& board, Reply done)
{
    if (board.value("mode") == "pc")
        return done({{"error", "local_only"}});
    auto* host = playback();
    auto id = board.value("id").toString();
    if (id.size() != 64)
        return done({{"error", "missing"}});
    if (host->localAudioPath(id).isEmpty())
        id = BoardAliases::match(BoardAliases::receipts(), host, id, false);
    if (id.isEmpty())
        return done({{"error", "missing"}});
    const auto pc = host->dispatch({{"op", "transfer"}, {"id", id}, {"value", board.value("position")}});
    if (pc.contains("error") || pc.value("id") != id || !pc.value("playing").toBool())
        return done({{"error", "not_ready"}});
    syncDesktop();
    send(delivery, "PC", [this, id, done](const QJsonObject& reply) {
        if (!reply.value("ok").toBool() && playback())
            playback()->dispatch({{"op", "take"}, {"id", id}});
        done(reply);
    });
}

void BoardLinkPlugin::execute(Delivery delivery, const QString& op, const QJsonObject& a, Reply done)
{
    if (!m_started || !playback() || !m_link.online())
        return done({{"error", "offline"}});
    if (m_link.busy())
        return done({{"error", "busy"}});
    auto request = [this, delivery, &done](const QByteArray& frame, int timeout = 640) {
        send(delivery, frame, std::move(done), timeout);
    };
    if (op == "status" || op == "library")
        return request("STATUS");
    if (op == "song")
    {
        // Only select a unique indexed item. The title is never sent over UART.
        auto clean = [](const QString& text) {
            return text.normalized(QString::NormalizationForm_KC)
                .toCaseFolded()
                .remove(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N}]")));
        };
        const auto query = clean(a.value("title").toString());
        if (query.isEmpty())
            return done({{"error", "song_missing"}});
        if (m_titles.size() != m_link.state().value("count").toInt())
            return done({{"error", "reading"}});
        QList<int> exact, partial;
        for (const auto& item : m_titles)
        {
            const auto row = item.toObject();
            const auto title = clean(row.value("title").toString());
            if (title == query)
                exact.append(row.value("track").toInt());
            else if (query.size() >= 2 && title.contains(query))
                partial.append(row.value("track").toInt());
        }
        const auto& found = exact.isEmpty() ? partial : exact;
        if (found.isEmpty())
            return done({{"error", "song_missing"}});
        if (found.size() != 1)
            return done({{"error", "ambiguous"}});
        return request("TRACK " + QByteArray::number(found.first()), 1150);
    }
    if (op == "handoff")
        return transfer(delivery, a.value("target") == "board", std::move(done));
    if (op == "mode")
    {
        syncDesktop();
        return request(a.value("target") == "pc" ? "PC" : "LOCAL");
    }
    if (op == "transport")
    {
        const auto action = a.value("action").toString();
        if (action == "pause" && m_link.state().value("mode") == "pc")
            return request("LOCAL");
        if (!QStringList{"play", "pause", "next", "prev"}.contains(action))
            return done({{"error", "range"}});
        return request(action.toUpper().toLatin1(), 1150);
    }
    if (op == "light")
    {
        const int index = QStringList{"off", "music", "warm"}.indexOf(a.value("style").toString());
        if (index < 0)
            return done({{"error", "range"}});
        return request("LED " + QByteArray::number(index));
    }
    if (op == "source")
    {
        const int index = QStringList{"tf", "flash", "demo"}.indexOf(a.value("bank").toString());
        if (index < 0)
            return done({{"error", "range"}});
        if (index == 0 && !m_link.state().value("tf").toInt())
            return done({{"error", "no_media"}});
        return request("SOURCE " + QByteArray::number(index), 2400);
    }
    if (op == "repeat")
    {
        const int index = QStringList{"loop", "one", "shuffle"}.indexOf(a.value("order").toString());
        if (index < 0)
            return done({{"error", "range"}});
        return request("REPEAT " + QByteArray::number(index));
    }
    if (op == "sleep")
    {
        int n = a.value("minutes").toInt(-1);
        if (n < 0 || n > 1440)
            return done({{"error", "range"}});
        return request("TIMER " + QByteArray::number(n * 60));
    }
    if (op == "volume")
    {
        const int level = a.value("level").toInt(-1);
        if (level < 0 || level > 100)
            return done({{"error", "range"}});
        return request("VOLUME " + QByteArray::number(level));
    }
    if (op == "seek")
    {
        const int seconds = a.value("seconds").toInt(-1);
        if (seconds < 0 || seconds > 86400)
            return done({{"error", "range"}});
        return request("SEEK " + QByteArray::number(seconds * 1000));
    }
    if (op == "track" || op == "list")
    {
        const int index = a.value("index").toInt(-1);
        if (index < 1 || index > (op == "track" ? 512 : 24))
            return done({{"error", "range"}});
        return request(op.toUpper().toLatin1() + ' ' + QByteArray::number(index), 1100);
    }
    return done({{"error", "unknown"}});
}

QJsonObject BoardLinkPlugin::invokeTool(const QString& name, const QJsonObject& args, QString* error)
{
    // Older hosts use the original synchronous ABI. They still get the actual ACK.
    QJsonObject result;
    callTool(nullptr, name, args, [&result, error](QJsonObject data, QString code) {
        result = std::move(data);
        if (error)
            *error = std::move(code);
    });
    return result;
}

void BoardLinkPlugin::invokeToolAsync(QObject* operation, const QString& name, const QJsonObject& args,
                                      Completion done)
{
    if (!operation)
        return done({}, "INVALID_OWNER");
    callTool(operation, name, args, std::move(done));
}

void BoardLinkPlugin::callTool(QObject* operation, const QString& name, const QJsonObject& args,
                               Completion done)
{
    if (!m_started)
        return done({}, "PLUGIN_TOOL_UNAVAILABLE");
    if (!name.startsWith("plugin.board."))
        return done({}, "UNKNOWN_COMMAND");
    const QString op = name.mid(13);
    if ((op == "handoff" || op == "mode") && args.value("target") != "pc" &&
        args.value("target") != "board")
        return done({}, "INVALID_ARGUMENTS");
    if (m_link.busy())
        return done({}, "BOARD_BUSY");

    QMetaObject::Connection cancel;
    m_toolOperation = operation;
    if (operation)
        cancel = connect(operation, &QObject::destroyed, &m_link, &LingxiLink::cancelRequest);
    execute(operation ? Delivery::Deferred : Delivery::Blocking, op, args,
            [this, op, args, cancel, done = std::move(done)](const QJsonObject& reply) {
        disconnect(cancel);
        m_toolOperation.clear();
        QString error;
        const auto result = describe(op, args, reply, &error);
        done(result, error);
    });
}

QJsonObject BoardLinkPlugin::describe(const QString& op, const QJsonObject& args,
                                      QJsonObject r, QString* error)
{
    if (!r.value("ok").toBool())
    {
        if (error)
            *error = "BOARD_" + r.value("error").toString("timeout").toUpper();
        return {};
    }
    const bool remote = r.value("mode") == "pc";
    QString message;
    if (op == "light")
        message =
            tr("音箱灯光已切换为%1。")
                .arg(QStringList{tr("关闭"), tr("音乐律动"), tr("暖光")}.value(r.value("led").toInt()));
    else if (op == "volume")
        message = tr("音箱音量已设为 %1。").arg(r.value("localVolume").toInt());
    else if (op == "sleep")
        message = r.value("sleep").toInt()
                      ? tr("音箱将在 %1 分钟后停止播放。").arg(args.value("minutes").toInt())
                      : tr("已取消音箱定时。");
    else if (op == "library")
    {
        QJsonArray entries;
        for (int i = 0; i < m_titles.size() && i < 32; ++i)
            entries << m_titles.at(i);
        r.insert("items", entries);
        QStringList names;
        for (const auto& item : m_titles)
        {
            const auto row = item.toObject();
            names << tr("%1. %2").arg(row.value("track").toInt()).arg(row.value("title").toString());
            if (names.size() >= 8)
                break;
        }
        message = tr("共 %1 张歌单、%2 首歌。%3")
                      .arg(r.value("lists").toInt())
                      .arg(r.value("count").toInt())
                      .arg(names.join("，"));
        if (m_titles.size() < r.value("count").toInt())
            message += tr(" 正在读取曲目。");
    }
    else if (op == "repeat")
        message = tr("已切换为%1。")
                      .arg(QStringList{tr("列表循环"), tr("单曲循环"), tr("随机播放")}.value(
                          r.value("repeat").toInt()));
    else
    {
        const auto title = r.value("title").toString();
        const bool idle =
            remote && !r.value("playing").toInt() && !r.value("duration").toInt() &&
            (title.isEmpty() || title == QStringLiteral("等待播放") || title == QStringLiteral("QtMusic"));
        if (idle)
            message = tr("灵犀音箱已连接，正在遥控电脑。电脑还没选歌，音箱本地音量 %1。")
                          .arg(r.value("localVolume").toInt());
        else
            message = tr("%1%2《%3》，音量 %4。")
                          .arg(remote ? tr("电脑") : tr("灵犀音箱"),
                               r.value("playing").toInt() ? tr("正在播放") : tr("已暂停"), title)
                          .arg(r.value("volume").toInt());
        if (op == "status")
        {
            const auto source = r.value("source").toString();
            const auto label = source == "tf"      ? tr("TF 卡")
                               : source == "flash" ? tr("板载曲库")
                                                   : tr("内置试听");
            message += tr("%1共 %2 首歌。").arg(label).arg(r.value("count").toInt());
            if (r.value("sleep").toInt() > 0)
                message += tr("定时还剩约 %1 分钟。").arg((r.value("sleep").toInt() + 59) / 60);
        }
    }
    r.remove("id");
    r.remove("lyric");
    r.remove("seq");
    if (r.contains("items"))
    {
        QJsonArray safe;
        for (auto item : r.value("items").toArray())
        {
            auto row = item.toObject();
            row.remove("id");
            row.remove("seq");
            safe << row;
        }
        r.insert("items", safe);
    }
    r.insert("message", message);
    return r;
}

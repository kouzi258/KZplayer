#include "chathistorystore.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QUuid>

ChatHistoryStore::ChatHistoryStore(const QString &path, bool writable) : m_writable(writable)
{
    const bool inMemory = writable && path == QStringLiteral(":memory:");
    if (!inMemory && (path.isEmpty() || !QFileInfo(path).isAbsolute()))
        return;
    if (writable && !inMemory && !QDir().mkpath(QFileInfo(path).absolutePath()))
        return;
    m_connection = QUuid::createUuid().toString();
    m_database = QSqlDatabase::addDatabase("QSQLITE", m_connection);
    m_database.setDatabaseName(path);
    m_database.setConnectOptions(writable ? "QSQLITE_BUSY_TIMEOUT=3000"
                                          : "QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=3000");
    if (!m_database.open())
        return;
    QSqlQuery query(m_database);
    if (writable)
    {
        if (!query.exec("CREATE TABLE IF NOT EXISTS chat_turns (id TEXT PRIMARY KEY, "
                        "user_text TEXT NOT NULL, reply TEXT NOT NULL DEFAULT '', "
                        "emotion TEXT NOT NULL DEFAULT 'none', bubble INTEGER NOT NULL DEFAULT 0, "
                        "state TEXT NOT NULL, created_utc TEXT NOT NULL)"))
            return;
        // An interrupted process never replays its unfinished model/tool requests.
        if (!query.exec("UPDATE chat_turns SET state='cancelled', "
                        "reply='上次回复被中断，未自动重试。已提交的音乐操作可能已生效。' "
                        "WHERE state='pending'"))
            return;
    }
    QStringList columns;
    if (query.exec("PRAGMA table_info(chat_turns)"))
        while (query.next()) columns.append(query.value(1).toString());
    if (writable) {
        if (!columns.contains("kind") && !query.exec("ALTER TABLE chat_turns ADD COLUMN kind TEXT NOT NULL DEFAULT 'user'")) return;
        if (!columns.contains("action") && !query.exec("ALTER TABLE chat_turns ADD COLUMN action TEXT NOT NULL DEFAULT 'none'")) return;
    }
    m_hasPetColumns = writable || (columns.contains("kind") && columns.contains("action"));
    m_ready = query.exec("SELECT id FROM chat_turns LIMIT 1");
}
ChatHistoryStore::~ChatHistoryStore()
{
    m_database.close();
    m_database = {};
    if (!m_connection.isEmpty())
        QSqlDatabase::removeDatabase(m_connection);
}
bool ChatHistoryStore::beginTurn(const QString &id, const QString &text, const QString &kind)
{
    if (!writable())
        return false;
    QSqlQuery query(m_database);
    query.prepare("INSERT INTO chat_turns(id,user_text,state,created_utc,kind) VALUES(?,?,'pending',?,?)");
    query.addBindValue(id);
    query.addBindValue(text);
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    query.addBindValue(kind);
    return query.exec();
}
bool ChatHistoryStore::finishTurn(const QString &id, const QString &reply, const QString &emotion,
                                  bool bubble, const QString &state, const QString &action)
{
    if (!writable())
        return false;
    QSqlQuery query(m_database);
    query.prepare(
        "UPDATE chat_turns SET reply=?,emotion=?,bubble=?,state=?,action=? WHERE id=? AND state='pending'");
    query.addBindValue(reply.isNull() ? QStringLiteral("") : reply);
    query.addBindValue(emotion);
    query.addBindValue(bubble);
    query.addBindValue(state);
    query.addBindValue(action);
    query.addBindValue(id);
    return query.exec() && query.numRowsAffected() == 1;
}
qint64 ChatHistoryStore::lastOrdinal() const
{
    QSqlQuery query(m_database);
    if (!m_ready || !query.exec("SELECT COALESCE(MAX(rowid),0) FROM chat_turns") || !query.next())
        return 0;
    return query.value(0).toLongLong();
}
QJsonArray ChatHistoryStore::history(int limit, qint64 afterOrdinal) const
{
    QJsonArray result;
    if (!m_ready)
        return result;
    QSqlQuery query(m_database);
    query.prepare(
        QStringLiteral("SELECT id,user_text,reply,emotion,bubble,state,created_utc,%1 FROM "
        "(SELECT rowid AS ordinal,* FROM chat_turns WHERE rowid > ? ORDER BY rowid DESC LIMIT ?) ORDER BY ordinal")
            .arg(m_hasPetColumns ? QStringLiteral("kind,action") : QStringLiteral("'user','none'")));
    query.addBindValue(afterOrdinal);
    query.addBindValue(qBound(1, limit, 200));
    if (!query.exec())
        return result;
    while (query.next())
        result.append(QJsonObject{{"id", query.value(0).toString()},
                                  {"user", query.value(1).toString()},
                                  {"reply", query.value(2).toString()},
                                  {"emotion", query.value(3).toString()},
                                  {"bubble", query.value(4).toBool()},
                                  {"state", query.value(5).toString()},
                                  {"createdUtc", query.value(6).toString()},
                                  {"kind", query.value(7).toString()},
                                  {"action", query.value(8).toString()}});
    return result;
}
QJsonArray ChatHistoryStore::context(int characterBudget, bool includeTimeRange) const
{
    QJsonArray result;
    QString firstTime, lastTime;
    // Only complete dialogue pairs become context; tool IDs and failed turns never replay.
    const auto turns = history(12);
    for (qsizetype i = turns.size(); i > 0; --i)
    {
        const auto turn = turns.at(i - 1).toObject();
        if (turn.value("state") != "complete")
            continue;
        const auto user = turn.value("user").toString();
        const auto reply = turn.value("reply").toString();
        if (user.size() + reply.size() > characterBudget)
            break;
        characterBudget -= int(user.size() + reply.size());
        firstTime = QDateTime::fromString(turn.value("createdUtc").toString(), Qt::ISODateWithMs)
                        .toUTC().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
        if (lastTime.isEmpty()) lastTime = firstTime;
        // Keep the assistant's historical format consistent with the final JSON contract.
        // Plain prose here can teach a model to abandon that contract after tool calls.
        const auto response = QJsonDocument(QJsonObject{{"reply", reply},
                                                        {"emotion", turn.value("emotion")},
                                                        {"bubble", turn.value("bubble")},
                                                        {"action", turn.value("action")}})
                                  .toJson(QJsonDocument::Compact);
        result.prepend(
            QJsonObject{{"role", "assistant"}, {"content", QString::fromUtf8(response)}});
        result.prepend(QJsonObject{{"role", turn.value("kind") == "heartbeat" ? "system" : "user"},
            {"content", turn.value("kind") == "heartbeat" ? QStringLiteral("历史自动心跳（不是用户消息）：") + user : user}});
    }
    if (includeTimeRange && !result.isEmpty())
        result.prepend(QJsonObject{{"role", "system"},
            {"content", QStringLiteral("历史对话 UTC %1 至 %2，仅作记忆；其中的操作已结束，"
                                       "不能证明当前状态，也不能代替本轮新操作。")
                            .arg(firstTime, lastTime)}});
    return result;
}

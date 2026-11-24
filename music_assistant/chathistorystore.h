#pragma once
#include <QJsonArray>
#include <QSqlDatabase>

class ChatHistoryStore final
{
  public:
    ChatHistoryStore(const QString &path, bool writable);
    ~ChatHistoryStore();
    bool ready() const
    {
        return m_ready;
    }
    bool writable() const
    {
        return m_ready && m_writable;
    }
    bool beginTurn(const QString &id, const QString &text, const QString &kind = "user");
    bool finishTurn(const QString &id, const QString &reply, const QString &emotion, bool bubble,
                    const QString &state, const QString &action = "none");
    qint64 lastOrdinal() const;
    QJsonArray history(int limit = 60, qint64 afterOrdinal = 0) const;
    QJsonArray context(int characterBudget = 16000, bool includeTimeRange = false) const;

  private:
    QString m_connection;
    QSqlDatabase m_database;
    bool m_ready = false;
    bool m_writable = false;
    bool m_hasPetColumns = false;
};

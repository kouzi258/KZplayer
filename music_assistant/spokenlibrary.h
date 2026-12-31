#pragma once
#include <QDeadlineTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

// Tool references come from receipts. A short-lived numbered choice or
// playlist clarification is scoped to this chat and the current account.
class SpokenLibrary {
public:
    static QJsonArray plan(const QStringList &clauses, int &index);
    QJsonArray choose(QString text) const;
    QString clarification(const QJsonArray &plan);
    void reset();
    bool receive(const QJsonObject &step, const QJsonObject &data, QJsonArray &remaining,
                 QStringList &replies);

private:
    QJsonArray m_choices;
    QString m_pendingName;
    QDeadlineTimer m_expiry;
};

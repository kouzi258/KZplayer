#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace SpokenPlan {
// Only the current turn and the current registered tools can create a plan.
QJsonArray match(const QString &input, const QJsonArray &catalog);
QString unresolvedRequest(const QString &input, const QJsonArray &catalog);
QString receipt(const QString &command, const QJsonObject &data);
}

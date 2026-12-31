#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
QJsonArray musicCommandCatalog(bool includeTools = false, bool includeVideo = false);
QString validateMusicCommand(const QString& command, const QJsonObject& arguments);
QString musicCommandErrorText(const QString& code);

QJsonArray readToolDefinitions(QByteArray readme);
QString validateMusicCommand(const QString& command, const QJsonObject& arguments, const QJsonArray& catalog);

bool validPluginToolSchema(const QJsonObject& schema);
bool validPluginToolRules(const QJsonObject& tool);

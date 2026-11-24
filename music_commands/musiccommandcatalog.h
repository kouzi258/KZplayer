#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
QJsonArray musicCommandCatalog(bool includeTools = false, bool includeVideo = false);
QString validateMusicCommand(const QString& command, const QJsonObject& arguments);
QString musicCommandErrorText(const QString& code);

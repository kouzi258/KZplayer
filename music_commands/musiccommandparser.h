#pragma once
#include "interface/MusicCommandTypes.h"
#include "musiccommandcatalog.h"
bool parseCommandLine(const QString& text, MusicCommandRequest* request, QString* error = nullptr,
                      const QJsonArray& catalog = musicCommandCatalog(true, true));

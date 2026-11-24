#pragma once
#include "interface/MusicCommandTypes.h"
bool parseCommandLine(const QString& text, MusicCommandRequest* request, QString* error = nullptr);

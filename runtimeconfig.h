#ifndef RUNTIMECONFIG_H
#define RUNTIMECONFIG_H

#include "media_cache/mediacacheconfig.h"

#include <QUrl>

#include <QString>

class QSettings;
class QString;

namespace QtMusicRuntime
{
void loadRuntimeConfig();

QUrl webSocketUrl();
QUrl mediaBaseUrl();
QUrl uploadUrl();
QUrl mailboxBaseUrl();
MediaCacheConfig mediaCacheConfig();

bool networkFeaturesEnabled();
bool hasConfiguredNetworkEndpoint();
bool isLoopbackHost(const QString& host);
bool lanFeaturesEnabled();
QString lanManualAddress();
int lanProtocolVersion();
QString lanPreferredQualityProfile();
bool setLanPreferredQualityProfile(const QString& profile);
}

#endif // RUNTIMECONFIG_H

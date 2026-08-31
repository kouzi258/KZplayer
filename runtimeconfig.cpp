#include "runtimeconfig.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QtGlobal>

namespace
{
QString configValue(const QSettings& settings, const QString& key)
{
    return settings.value(key).toString().trimmed();
}

QString configValue(const QSettings& settings, const QString& groupedKey, const QString& plainKey)
{
    const QString groupedValue = configValue(settings, groupedKey);
    if (!groupedValue.isEmpty())
    {
        return groupedValue;
    }

    return configValue(settings, plainKey);
}

void setEnvFromConfig(const QSettings& settings,
                      const QString& envName,
                      const QString& groupedKey,
                      const QString& plainKey)
{
    if (qEnvironmentVariableIsSet(envName.toUtf8().constData()))
    {
        return;
    }

    const QString value = configValue(settings, groupedKey, plainKey);
    if (!value.isEmpty())
    {
        qputenv(envName.toUtf8().constData(), value.toUtf8());
    }
}

QUrl urlFromEnv(const char* envName)
{
    const QString value = qEnvironmentVariable(envName).trimmed();
    return value.isEmpty() ? QUrl() : QUrl(value);
}

bool featureFlagEnabled(const char* envName, bool defaultValue)
{
    if (!qEnvironmentVariableIsSet(envName))
    {
        return defaultValue;
    }

    const QString value = qEnvironmentVariable(envName).trimmed().toLower();
    if (value.isEmpty())
    {
        return defaultValue;
    }

    return value == QStringLiteral("1")
        || value == QStringLiteral("true")
        || value == QStringLiteral("yes")
        || value == QStringLiteral("on");
}

MediaCacheConfig& mutableMediaCacheConfig()
{
    static MediaCacheConfig config =
        MediaCacheConfig::defaults();
    return config;
}

QString& loadedConfigPath()
{
    static QString path;
    return path;
}

QString normalizedLanQuality(const QString& value)
{
    const QString normalized = value.trimmed().toLower();
    return normalized == QStringLiteral("high")
            || normalized == QStringLiteral("data-saver")
        ? normalized
        : QStringLiteral("original");
}
}

namespace QtMusicRuntime
{
void loadRuntimeConfig()
{
    mutableMediaCacheConfig() =
        MediaCacheConfig::defaults();
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString currentDir = QDir::currentPath();
    const QStringList candidates = {
        QDir(currentDir).filePath(QStringLiteral("config.ini")),
        QDir(appDir).filePath(QStringLiteral("config.ini")),
        QDir(appDir).filePath(QStringLiteral("../config.ini"))
    };

    for (const QString& path : candidates)
    {
        if (!QFile::exists(path))
        {
            continue;
        }

        QSettings settings(path, QSettings::IniFormat);
        loadedConfigPath() = path;
        setEnvFromConfig(settings, QStringLiteral("QtMusic_WS_URL"), QStringLiteral("Network/WebSocketUrl"), QStringLiteral("WebSocketUrl"));
        setEnvFromConfig(settings, QStringLiteral("QtMusic_MEDIA_BASE_URL"), QStringLiteral("Network/MediaBaseUrl"), QStringLiteral("MediaBaseUrl"));
        setEnvFromConfig(settings, QStringLiteral("UPLOAD_SERVER_URL"), QStringLiteral("Network/UploadUrl"), QStringLiteral("UploadUrl"));
        setEnvFromConfig(settings, QStringLiteral("MAILBOX_SERVER_URL"), QStringLiteral("Network/MailboxBaseUrl"), QStringLiteral("MailboxBaseUrl"));
        setEnvFromConfig(settings, QStringLiteral("QtMusic_NETWORK_ENABLED"), QStringLiteral("Features/NetworkEnabled"), QStringLiteral("NetworkEnabled"));
        setEnvFromConfig(settings, QStringLiteral("QtMusic_LAN_ENABLED"), QStringLiteral("Lan/Enabled"), QStringLiteral("LanEnabled"));
        setEnvFromConfig(settings, QStringLiteral("QtMusic_LAN_MANUAL_ADDRESS"), QStringLiteral("Lan/ManualAddress"), QStringLiteral("LanManualAddress"));
        setEnvFromConfig(settings, QStringLiteral("QtMusic_LAN_PROTOCOL_VERSION"), QStringLiteral("Lan/ProtocolVersion"), QStringLiteral("LanProtocolVersion"));
        setEnvFromConfig(settings, QStringLiteral("QtMusic_LAN_PREFERRED_QUALITY"), QStringLiteral("Lan/PreferredQualityProfile"), QStringLiteral("LanPreferredQualityProfile"));
        mutableMediaCacheConfig() =
            MediaCacheConfig::fromSettings(settings);
        return;
    }
}

QUrl webSocketUrl()
{
    return urlFromEnv("QtMusic_WS_URL");
}

QUrl mediaBaseUrl()
{
    return urlFromEnv("QtMusic_MEDIA_BASE_URL");
}

QUrl uploadUrl()
{
    const QUrl configured = urlFromEnv("UPLOAD_SERVER_URL");
    if (configured.isValid() && !configured.host().isEmpty())
    {
        return configured;
    }

    QUrl mediaUrl = mediaBaseUrl();
    if (mediaUrl.isValid() && !mediaUrl.host().isEmpty())
    {
        mediaUrl.setPath(QStringLiteral("/upload"));
        mediaUrl.setQuery(QString());
        mediaUrl.setFragment(QString());
        return mediaUrl;
    }

    return {};
}

QUrl mailboxBaseUrl()
{
    const QUrl configured = urlFromEnv("MAILBOX_SERVER_URL");
    if (configured.isValid() && !configured.host().isEmpty())
    {
        return configured;
    }

    QUrl upload = uploadUrl();
    if (upload.isValid() && !upload.host().isEmpty())
    {
        upload.setPath(QString());
        upload.setQuery(QString());
        upload.setFragment(QString());
        return upload;
    }

    QUrl media = mediaBaseUrl();
    if (media.isValid() && !media.host().isEmpty())
    {
        media.setPath(QString());
        media.setQuery(QString());
        media.setFragment(QString());
        return media;
    }

    return {};
}

MediaCacheConfig mediaCacheConfig()
{
    return mutableMediaCacheConfig();
}

bool networkFeaturesEnabled()
{
    return featureFlagEnabled("QtMusic_NETWORK_ENABLED", false) && hasConfiguredNetworkEndpoint();
}

bool hasConfiguredNetworkEndpoint()
{
    const QUrl media = mediaBaseUrl();
    const QUrl ws = webSocketUrl();
    const QUrl upload = uploadUrl();
    return (media.isValid() && !media.host().isEmpty())
        || (ws.isValid() && !ws.host().isEmpty())
        || (upload.isValid() && !upload.host().isEmpty());
}

bool isLoopbackHost(const QString& host)
{
    const QString normalized = host.trimmed().toLower();
    return normalized == QStringLiteral("127.0.0.1")
        || normalized == QStringLiteral("localhost")
        || normalized.startsWith(QStringLiteral("127."));
}

bool lanFeaturesEnabled()
{
    return featureFlagEnabled("QtMusic_LAN_ENABLED", true);
}

QString lanManualAddress()
{
    return qEnvironmentVariable("QtMusic_LAN_MANUAL_ADDRESS").trimmed();
}

int lanProtocolVersion()
{
    bool ok = false;
    const int value = qEnvironmentVariableIntValue(
        "QtMusic_LAN_PROTOCOL_VERSION", &ok);
    return ok ? qMax(1, value) : 1;
}

QString lanPreferredQualityProfile()
{
    return normalizedLanQuality(
        qEnvironmentVariable("QtMusic_LAN_PREFERRED_QUALITY"));
}

bool setLanPreferredQualityProfile(const QString& profile)
{
    const QString normalized = normalizedLanQuality(profile);
    qputenv("QtMusic_LAN_PREFERRED_QUALITY", normalized.toUtf8());
    QString path = loadedConfigPath();
    if (path.isEmpty())
    {
        path = QDir(QCoreApplication::applicationDirPath())
                   .filePath(QStringLiteral("config.ini"));
        loadedConfigPath() = path;
    }
    QSettings settings(path, QSettings::IniFormat);
    settings.setValue(QStringLiteral("Lan/PreferredQualityProfile"),
                      normalized);
    settings.sync();
    return settings.status() == QSettings::NoError;
}
}

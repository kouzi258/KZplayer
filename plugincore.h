#ifndef PLUGINCORE_H
#define PLUGINCORE_H

#include "interface/IBasePlugin.h"
#include "interface/IHostCapabilityProvider.h"
#include "pluginconfigmanager.h"
#include "plugineventbus.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSharedPointer>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QWidget>

class QNetworkAccessManager;
class QSqlQuery;

class BasicLogManager : public QObject, public ILogManager
{
    Q_OBJECT

public:
    explicit BasicLogManager(QObject* parent = nullptr);

    void logDebug(const QString& tag, const QString& message) override;
    void logInfo(const QString& tag, const QString& message) override;
    void logWarning(const QString& tag, const QString& message) override;
    void logError(const QString& tag, const QString& message) override;
    void setLogLevel(LogLevel level) override;
    LogLevel getLogLevel() const override;
    void setLogFilePath(const QString& path) override;
    QString getLogFilePath() const override;
    void clearLogs() override;
    QList<LogEntry> getLogs(int maxCount = 100) const override;
    QStringList getTags() const override;

private:
    void append(LogLevel level, const QString& tag, const QString& message);

private:
    LogLevel m_level;
    QString m_logFilePath;
    QList<LogEntry> m_entries;
};

class BasicHttpClientManager : public QObject, public IHttpClientManager
{
    Q_OBJECT

public:
    explicit BasicHttpClientManager(QObject* parent = nullptr);

    void setServerUrl(const QString& url) override;
    void setServerUrl(const QString& ip, int port) override;
    QString serverUrl() const override;
    void setTimeout(int seconds) override;
    int timeout() const override;
    void setToken(const QString& token) override;
    QString getToken() const override;
    bool isLoggedIn() const override;
    QString lastError() const override;
    int lastStatusCode() const override;
    bool lastResponseSuccess() const override;
    void get(const QString& apiPath, const QJsonObject& params, std::function<void(QJsonObject)> callback) override;
    void post(const QString& apiPath, const QJsonObject& data, std::function<void(QJsonObject)> callback) override;

private:
    QUrl makeUrl(const QString& apiPath, const QJsonObject& params = QJsonObject()) const;

private:
    QNetworkAccessManager* m_network;
    QString m_serverUrl;
    QString m_token;
    QString m_lastError;
    int m_timeoutSeconds;
    int m_lastStatusCode;
    bool m_lastResponseSuccess;
};

class BasicDatabaseManager : public QObject, public IDatabaseManager
{
    Q_OBJECT

public:
    explicit BasicDatabaseManager(QObject* parent = nullptr);

    bool connect(const QString& host, int port, const QString& dbName, const QString& user, const QString& password) override;
    void disconnect() override;
    bool isConnected() override;
    bool reconnect() override;
    bool checkConnection() override;
    bool execute(const QString& sql) override;
    bool execute(const QString& sql, const QVariantMap& params) override;
    bool execute(const QString& sql, const QVariantList& params) override;
    QSharedPointer<QSqlQuery> query(const QString& sql, const QVariantMap& params = QVariantMap()) override;
    QSharedPointer<QSqlQuery> queryList(const QString& sql, const QVariantList& params = QVariantList()) override;
    bool transaction() override;
    bool commit() override;
    bool rollback() override;
    QString lastError() const override;
    QString databaseType() const override;

private:
    QString m_lastError;
};

class BasicThemeManager : public QObject, public IThemeManager
{
    Q_OBJECT

public:
    explicit BasicThemeManager(QObject* parent = nullptr);

    void setEventBus(BasicEventBus* eventBus);
    QString currentTheme() const override;
    void setTheme(const QString& themeName) override;
    QStringList availableThemes() const override;
    ThemeSnapshot currentSnapshot() const override;
    QVariant token(const QString& name, const QVariant& fallback = QVariant()) const override;
    QString loadFile(const QString& relativePath) const override;
    void registerWidget(const QString& ownerId, QWidget* widget) override;

private:
    ThemeSnapshot snapshotForTheme(const QString& themeName) const;
    void markRegisteredWidgets();
    void refreshRegisteredWidgets();

private:
    QString m_currentTheme;
    quint64 m_revision;
    BasicEventBus* m_eventBus = nullptr;
    QHash<QString, QList<QPointer<QWidget>>> m_listeners;
};

class CorePluginAdapter : public QObject,
                          public IBasePlugin,
                          public IHostCapabilityProvider
{
    Q_OBJECT
    Q_INTERFACES(IHostCapabilityProvider)

public:
    explicit CorePluginAdapter(QObject* parent = nullptr);

    QString name() const override;
    QString version() const override;
    QString description() const override;
    QString author() const override;
    void setCore(IBasePlugin* core) override;
    IBasePlugin* core() const override;
    QStringList dependencies() const override;
    IBaseEventBus* eventManager() const override;
    IDatabaseManager* databaseManager() const override;
    ILogManager* logManager() const override;
    IHttpClientManager* httpClientManager() const override;
    IConfigManager* configManager() const override;
    IThemeManager* themeManager() const override;
    IUserSessionService* userSessionService() const override;
    IHostMediaActions* hostMediaActions() const override;
    void setUserSessionService(IUserSessionService* service);
    void setHostMediaActions(IHostMediaActions* actions);
    QObject* hostCapability(const QString& capability) const override;
    void registerHostCapability(const QString& capability,
                                QObject* service);
    void unregisterHostCapability(const QString& capability);
    bool initialize() override;
    bool startPlugin() override;
    bool stopPlugin() override;
    void cleanup() override;

private:
    IBasePlugin* m_core;
    BasicEventBus* m_eventBus;
    BasicDatabaseManager* m_databaseManager;
    BasicLogManager* m_logManager;
    BasicHttpClientManager* m_httpClientManager;
    BasicConfigManager* m_configManager;
    BasicThemeManager* m_themeManager;
    IUserSessionService* m_userSessionService;
    IHostMediaActions* m_hostMediaActions;
    QHash<QString, QPointer<QObject>> m_hostCapabilities;
};

#endif // PLUGINCORE_H

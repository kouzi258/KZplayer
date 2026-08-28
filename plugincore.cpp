#include "plugincore.h"

#include "themehelper.h"
#include "themeruntime.h"
#include "interface/PluginEvents.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStyle>
#include <QUrlQuery>

BasicLogManager::BasicLogManager(QObject* parent)
    : QObject(parent)
    , m_level(LogLevel::DEBUG)
{
}

void BasicLogManager::logDebug(const QString& tag, const QString& message) { append(LogLevel::DEBUG, tag, message); }
void BasicLogManager::logInfo(const QString& tag, const QString& message) { append(LogLevel::INFO, tag, message); }
void BasicLogManager::logWarning(const QString& tag, const QString& message) { append(LogLevel::WARNING, tag, message); }
void BasicLogManager::logError(const QString& tag, const QString& message) { append(LogLevel::ERROR, tag, message); }
void BasicLogManager::setLogLevel(LogLevel level) { m_level = level; }
LogLevel BasicLogManager::getLogLevel() const { return m_level; }
void BasicLogManager::setLogFilePath(const QString& path) { m_logFilePath = path; }
QString BasicLogManager::getLogFilePath() const { return m_logFilePath; }
void BasicLogManager::clearLogs() { m_entries.clear(); }

QList<LogEntry> BasicLogManager::getLogs(int maxCount) const
{
    return m_entries.mid(qMax(0, m_entries.size() - maxCount));
}

QStringList BasicLogManager::getTags() const
{
    QSet<QString> tags;
    for (const LogEntry& entry : m_entries)
    {
        tags.insert(entry.tag);
    }
    QStringList result;
    for (const QString& tag : tags)
    {
        result.append(tag);
    }
    return result;
}

void BasicLogManager::append(LogLevel level, const QString& tag, const QString& message)
{
    if (static_cast<int>(level) < static_cast<int>(m_level))
    {
        return;
    }

    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime().toString(Qt::ISODate);
    entry.level = level;
    entry.tag = tag;
    entry.message = message;
    m_entries.append(entry);

    qInfo() << "[Plugin]" << tag << message;
}

BasicHttpClientManager::BasicHttpClientManager(QObject* parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_timeoutSeconds(15)
    , m_lastStatusCode(0)
    , m_lastResponseSuccess(false)
{
}

void BasicHttpClientManager::setServerUrl(const QString& url) { m_serverUrl = url.trimmed(); }
void BasicHttpClientManager::setServerUrl(const QString& ip, int port) { m_serverUrl = QStringLiteral("http://%1:%2").arg(ip).arg(port); }
QString BasicHttpClientManager::serverUrl() const { return m_serverUrl; }
void BasicHttpClientManager::setTimeout(int seconds) { m_timeoutSeconds = seconds; }
int BasicHttpClientManager::timeout() const { return m_timeoutSeconds; }
void BasicHttpClientManager::setToken(const QString& token) { m_token = token; }
QString BasicHttpClientManager::getToken() const { return m_token; }
bool BasicHttpClientManager::isLoggedIn() const { return !m_token.isEmpty(); }
QString BasicHttpClientManager::lastError() const { return m_lastError; }
int BasicHttpClientManager::lastStatusCode() const { return m_lastStatusCode; }
bool BasicHttpClientManager::lastResponseSuccess() const { return m_lastResponseSuccess; }

void BasicHttpClientManager::get(const QString& apiPath, const QJsonObject& params, std::function<void(QJsonObject)> callback)
{
    QNetworkRequest request(makeUrl(apiPath, params));
    if (!m_token.isEmpty())
    {
        request.setRawHeader("Authorization", QByteArray("Bearer ") + m_token.toUtf8());
    }
    QNetworkReply* reply = m_network->get(request);
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, callback]() {
        m_lastStatusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        m_lastResponseSuccess = reply->error() == QNetworkReply::NoError;
        m_lastError = reply->errorString();
        const QJsonDocument document = QJsonDocument::fromJson(reply->readAll());
        if (callback)
        {
            callback(document.object());
        }
        reply->deleteLater();
    });
}

void BasicHttpClientManager::post(const QString& apiPath, const QJsonObject& data, std::function<void(QJsonObject)> callback)
{
    QNetworkRequest request(makeUrl(apiPath));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    if (!m_token.isEmpty())
    {
        request.setRawHeader("Authorization", QByteArray("Bearer ") + m_token.toUtf8());
    }
    QNetworkReply* reply = m_network->post(request, QJsonDocument(data).toJson(QJsonDocument::Compact));
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, callback]() {
        m_lastStatusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        m_lastResponseSuccess = reply->error() == QNetworkReply::NoError;
        m_lastError = reply->errorString();
        const QJsonDocument document = QJsonDocument::fromJson(reply->readAll());
        if (callback)
        {
            callback(document.object());
        }
        reply->deleteLater();
    });
}

QUrl BasicHttpClientManager::makeUrl(const QString& apiPath, const QJsonObject& params) const
{
    QUrl url(apiPath);
    if (url.isRelative())
    {
        QUrl base(m_serverUrl);
        url = base.resolved(QUrl(apiPath));
    }

    QUrlQuery query(url);
    for (auto it = params.begin(); it != params.end(); ++it)
    {
        query.addQueryItem(it.key(), it.value().toVariant().toString());
    }
    url.setQuery(query);
    return url;
}

BasicDatabaseManager::BasicDatabaseManager(QObject* parent)
    : QObject(parent)
{
}

bool BasicDatabaseManager::connect(const QString& host, int port, const QString& dbName, const QString& user, const QString& password)
{
    Q_UNUSED(host);
    Q_UNUSED(port);
    Q_UNUSED(user);
    Q_UNUSED(password);
    if (!QSqlDatabase::database().isValid())
    {
        m_lastError = QStringLiteral("default database is not available");
        return false;
    }
    QSqlDatabase::database().setDatabaseName(dbName);
    return QSqlDatabase::database().open();
}

void BasicDatabaseManager::disconnect() { QSqlDatabase::database().close(); }
bool BasicDatabaseManager::isConnected() { return QSqlDatabase::database().isOpen(); }
bool BasicDatabaseManager::reconnect() { QSqlDatabase db = QSqlDatabase::database(); db.close(); return db.open(); }
bool BasicDatabaseManager::checkConnection() { return isConnected(); }

bool BasicDatabaseManager::execute(const QString& sql)
{
    QSqlQuery q;
    const bool ok = q.exec(sql);
    if (!ok) m_lastError = q.lastError().text();
    return ok;
}

bool BasicDatabaseManager::execute(const QString& sql, const QVariantMap& params)
{
    QSqlQuery q;
    q.prepare(sql);
    for (auto it = params.begin(); it != params.end(); ++it)
    {
        q.bindValue(":" + it.key(), it.value());
    }
    const bool ok = q.exec();
    if (!ok) m_lastError = q.lastError().text();
    return ok;
}

bool BasicDatabaseManager::execute(const QString& sql, const QVariantList& params)
{
    QSqlQuery q;
    q.prepare(sql);
    for (int i = 0; i < params.size(); ++i)
    {
        q.bindValue(i, params.at(i));
    }
    const bool ok = q.exec();
    if (!ok) m_lastError = q.lastError().text();
    return ok;
}

QSharedPointer<QSqlQuery> BasicDatabaseManager::query(const QString& sql, const QVariantMap& params)
{
    auto q = QSharedPointer<QSqlQuery>::create();
    q->prepare(sql);
    for (auto it = params.begin(); it != params.end(); ++it)
    {
        q->bindValue(":" + it.key(), it.value());
    }
    if (!q->exec()) m_lastError = q->lastError().text();
    return q;
}

QSharedPointer<QSqlQuery> BasicDatabaseManager::queryList(const QString& sql, const QVariantList& params)
{
    auto q = QSharedPointer<QSqlQuery>::create();
    q->prepare(sql);
    for (int i = 0; i < params.size(); ++i)
    {
        q->bindValue(i, params.at(i));
    }
    if (!q->exec()) m_lastError = q->lastError().text();
    return q;
}

bool BasicDatabaseManager::transaction() { return QSqlDatabase::database().transaction(); }
bool BasicDatabaseManager::commit() { return QSqlDatabase::database().commit(); }
bool BasicDatabaseManager::rollback() { return QSqlDatabase::database().rollback(); }
QString BasicDatabaseManager::lastError() const { return m_lastError; }
QString BasicDatabaseManager::databaseType() const { return QSqlDatabase::database().driverName(); }

BasicThemeManager::BasicThemeManager(QObject* parent)
    : QObject(parent)
    , m_currentTheme(QtMusicTheme::loadTheme().id)
    , m_revision(ThemeRuntime::instance().current().revision)
{
}

void BasicThemeManager::setEventBus(BasicEventBus* eventBus)
{
    m_eventBus = eventBus;
}

QString BasicThemeManager::currentTheme() const { return m_currentTheme; }
void BasicThemeManager::setTheme(const QString& themeName)
{
    const QtMusicTheme::ThemeConfig theme = QtMusicTheme::themeById(themeName);
    m_currentTheme = theme.id;
    QtMusicTheme::saveTheme(theme);
    markRegisteredWidgets();
    if (qApp)
    {
        QtMusicTheme::applyTheme(*qApp, theme);
    }
    m_revision = ThemeRuntime::instance().current().revision;
    const ThemeSnapshot snapshot = snapshotForTheme(m_currentTheme);
    refreshRegisteredWidgets();
    if (m_eventBus)
    {
        QVariantMap payload;
        payload.insert(QStringLiteral("themeId"), snapshot.themeId);
        payload.insert(QStringLiteral("displayName"), snapshot.displayName);
        payload.insert(QStringLiteral("apiVersion"), snapshot.apiVersion);
        payload.insert(QStringLiteral("revision"), static_cast<qulonglong>(snapshot.revision));
        payload.insert(QStringLiteral("tokens"), snapshot.tokens);
        m_eventBus->publish(PluginEvents::ThemeChanged, payload);
    }
}

QStringList BasicThemeManager::availableThemes() const { return QtMusicTheme::availableThemeIds(); }

ThemeSnapshot BasicThemeManager::currentSnapshot() const
{
    return snapshotForTheme(m_currentTheme);
}

QVariant BasicThemeManager::token(const QString& name, const QVariant& fallback) const
{
    return currentSnapshot().tokens.value(name, fallback);
}

QString BasicThemeManager::loadFile(const QString& relativePath) const
{
    QFile file(QDir(QCoreApplication::applicationDirPath()).filePath(relativePath));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

void BasicThemeManager::registerWidget(const QString& ownerId, QWidget* widget)
{
    m_listeners[ownerId].append(QPointer<QWidget>(widget));
    if (widget)
    {
        widget->setProperty("themeApiVersion", QtMusicTheme::ThemeApiVersion);
        widget->setProperty("themeId", m_currentTheme);
        ThemeRuntime::instance().registerWidget(widget);
    }
}

ThemeSnapshot BasicThemeManager::snapshotForTheme(const QString& themeName) const
{
    const ThemeSnapshot runtimeSnapshot = ThemeRuntime::instance().current();
    if (runtimeSnapshot.themeId == themeName && runtimeSnapshot.revision > 0)
    {
        return runtimeSnapshot;
    }

    const QtMusicTheme::ThemeConfig theme = QtMusicTheme::themeById(themeName);
    ThemeSnapshot snapshot;
    snapshot.themeId = theme.id;
    snapshot.displayName = theme.displayName;
    snapshot.apiVersion = QtMusicTheme::ThemeApiVersion;
    snapshot.revision = m_revision;
    snapshot.tokens = QtMusicTheme::tokenMap(theme);
    return snapshot;
}

void BasicThemeManager::markRegisteredWidgets()
{
    for (auto it = m_listeners.begin(); it != m_listeners.end(); ++it)
    {
        auto& widgets = it.value();
        for (auto widgetIt = widgets.begin(); widgetIt != widgets.end();)
        {
            QWidget* widget = widgetIt->data();
            if (!widget)
            {
                widgetIt = widgets.erase(widgetIt);
                continue;
            }
            widget->setProperty("themeApiVersion", QtMusicTheme::ThemeApiVersion);
            widget->setProperty("themeId", m_currentTheme);
            ++widgetIt;
        }
    }
}

void BasicThemeManager::refreshRegisteredWidgets()
{
    for (auto it = m_listeners.begin(); it != m_listeners.end(); ++it)
    {
        auto& widgets = it.value();
        for (auto widgetIt = widgets.begin(); widgetIt != widgets.end();)
        {
            QWidget* widget = widgetIt->data();
            if (!widget)
            {
                widgetIt = widgets.erase(widgetIt);
                continue;
            }
            ThemeRuntime::instance().registerWidget(widget);
            widget->update();
            ++widgetIt;
        }
    }
}

CorePluginAdapter::CorePluginAdapter(QObject* parent)
    : QObject(parent)
    , m_core(this)
    , m_eventBus(new BasicEventBus(this))
    , m_databaseManager(new BasicDatabaseManager(this))
    , m_logManager(new BasicLogManager(this))
    , m_httpClientManager(new BasicHttpClientManager(this))
    , m_configManager(new BasicConfigManager(this))
    , m_themeManager(new BasicThemeManager(this))
    , m_userSessionService(nullptr)
    , m_hostMediaActions(nullptr)
{
    m_themeManager->setEventBus(m_eventBus);
}

QString CorePluginAdapter::name() const { return QStringLiteral("QtMusicCore"); }
QString CorePluginAdapter::version() const { return QStringLiteral("0.1.0"); }
QString CorePluginAdapter::description() const { return QStringLiteral("QtMusic plugin host core"); }
QString CorePluginAdapter::author() const { return QStringLiteral("QtMusic"); }
void CorePluginAdapter::setCore(IBasePlugin* core) { m_core = core ? core : this; }
IBasePlugin* CorePluginAdapter::core() const { return m_core; }
QStringList CorePluginAdapter::dependencies() const { return {}; }
IBaseEventBus* CorePluginAdapter::eventManager() const { return m_eventBus; }
IDatabaseManager* CorePluginAdapter::databaseManager() const { return m_databaseManager; }
ILogManager* CorePluginAdapter::logManager() const { return m_logManager; }
IHttpClientManager* CorePluginAdapter::httpClientManager() const { return m_httpClientManager; }
IConfigManager* CorePluginAdapter::configManager() const { return m_configManager; }
IThemeManager* CorePluginAdapter::themeManager() const { return m_themeManager; }
IUserSessionService* CorePluginAdapter::userSessionService() const { return m_userSessionService; }
IHostMediaActions* CorePluginAdapter::hostMediaActions() const { return m_hostMediaActions; }
void CorePluginAdapter::setUserSessionService(IUserSessionService* service) { m_userSessionService = service; }
void CorePluginAdapter::setHostMediaActions(IHostMediaActions* actions) { m_hostMediaActions = actions; }
QObject* CorePluginAdapter::hostCapability(
    const QString& capability) const
{
    return m_hostCapabilities.value(capability.trimmed()).data();
}

void CorePluginAdapter::registerHostCapability(
    const QString& capability,
    QObject* service)
{
    const QString key = capability.trimmed();
    if (key.isEmpty())
    {
        return;
    }
    if (service)
    {
        m_hostCapabilities.insert(key, service);
    }
    else
    {
        m_hostCapabilities.remove(key);
    }
}

void CorePluginAdapter::unregisterHostCapability(
    const QString& capability)
{
    m_hostCapabilities.remove(capability.trimmed());
}
bool CorePluginAdapter::initialize() { return true; }
bool CorePluginAdapter::startPlugin() { return true; }
bool CorePluginAdapter::stopPlugin() { return true; }
void CorePluginAdapter::cleanup() {}

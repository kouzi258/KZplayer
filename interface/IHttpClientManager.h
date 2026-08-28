

#ifndef IHTTPCLIENTMANAGER_H
#define IHTTPCLIENTMANAGER_H

#include <QObject>
#include <QString>
#include <QJsonObject>
#include <QtPlugin>
#include <functional>

class IHttpClientManager
{
public:
    virtual ~IHttpClientManager() = default;

    // ===== 服务器配置 =====

    virtual void setServerUrl(const QString& url) = 0;
    virtual void setServerUrl(const QString& ip, int port) = 0;
    virtual QString serverUrl() const = 0;

    // ===== 超时设置 =====

    virtual void setTimeout(int seconds) = 0;
    virtual int timeout() const = 0;

    // ===== 认证Token =====

    virtual void setToken(const QString& token) = 0;
    virtual QString getToken() const = 0;
    virtual bool isLoggedIn() const = 0;

    // ===== 错误信息 =====

    virtual QString lastError() const = 0;
    virtual int lastStatusCode() const = 0;
    virtual bool lastResponseSuccess() const = 0;

    // ===== 通用请求 =====

    virtual void get(const QString& apiPath, const QJsonObject& params,
                     std::function<void(QJsonObject)> callback) = 0;

    virtual void post(const QString& apiPath, const QJsonObject& data,
                      std::function<void(QJsonObject)> callback) = 0;
};

#define IHTTPCLIENTMANAGER_IID "com.jxs.teacherMgrSys.IHttpClientManager"
Q_DECLARE_INTERFACE(IHttpClientManager, IHTTPCLIENTMANAGER_IID)

#endif

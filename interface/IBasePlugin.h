
#ifndef IBASEPLUGIN_H
#define IBASEPLUGIN_H

#include "IBaseEventBus.h"
#include "IDatabaseManager.h"
#include "IConfigManager.h"
#include "ILogManager.h"
#include "IHttpClientManager.h"
#include "IThemeManager.h"
#include "IUserSessionService.h"
#include "IHostMediaActions.h"
#include <QString>
#include <QStringList>
#include <QtPlugin>
class IBasePlugin
{
public:

    virtual ~IBasePlugin() = default;

    // ===== 插件基本信息 =====


    virtual QString name() const = 0;


    virtual QString version() const = 0;


    virtual QString description() const = 0;

    virtual QString author() const = 0;


    virtual void setCore(IBasePlugin *core) = 0;

    virtual IBasePlugin *core() const = 0;


    virtual QStringList dependencies() const = 0;


    virtual IBaseEventBus *eventManager() const = 0;


    virtual IDatabaseManager *databaseManager() const = 0;

    virtual ILogManager *logManager() const = 0;


    virtual IHttpClientManager *httpClientManager() const = 0;


    virtual IConfigManager *configManager() const = 0;


    virtual IThemeManager *themeManager() const = 0;

    virtual IUserSessionService *userSessionService() const { return nullptr; }

    virtual IHostMediaActions *hostMediaActions() const { return nullptr; }


    virtual bool initialize() = 0;


    virtual bool startPlugin() = 0;


    virtual bool stopPlugin() = 0;


    virtual void cleanup() = 0;
};

// Qt插件元数据接口ID
#define IBASEPLUGIN_IID "com.jxs.teacherMgrSys.IBasePlugin"

Q_DECLARE_INTERFACE(IBasePlugin, IBASEPLUGIN_IID)

#endif // IBASEPLUGIN_H

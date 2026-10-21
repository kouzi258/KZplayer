#ifndef ADMINPLUGIN_H
#define ADMINPLUGIN_H

#include "interface/IBasePlugin.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include "interface/IServerAdministrationService.h"
#include "interface/IMusicTagService.h"

#include <QPointer>

class AdminPage;

class AdminPlugin final : public QObject,
                          public IBasePlugin,
                          public IPluginWidget,
                          public IPluginWidgetPresentation
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "adminplugin.json")
    Q_INTERFACES(IBasePlugin IPluginWidget IPluginWidgetPresentation)

public:
    explicit AdminPlugin(QObject* parent = nullptr);
    ~AdminPlugin() override;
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
    bool initialize() override;
    bool startPlugin() override;
    bool stopPlugin() override;
    void cleanup() override;
    QWidget* widget() const override;
    QString widgetTitle() const override;
    QIcon widgetIcon() const override;
    QString widgetIconStem() const override;

private:
    void render();
    bool canManage() const;

    IBasePlugin* m_core = nullptr;
    QPointer<AdminPage> m_page;
    QPointer<QObject> m_serviceObject;
    QPointer<QObject> m_tagServiceObject;
    QPointer<QObject> m_observationContext;
    IServerAdministrationService* m_service = nullptr;
    IMusicTagService* m_tagService = nullptr;
    bool m_started = false;
    bool m_statusRequested = false;
    bool m_tagsRequested = false;
};

#endif // ADMINPLUGIN_H

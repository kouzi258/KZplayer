#ifndef UPLOADPLUGIN_H
#define UPLOADPLUGIN_H

#include "interface/IBasePlugin.h"
#include "interface/IAccountSessionService.h"
#include "interface/IMusicUploadService.h"
#include "interface/IMusicTagService.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"

#include <QPointer>
#include <QSet>

class UploadModulePage;

class UploadPlugin final : public QObject,
                           public IBasePlugin,
                           public IPluginWidget,
                           public IPluginWidgetPresentation
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "uploadplugin.json")
    Q_INTERFACES(IBasePlugin IPluginWidget IPluginWidgetPresentation)

public:
    explicit UploadPlugin(QObject* parent = nullptr);
    ~UploadPlugin() override;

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
    void requestClose();

    IBasePlugin* m_core = nullptr;
    QPointer<UploadModulePage> m_page;
    QPointer<QObject> m_serviceObject;
    QPointer<QObject> m_tagServiceObject;
    QPointer<QObject> m_accountObject;
    QPointer<QObject> m_observationContext;
    IMusicUploadService* m_service = nullptr;
    IMusicTagService* m_tagService = nullptr;
    IAccountSessionService* m_account = nullptr;
    bool m_hasAccountCapability = false;
    QSet<QString> m_notifiedUploadIds;
    bool m_started = false;
};

#endif // UPLOADPLUGIN_H

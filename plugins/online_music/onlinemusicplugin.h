#ifndef ONLINEMUSICPLUGIN_H
#define ONLINEMUSICPLUGIN_H

#include "interface/IBasePlugin.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include "interface/ILanLibraryService.h"

#include <QPointer>
#include <QVariantMap>

class OnlineMusicPage;

class OnlineMusicPlugin final
    : public QObject,
      public IBasePlugin,
      public IPluginWidget,
      public IPluginWidgetPresentation
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "onlinemusicplugin.json")
    Q_INTERFACES(IBasePlugin IPluginWidget IPluginWidgetPresentation)

public:
    explicit OnlineMusicPlugin(QObject* parent = nullptr);
    ~OnlineMusicPlugin() override;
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
    bool initialize() override;
    bool startPlugin() override;
    bool stopPlugin() override;
    void cleanup() override;
    QWidget* widget() const override;
    QString widgetTitle() const override;
    QIcon widgetIcon() const override;
    QString widgetIconStem() const override;

public slots:
    void onSearchRequested(const QString& eventType, const QVariantMap& data);

private:
    void refreshFromHost(const LanLibrarySnapshot& snapshot);
    void applySearch(const QString& keyword);
    void publishSearchAccepted();
    void reportActionError(const QString& error);

    IBasePlugin* m_core = nullptr;
    QPointer<OnlineMusicPage> m_page;
    QPointer<QObject> m_serviceObject;
    ILanLibraryService* m_service = nullptr;
    QMetaObject::Connection m_observation;
    LanLibrarySnapshot m_snapshot;
    bool m_started = false;
};

#endif

#ifndef LANLIBRARYPLUGIN_H
#define LANLIBRARYPLUGIN_H

#include "interface/IBasePlugin.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include "interface/IPluginLifecycleParticipant.h"

#include <QObject>
#include <QPointer>

#ifndef QTMUSIC_LAN_PLUGIN_METADATA_FILE
#define QTMUSIC_LAN_PLUGIN_METADATA_FILE "lanlibraryplugin.json"
#endif

class ILanLibraryService;
class IAccountSessionService;
class LanLibraryPage;

class LanLibraryPlugin final
    : public QObject,
      public IBasePlugin,
      public IPluginWidget,
      public IPluginWidgetPresentation,
      public IPluginLifecycleParticipant
{
    Q_OBJECT
    Q_PLUGIN_METADATA(
        IID IBASEPLUGIN_IID
        FILE QTMUSIC_LAN_PLUGIN_METADATA_FILE)
    Q_INTERFACES(
        IBasePlugin
        IPluginWidget
        IPluginWidgetPresentation
        IPluginLifecycleParticipant)

public:
    explicit LanLibraryPlugin(QObject* parent = nullptr);
    ~LanLibraryPlugin() override;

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
    IHostMediaActions* hostMediaActions() const override;
    bool initialize() override;
    bool startPlugin() override;
    bool stopPlugin() override;
    void cleanup() override;
    bool canHotReload() const override;
    bool beginQuiesce(const QDeadlineTimer& deadline) override;
    int pendingOperationCount() const override;
    void cancelPendingOperations() override;
    bool resumeAfterRollback() override;

    QWidget* widget() const override;
    QString widgetTitle() const override;
    QIcon widgetIcon() const override;
    QString widgetIconStem() const override;

private:
    IBasePlugin* m_core = nullptr;
    ILanLibraryService* m_service = nullptr;
    QPointer<LanLibraryPage> m_page;
    QPointer<QObject> m_serviceObject;
    QPointer<QObject> m_accountObject;
    IAccountSessionService* m_account = nullptr;
    bool m_acceptingRequests = false;
    bool m_quiescing = false;
};

#endif // LANLIBRARYPLUGIN_H

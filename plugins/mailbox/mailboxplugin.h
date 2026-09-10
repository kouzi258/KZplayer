#ifndef MAILBOXPLUGIN_H
#define MAILBOXPLUGIN_H

#include "interface/IBasePlugin.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include "interface/IUserDataSyncService.h"

#include <QObject>
#include <QPointer>

class MailboxModulePage;

class MailboxPlugin final : public QObject,
                            public IBasePlugin,
                            public IPluginWidget,
                            public IPluginWidgetPresentation
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "mailboxplugin.json")
    Q_INTERFACES(IBasePlugin IPluginWidget IPluginWidgetPresentation)

public:
    explicit MailboxPlugin(QObject* parent = nullptr);
    ~MailboxPlugin() override;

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

private:
    IBasePlugin* m_core = nullptr;
    QPointer<MailboxModulePage> m_page;
    QPointer<QObject> m_serviceObject;
    IUserDataSyncService* m_service = nullptr;
    bool m_started = false;
};

#endif // MAILBOXPLUGIN_H

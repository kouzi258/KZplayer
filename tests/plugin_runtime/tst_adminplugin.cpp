#include "plugins/admin/adminplugin.h"
#include "plugins/admin/adminpage.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"

#include <QPointer>
#include <QTest>

class FakeAdministration final
    : public QObject,
      public IServerAdministrationService
{
    Q_OBJECT
    Q_INTERFACES(IServerAdministrationService)
public:
    ServerAdministrationSnapshot value;
    int statusRequests = 0;
    ServerAdministrationSnapshot snapshot() const override { return value; }
    void loadBootstrapStatus(const QString&) override { ++statusRequests; }
    void initializeOwner(const QString&, const QString&, const QString&, const QString&) override {}
    void loadUsers() override {}
    void loadDevices() override {}
    void revokeDevice(const QString&) override {}
    void setAdministrator(const QString&, bool) override {}
    void createInvitation() override {}
    void sendInboxMessage(const AdminInboxDraft&) override {}
    void observe(QObject* context, std::function<void()> observer) override
    { observers.append({context, std::move(observer)}); }
    void publish()
    {
        for (const auto& observer : observers)
            if (observer.first) observer.second();
    }
private:
    QList<QPair<QPointer<QObject>, std::function<void()>>> observers;
};

class AdminHost final : public IBasePlugin, public IHostCapabilityProvider
{
public:
    QObject* service = nullptr;
    QObject* hostCapability(const QString& capability) const override
    { return capability == PluginCapabilities::ServerAdministration ? service : nullptr; }
    QString name() const override { return {}; }
    QString version() const override { return {}; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override { return nullptr; }
    IBaseEventBus* eventManager() const override { return nullptr; }
    IDatabaseManager* databaseManager() const override { return nullptr; }
    ILogManager* logManager() const override { return nullptr; }
    IHttpClientManager* httpClientManager() const override { return nullptr; }
    IConfigManager* configManager() const override { return nullptr; }
    IThemeManager* themeManager() const override { return nullptr; }
    bool initialize() override { return true; }
    bool startPlugin() override { return true; }
    bool stopPlugin() override { return true; }
    void cleanup() override {}
};

class AdminPluginTest final : public QObject
{
    Q_OBJECT
private slots:
    void hidesManagementUntilOwnerSession()
    {
        FakeAdministration service;
        service.value.statusKnown = true;
        service.value.initialized = true;
        AdminHost host;
        host.service = &service;
        AdminPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<AdminPage*>(plugin.widget());
        QVERIFY(page);
        QVERIFY(!page->managementControlsVisible());

        service.value.authorized = true;
        service.publish();
        QVERIFY(page->managementControlsVisible());

        QVERIFY(plugin.stopPlugin());
        service.value.authorized = false;
        service.publish();
        QVERIFY(page->managementControlsVisible());
        plugin.cleanup();
        QVERIFY(!plugin.widget());
    }
};

QTEST_MAIN(AdminPluginTest)
#include "tst_adminplugin.moc"

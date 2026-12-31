#include "plugins/admin/adminplugin.h"
#include "plugins/admin/adminpage.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "interface/IMusicTagService.h"

#include <QPointer>
#include <QGroupBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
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
    int userRequests = 0;
    int uploadRequests = 0;
    QString previewedUploadId;
    QString approvedUploadId;
    QString approvedOperationId;
    QString rejectedUploadId;
    QString rejectedOperationId;
    QString rejectedReason;
    QString createdUsername;
    QString createdDisplayName;
    QString createdPassword;
    ServerAdministrationSnapshot snapshot() const override { return value; }
    void loadBootstrapStatus(const QString&) override { ++statusRequests; }
    void initializeOwner(const QString&, const QString&, const QString&, const QString&) override {}
    void createUser(const QString& username, const QString& displayName, const QString& password) override
    { createdUsername = username; createdDisplayName = displayName; createdPassword = password; }
    void loadUsers() override { ++userRequests; }
    void loadDevices() override {}
    void revokeDevice(const QString&) override {}
    void setAdministrator(const QString&, bool) override {}
    void createInvitation() override {}
    void sendInboxMessage(const AdminInboxDraft&) override {}
    void loadPendingUploads() override { ++uploadRequests; }
    void previewUpload(const QString& uploadId) override
    { previewedUploadId = uploadId; }
    void approveUpload(const QString& uploadId, const QString& operationId) override
    { approvedUploadId = uploadId; approvedOperationId = operationId; }
    void rejectUpload(const QString& uploadId, const QString& operationId,
                      const QString& reason) override
    { rejectedUploadId = uploadId; rejectedOperationId = operationId; rejectedReason = reason; }
    void retryUpload(const QString&, const QString&, const QString&) override {}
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
    QObject* tagService = nullptr;
    QObject* hostCapability(const QString& capability) const override
    {
        if (capability == PluginCapabilities::ServerAdministration) return service;
        if (capability == PluginCapabilities::MusicTags) return tagService;
        return nullptr;
    }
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

class FakeAdminTagService final : public QObject, public IMusicTagService
{
    Q_OBJECT
    Q_INTERFACES(IMusicTagService)
public:
    MusicTagServiceSnapshot value;
    MusicTagServiceSnapshot snapshot() const override { return value; }
    void searchCanonical(const QString&) override {}
    void loadUploadProposals(const QString&) override {}
    void submitUploadProposal(const QString&, const QString&, const QString&,
                              MusicTagProminence) override {}
    void loadPendingProposals() override {}
    void reviewProposal(const QString&, const MusicTagReviewDecision&) override {}
    void observe(QObject*, std::function<void()>) override {}
};

class AdminPluginTest final : public QObject
{
    Q_OBJECT
private slots:
    void reviewFollowsIdentityAndStopsWhenSelectionIsLost()
    {
        AdminPage page;
        ServerAdministrationSnapshot snapshot;
        snapshot.authorized = true;
        snapshot.serverId = "local";
        snapshot.capabilities = {"upload-review","devices","device-revoke"};
        snapshot.uploads = {{"a","editor","first.flac",10,{},"pending_review",{}},
                            {"b","editor","second.flac",20,{},"pending_review",{}}};
        snapshot.devices = {{"d1","first",{},false},{"d2","second",{},true}};
        page.render(snapshot);
        auto* uploads = page.findChild<QTableWidget*>("adminUploadTable");
        auto* approve = page.findChild<QPushButton*>("adminUploadApproveButton");
        QVERIFY(uploads && approve);
        uploads->setCurrentCell(1,1);
        snapshot.uploads.move(1,0);
        page.render(snapshot);
        QCOMPARE(uploads->currentRow(),0);
        QVERIFY(approve->isEnabled());
        snapshot.uploads.removeFirst();
        page.render(snapshot);
        QVERIFY(!approve->isEnabled());
        QVERIFY(!page.requestRejectForCurrent("superseded"));
        auto* devices = page.findChild<QTableWidget*>("adminDeviceTable");
        auto* revoke = page.findChild<QPushButton*>("adminRevokeDevice");
        QVERIFY(devices && revoke);
        QCOMPARE(devices->editTriggers(),QAbstractItemView::NoEditTriggers);
        devices->setCurrentCell(1,0);
        QVERIFY(!revoke->isEnabled());
        devices->setCurrentCell(0,0);
        QVERIFY(revoke->isEnabled());
        devices->clearSelection();
        QVERIFY(!revoke->isEnabled());
        uploads->setCurrentCell(0,0);
        snapshot.serverId = "different";
        page.render(snapshot);
        QVERIFY(!approve->isEnabled());
    }

    void administratorCanCreateUserWithoutBootstrapState()
    {
        FakeAdministration service;
        FakeAdminTagService tags;
        service.value.authorized = true;
        service.value.capabilities = {QStringLiteral("users"), QStringLiteral("user-create")};
        AdminHost host;
        host.service = &service;
        host.tagService = &tags;
        AdminPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<AdminPage*>(plugin.widget());
        QVERIFY(page->managementControlsVisible());
        auto* username = page->findChild<QLineEdit*>(QStringLiteral("adminNewUsername"));
        auto* password = page->findChild<QLineEdit*>(QStringLiteral("adminNewPassword"));
        auto* submit = page->findChild<QPushButton*>(QStringLiteral("adminCreateUserButton"));
        QVERIFY(username && password && submit);
        QVERIFY(!submit->isEnabled());
        username->setText(QStringLiteral(" new-user "));
        password->setText(QStringLiteral("short"));
        QVERIFY(!submit->isEnabled());
        password->setText(QStringLiteral("long-password"));
        QVERIFY(submit->isEnabled());
        service.value.busy = true;
        service.publish();
        QVERIFY(!submit->isEnabled());
        service.value.busy = false;
        service.publish();
        submit->click();
        QCOMPARE(service.createdUsername, QStringLiteral("new-user"));
        QCOMPARE(service.createdPassword, QStringLiteral("long-password"));
        QVERIFY(password->text().isEmpty());
        QVERIFY(!submit->isEnabled());
        service.value.authorized = false;
        service.publish();
        QVERIFY(!page->managementControlsVisible());
        QVERIFY(username->text().isEmpty());
    }

    void ordinaryUserDoesNotRequestOrExposeAdministration()
    {
        FakeAdministration service;
        FakeAdminTagService tags;
        service.value.serverId = QStringLiteral("server-a");
        service.value.statusKnown = true;
        service.value.initialized = true;
        AdminHost host;
        host.service = &service;
        host.tagService = &tags;
        AdminPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        QCOMPARE(service.statusRequests, 0);
        auto* page = qobject_cast<AdminPage*>(plugin.widget());
        QVERIFY(page);
        QVERIFY(!page->managementControlsVisible());
        page->usersRequested();
        QCOMPARE(service.userRequests, 0);
        for (auto* group : page->findChildren<QGroupBox*>())
            QVERIFY(!group->title().contains(QStringLiteral("创建唯一管理员")));
    }

    void hidesManagementUntilOwnerSession()
    {
        FakeAdministration service;
        FakeAdminTagService tagService;
        service.value.statusKnown = true;
        service.value.initialized = true;
        AdminHost host;
        host.service = &service;
        host.tagService = &tagService;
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
        service.value.serverId = "first";
        service.publish();
        service.publish();
        QCOMPARE(service.statusRequests,1);
        service.value.serverId = "other";
        service.publish();
        QCOMPARE(service.statusRequests,2);

        QVERIFY(plugin.stopPlugin());
        service.value.authorized = false;
        service.publish();
        QVERIFY(!page->managementControlsVisible());
        plugin.cleanup();
        QVERIFY(!plugin.widget());
    }

    void exposesUploadReviewOnlyForAuthorizedCapability()
    {
        FakeAdministration service;
        FakeAdminTagService tagService;
        service.value.statusKnown = true;
        service.value.initialized = true;
        service.value.uploads.append({QStringLiteral("upl-1"),
                                      QStringLiteral("alice"),
                                      QStringLiteral("Alice - Blue.mp3"),
                                      4096,
                                      QStringLiteral("2026-09-09T10:00:00Z"),
                                      QStringLiteral("pending_review"), {}});
        AdminHost host;
        host.service = &service;
        host.tagService = &tagService;
        AdminPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<AdminPage*>(plugin.widget());
        QVERIFY(page);
        QVERIFY(!page->reviewControlsVisible());

        service.value.authorized = true;
        service.publish();
        QVERIFY(!page->reviewControlsVisible());
        service.value.capabilities.append(QStringLiteral("upload-review"));
        service.publish();
        QVERIFY(page->reviewControlsVisible());

        auto* table = page->findChild<QTableWidget*>(QStringLiteral("adminUploadTable"));
        auto* preview = page->findChild<QPushButton*>(QStringLiteral("adminUploadPreviewButton"));
        auto* approve = page->findChild<QPushButton*>(QStringLiteral("adminUploadApproveButton"));
        QVERIFY(table);
        QVERIFY(preview);
        QVERIFY(approve);
        table->setCurrentCell(0, 0);
        preview->click();
        approve->click();
        QCOMPARE(service.previewedUploadId, QStringLiteral("upl-1"));
        QCOMPARE(service.approvedUploadId, QStringLiteral("upl-1"));
        QVERIFY(!service.approvedOperationId.isEmpty());

        QVERIFY(page->requestRejectForCurrent(QStringLiteral("metadata mismatch")));
        QCOMPARE(service.rejectedUploadId, QStringLiteral("upl-1"));
        QCOMPARE(service.rejectedReason, QStringLiteral("metadata mismatch"));
        QVERIFY(!service.rejectedOperationId.isEmpty());
        QVERIFY(service.rejectedOperationId != service.approvedOperationId);
    }
};

QTEST_MAIN(AdminPluginTest)
#include "tst_adminplugin.moc"

#include "plugins/upload/uploadmodulepage.h"
#include "plugins/upload/uploadplugin.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/IMusicUploadService.h"
#include "interface/IMusicTagService.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"

#include <QComboBox>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTest>

class FakeMusicUploadService final : public QObject,
                                     public IMusicUploadService
{
    Q_OBJECT
    Q_INTERFACES(IMusicUploadService)

public:
    MusicUploadPolicy uploadPolicy;
    QList<MusicUploadSnapshot> snapshots;
    QStringList enqueuedPaths;
    QStringList canceledTaskIds;

    MusicUploadPolicy policy() const override { return uploadPolicy; }
    QString enqueue(const QString& localPath) override
    {
        enqueuedPaths.append(localPath);
        return QStringLiteral("task-created");
    }
    void cancel(const QString& taskId) override
    {
        canceledTaskIds.append(taskId);
    }
    QList<MusicUploadSnapshot> tasks() const override { return snapshots; }
    void observe(QObject* context, std::function<void()> observer) override
    {
        observers.append({context, std::move(observer)});
    }
    void publish()
    {
        for (const auto& observer : observers)
        {
            if (observer.first)
            {
                observer.second();
            }
        }
    }

private:
    QList<QPair<QPointer<QObject>, std::function<void()>>> observers;
};

class UploadEventBus final : public IBaseEventBus
{
public:
    QString event;
    QVariantMap payload;
    bool publish(const QString& type, const QVariantMap& data = {}) override
    { event = type; payload = data; return true; }
    bool publish(const QString& type, const QVariantMap& data, PublishMode) override
    { return publish(type, data); }
    void subscribe(const QString&, const Subscription&) override {}
    void unsubscribe(const QString&, QObject*) override {}
    void unsubscribe(const QString&, const Subscription&) override {}
    void unsubscribeAll(QObject*) override {}
    int subscriberCount(const QString&) const override { return 0; }
};

class UploadAccountService final : public QObject, public IAccountSessionService
{
    Q_OBJECT
    Q_INTERFACES(IAccountSessionService)
public:
    AccountSessionSnapshot value;
    QList<QPair<QPointer<QObject>, std::function<void()>>> observers;
    AccountSessionSnapshot snapshot() const override { return value; }
    void login(const QString&, const QString&, const QString&, bool) override {}
    void logout() override {}
    void observe(QObject* context, std::function<void()> observer) override
    { observers.append({context, std::move(observer)}); }
    void publish()
    { for (const auto& observer : observers) if (observer.first) observer.second(); }
};

class UploadHost final : public IBasePlugin,
                         public IHostCapabilityProvider
{
public:
    QObject* service = nullptr;
    QObject* tagService = nullptr;
    QObject* accountService = nullptr;
    UploadEventBus bus;

    QObject* hostCapability(const QString& capability) const override
    {
        if (capability == PluginCapabilities::MusicUpload) return service;
        if (capability == PluginCapabilities::MusicTags) return tagService;
        if (capability == PluginCapabilities::AccountSession) return accountService;
        return nullptr;
    }
    QString name() const override { return {}; }
    QString version() const override { return {}; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override { return nullptr; }
    IBaseEventBus* eventManager() const override { return const_cast<UploadEventBus*>(&bus); }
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

class FakeUploadTagService final : public QObject, public IMusicTagService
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

class UploadPluginTest final : public QObject
{
    Q_OBJECT

private slots:
    void exposesUploadInOnlineNavigationByDefault()
    {
        QFile file(QFINDTESTDATA("../../plugins/upload/uploadplugin.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto metadata = QJsonDocument::fromJson(file.readAll()).object();
        QCOMPARE(metadata.value(QStringLiteral("defaultEnabled")).toBool(), true);
        QCOMPARE(metadata.value(QStringLiteral("navigationPlacement")).toString(),
                 QStringLiteral("online_music"));
        QCOMPARE(metadata.value(QStringLiteral("requiresSession")).toBool(), false);
    }

    void accountPromptRoutesToLoginAndUpdatesUploadAvailability()
    {
        FakeMusicUploadService service;
        FakeUploadTagService tags;
        UploadAccountService account;
        UploadHost host;
        host.service = &service;
        host.tagService = &tags;
        host.accountService = &account;
        UploadPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<UploadModulePage*>(plugin.widget());
        page->show();
        auto* login = page->findChild<QPushButton*>(QStringLiteral("uploadLoginButton"));
        auto* submit = page->findChild<QPushButton*>(QStringLiteral("uploadSubmitButton"));
        QVERIFY(login->isVisible());
        QVERIFY(!submit->isEnabled());
        login->click();
        QCOMPARE(host.bus.event, PluginEvents::PluginWidgetOpenRequested);
        QCOMPARE(host.bus.payload.value(QStringLiteral("capability")).toString(),
                 PluginCapabilities::OnlineMusicSource);

        page->setSelectedFile(QStringLiteral("C:/Music/track.mp3"));
        QVERIFY(!submit->isEnabled());
        account.value.userId = QStringLiteral("account-a");
        account.value.displayName = QStringLiteral("Alice");
        account.value.state = AccountSessionState::SignedIn;
        account.publish();
        QVERIFY(submit->isEnabled());
        QVERIFY(login->isHidden());
        account.value.state = AccountSessionState::Refreshing;
        account.publish();
        QVERIFY(!submit->isEnabled());
        QString error;
        QVERIFY(!page->submitSelectedFile(&error));
        QVERIFY(service.enqueuedPaths.isEmpty());
        QVERIFY(!error.isEmpty());

        plugin.cleanup();
        account.publish();
        QVERIFY(plugin.startPlugin());
        service.publish();
        QVERIFY(plugin.widget());
    }

    void keepsFormsAndActionsAccessible_data()
    {
        QTest::addColumn<QSize>("pageSize");
        QTest::newRow("compact") << QSize(420, 360);
        QTest::newRow("desktop") << QSize(960, 600);
    }

    void keepsFormsAndActionsAccessible()
    {
        QFETCH(QSize, pageSize);
        UploadModulePage page;
        const QString path = QStringLiteral("C:/Music/")
            + QString(120, QLatin1Char('a')) + QStringLiteral("/track.mp3");
        page.setSelectedFile(path);
        MusicUploadSnapshot upload;
        upload.taskId = QStringLiteral("task-1");
        upload.uploadId = QStringLiteral("upload-1");
        upload.localPath = path;
        upload.state = QStringLiteral("pending_review");
        page.renderTasks({upload});
        MusicTagServiceSnapshot tags;
        MusicTagDefinition tag;
        tag.title = QString(200, QLatin1Char('x'));
        tags.canonicalTags.append(tag);
        page.renderTags(tags);
        page.resize(pageSize);
        page.show();
        QCoreApplication::processEvents();
        QCOMPARE(page.size(), pageSize);
        auto* scroll = page.findChild<QScrollArea*>(QStringLiteral("uploadPageScroll"));
        QVERIFY(scroll);
        QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
        QVERIFY(scroll->verticalScrollBar()->maximum() > 0);

        QList<QWidget*> controls;
        const QStringList names{QStringLiteral("uploadTagTarget"),
            QStringLiteral("uploadTagSearch"), QStringLiteral("uploadTagSearchButton"),
            QStringLiteral("uploadTagMatches"), QStringLiteral("uploadTagProposalTitle"),
            QStringLiteral("uploadTagProminence"), QStringLiteral("uploadTagSubmitButton")};
        for (const QString& name : names)
        {
            auto* control = page.findChild<QWidget*>(name);
            QVERIFY2(control, qPrintable(name));
            QVERIFY2(control->isVisible(), qPrintable(name));
            QVERIFY2(control->height() >= control->minimumSizeHint().height(), qPrintable(name));
            const QRect bounds(control->mapTo(scroll->widget(), QPoint()), control->size());
            QVERIFY2(scroll->widget()->rect().contains(bounds), qPrintable(name));
            for (auto* other : controls)
            {
                const QRect otherBounds(other->mapTo(scroll->widget(), QPoint()), other->size());
                QVERIFY2(!bounds.intersects(otherBounds), qPrintable(name));
            }
            controls.append(control);
        }
        auto* submitTag = page.findChild<QPushButton*>(QStringLiteral("uploadTagSubmitButton"));
        scroll->ensureWidgetVisible(submitTag);
        QCoreApplication::processEvents();
        const QRect visibleButton(submitTag->mapTo(scroll->viewport(), QPoint()), submitTag->size());
        QVERIFY(scroll->viewport()->rect().contains(visibleButton));
    }

    void routesUploadProgressAndCancellationThroughHostCapability()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("track.mp3"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("0123456789"), 10);
        file.close();

        FakeMusicUploadService service;
        FakeUploadTagService tagService;
        service.uploadPolicy.maxFileBytes = 1024;
        UploadHost host;
        host.service = &service;
        host.tagService = &tagService;

        UploadPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<UploadModulePage*>(plugin.widget());
        QVERIFY(page);

        page->setSelectedFile(path);
        auto* submit = page->findChild<QPushButton*>(
            QStringLiteral("uploadSubmitButton"));
        QVERIFY(submit);
        submit->click();
        QCOMPARE(service.enqueuedPaths, QStringList{path});

        service.snapshots = {{QStringLiteral("task-1"), path, 5, 10, {},
                              QStringLiteral("uploading"), {}, {}}};
        service.publish();
        QCOMPARE(page->taskProgress(QStringLiteral("task-1")), 50);
        QCOMPARE(page->taskState(QStringLiteral("task-1")),
                 QStringLiteral("uploading"));

        page->cancelTask(QStringLiteral("task-1"));
        QCOMPARE(service.canceledTaskIds,
                 QStringList{QStringLiteral("task-1")});
    }

    void pickerAndValidationUseTheSameHostFormats()
    {
        MusicUploadPolicy policy;
        policy.acceptedExtensions = { " OpUs ", ".opus", ".FLAC", "" };
        QCOMPARE(policy.nameFilters(), QStringList({"*.opus", "*.flac"}));
        QTemporaryDir directory;
        QFile source(directory.filePath("song.OpUs"));
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write("test"), 4);
        source.close();
        FakeMusicUploadService service;
        FakeUploadTagService tags;
        UploadHost host;
        service.uploadPolicy = policy;
        host.service = &service;
        host.tagService = &tags;
        UploadPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<UploadModulePage*>(plugin.widget());
        QVERIFY(page);
        page->setSelectedFile(source.fileName());
        QVERIFY(page->submitSelectedFile());
        QCOMPARE(service.enqueuedPaths.size(), 1);
        policy.acceptedExtensions.clear();
        page->setPolicy(policy);
        page->setSelectedFile(source.fileName());
        QVERIFY(!page->submitSelectedFile());
        QCOMPARE(service.enqueuedPaths.size(), 1);
    }

    void rejectsFilesLargerThanHostPolicyBeforeEnqueue()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("large.mp3"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("1234"), 4);
        file.close();

        FakeMusicUploadService service;
        FakeUploadTagService tagService;
        service.uploadPolicy.maxFileBytes = 3;
        UploadHost host;
        host.service = &service;
        host.tagService = &tagService;
        UploadPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<UploadModulePage*>(plugin.widget());
        QVERIFY(page);

        page->setSelectedFile(path);
        QString validationError;
        QVERIFY(!page->submitSelectedFile(&validationError));
        QVERIFY(!validationError.isEmpty());
        QVERIFY(service.enqueuedPaths.isEmpty());
    }
};

QTEST_MAIN(UploadPluginTest)
#include "tst_uploadplugin.moc"

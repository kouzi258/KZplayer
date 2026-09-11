#include "plugins/upload/uploadmodulepage.h"
#include "plugins/upload/uploadplugin.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/IMusicUploadService.h"
#include "interface/IMusicTagService.h"
#include "interface/PluginCapabilities.h"

#include <QFile>
#include <QPointer>
#include <QPushButton>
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

class UploadHost final : public IBasePlugin,
                         public IHostCapabilityProvider
{
public:
    QObject* service = nullptr;
    QObject* tagService = nullptr;

    QObject* hostCapability(const QString& capability) const override
    {
        if (capability == PluginCapabilities::MusicUpload) return service;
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

#include "plugins/mailbox/mailboxmodulepage.h"
#include "plugins/mailbox/mailboxplugin.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"

#include <QPointer>
#include <QPushButton>
#include <QTest>

class FakeUserDataSync final : public QObject,
                               public IUserDataSyncService
{
    Q_OBJECT
    Q_INTERFACES(IUserDataSyncService)

public:
    UserDataSyncSnapshot value;
    QList<SyncedInboxMessage> messages;
    int synchronizeCalls = 0;
    QString markedMessageId;
    QString archivedMessageId;

    UserDataSyncSnapshot snapshot() const override { return value; }
    void synchronize() override { ++synchronizeCalls; }
    bool setFavorite(const HostMediaTrack&, bool, QString*) override { return true; }
    bool keepFavoriteOnDevice(const QString&, QString*) override { return true; }
    bool hideFavoriteOnDevice(const QString&, QString*) override { return true; }
    QList<SyncedInboxMessage> inbox() const override { return messages; }
    int unreadInboxCount() const override { return value.unreadInboxCount; }
    bool markInboxRead(const QString& messageId, QString*) override
    {
        markedMessageId = messageId;
        return true;
    }
    bool archiveInboxMessage(const QString& messageId, QString*) override
    {
        archivedMessageId = messageId;
        return true;
    }
    void observe(QObject* context, std::function<void()> observer) override
    {
        observers.append({context, std::move(observer)});
    }
    void publish()
    {
        for (const auto& observer : observers)
            if (observer.first) observer.second();
    }

private:
    QList<QPair<QPointer<QObject>, std::function<void()>>> observers;
};

class MailboxHost final : public IBasePlugin,
                          public IHostCapabilityProvider
{
public:
    QObject* service = nullptr;
    QObject* hostCapability(const QString& capability) const override
    {
        return capability == PluginCapabilities::UserDataSync ? service : nullptr;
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

class MailboxPluginTest final : public QObject
{
    Q_OBJECT

private slots:
    void rendersProjectionAndRoutesSemanticActions()
    {
        FakeUserDataSync service;
        const QStringList categories = {
            QStringLiteral("upload_received"), QStringLiteral("upload_approved"),
            QStringLiteral("upload_rejected"), QStringLiteral("upload_failed")};
        for (int index = 0; index < categories.size(); ++index)
        {
            SyncedInboxMessage message;
            message.messageId = QStringLiteral("message-%1").arg(index);
            message.title = QStringLiteral("result-%1").arg(index);
            message.body = QStringLiteral("body");
            message.category = categories.at(index);
            message.sender = QStringLiteral("system");
            service.messages.append(message);
        }
        MailboxHost host;
        host.service = &service;
        MailboxPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<MailboxModulePage*>(plugin.widget());
        QVERIFY(page);
        QCOMPARE(page->messageCount(), 4);
        QCOMPARE(page->categoryText(QStringLiteral("message-0")), QStringLiteral("上传已接收"));
        QCOMPARE(page->categoryText(QStringLiteral("message-1")), QStringLiteral("上传已通过"));
        QCOMPARE(page->categoryText(QStringLiteral("message-2")), QStringLiteral("上传未通过"));
        QCOMPARE(page->categoryText(QStringLiteral("message-3")), QStringLiteral("上传失败"));

        QVERIFY(page->selectMessage(QStringLiteral("message-1")));
        page->findChild<QPushButton*>(QStringLiteral("mailboxMarkReadButton"))->click();
        page->findChild<QPushButton*>(QStringLiteral("mailboxArchiveButton"))->click();
        page->findChild<QPushButton*>(QStringLiteral("mailboxRefreshButton"))->click();
        QCOMPARE(service.markedMessageId, QStringLiteral("message-1"));
        QCOMPARE(service.archivedMessageId, QStringLiteral("message-1"));
        QCOMPARE(service.synchronizeCalls, 1);

        QVERIFY(plugin.stopPlugin());
        service.messages.clear();
        service.publish();
        QCOMPARE(page->messageCount(), 4);
    }
};

QTEST_MAIN(MailboxPluginTest)
#include "tst_mailboxplugin.moc"

#include "plugins/mailbox/mailboxmodulepage.h"
#include "plugins/mailbox/mailboxplugin.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QTest>
#include <QTextEdit>
#include <QScrollBar>

#include <algorithm>
#include <memory>

namespace
{
SyncedInboxMessage message(const QString& id, bool read = false, bool archived = false)
{
    SyncedInboxMessage result;
    result.messageId = id;
    result.accountId = QStringLiteral("user-1");
    result.title = QStringLiteral("通知 %1").arg(id);
    result.body = QStringLiteral("正文 %1").arg(id);
    result.category = QStringLiteral("welcome");
    result.sender = QStringLiteral("system");
    result.receivedAt = QStringLiteral("2026-10-15T01:00:00.000Z");
    result.read = read;
    result.archived = archived;
    return result;
}

QPushButton* button(QWidget* page, const char* name)
{
    return page->findChild<QPushButton*>(QString::fromLatin1(name));
}
}

class FakeUserDataSync final : public QObject,
                               public IUserDataSyncService
{
    Q_OBJECT
    Q_INTERFACES(IUserDataSyncService)

public:
    FakeUserDataSync() { value.accountId = QStringLiteral("user-1"); }
    UserDataSyncSnapshot value;
    QList<SyncedInboxMessage> messages;
    QList<SyncedInboxMessage> archivedMessages;
    int synchronizeCalls = 0;
    int allReadCalls = 0;
    mutable int snapshotReads = 0;
    QString markedMessageId;
    QString archivedMessageId;
    QString restoredMessageId;
    QString deletedMessageId;
    QString actionFailure;

    UserDataSyncSnapshot snapshot() const override { ++snapshotReads; return value; }
    void synchronize() override { ++synchronizeCalls; }
    bool setFavorite(const HostMediaTrack&, bool, QString*) override { return true; }
    bool keepFavoriteOnDevice(const QString&, QString*) override { return true; }
    bool hideFavoriteOnDevice(const QString&, QString*) override { return true; }
    QList<SyncedInboxMessage> inbox() const override { return messages; }
    int unreadInboxCount() const override { return value.unreadInboxCount; }
    bool markInboxRead(const QString& messageId, QString* error) override
    {
        if (fail(error)) return false;
        markedMessageId = messageId;
        for (auto& row : messages) if (row.messageId == messageId) row.read = true;
        for (auto& row : archivedMessages) if (row.messageId == messageId) row.read = true;
        publish();
        return true;
    }
    bool archiveInboxMessage(const QString& messageId, QString* error) override
    {
        if (fail(error)) return false;
        archivedMessageId = messageId;
        for (int index = 0; index < messages.size(); ++index)
            if (messages.at(index).messageId == messageId)
            {
                auto row = messages.takeAt(index);
                row.archived = true;
                archivedMessages.append(row);
                break;
            }
        publish();
        return true;
    }
    QList<SyncedInboxMessage> archivedInbox() const override { return archivedMessages; }
    bool restoreInboxMessage(const QString& messageId, QString* error) override
    {
        if (fail(error)) return false;
        restoredMessageId = messageId;
        for (int index = 0; index < archivedMessages.size(); ++index)
            if (archivedMessages.at(index).messageId == messageId)
            {
                auto row = archivedMessages.takeAt(index);
                row.archived = false;
                messages.append(row);
                break;
            }
        publish();
        return true;
    }
    bool deleteInboxMessage(const QString& messageId, QString* error) override
    {
        if (fail(error)) return false;
        deletedMessageId = messageId;
        const auto matches = [&messageId](const SyncedInboxMessage& row) {
            return row.messageId == messageId;
        };
        messages.erase(std::remove_if(messages.begin(), messages.end(), matches), messages.end());
        archivedMessages.erase(std::remove_if(archivedMessages.begin(), archivedMessages.end(), matches), archivedMessages.end());
        publish();
        return true;
    }
    bool markAllInboxRead(QString* error) override
    {
        if (fail(error)) return false;
        ++allReadCalls;
        for (auto& row : messages) row.read = true;
        publish();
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
    bool fail(QString* error) const
    {
        if (actionFailure.isEmpty()) return false;
        if (error) *error = actionFailure;
        return true;
    }
    QList<QPair<QPointer<QObject>, std::function<void()>>> observers;
};

class FakeAccountSession final : public QObject, public IAccountSessionService
{
    Q_OBJECT
    Q_INTERFACES(IAccountSessionService)
public:
    AccountSessionSnapshot value;
    AccountSessionSnapshot snapshot() const override { return value; }
    void login(const QString&, const QString&, const QString&, bool) override {}
    void logout() override {}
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

class MailboxEventBus final : public IBaseEventBus
{
public:
    QString event;
    QVariantMap payload;
    bool publish(const QString& type, const QVariantMap& data) override
    { event = type; payload = data; return true; }
    bool publish(const QString& type, const QVariantMap& data, PublishMode) override
    { return publish(type, data); }
    void subscribe(const QString&, const Subscription&) override {}
    void unsubscribe(const QString&, QObject*) override {}
    void unsubscribe(const QString&, const Subscription&) override {}
    void unsubscribeAll(QObject*) override {}
    int subscriberCount(const QString&) const override { return 0; }
};

class MailboxHost final : public IBasePlugin,
                          public IHostCapabilityProvider
{
public:
    QObject* service = nullptr;
    QObject* account = nullptr;
    IBaseEventBus* events = nullptr;
    QObject* hostCapability(const QString& capability) const override
    {
        if (capability == PluginCapabilities::UserDataSync) return service;
        if (capability == PluginCapabilities::AccountSession) return account;
        return nullptr;
    }
    QString name() const override { return {}; }
    QString version() const override { return {}; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override { return nullptr; }
    IBaseEventBus* eventManager() const override { return events; }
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
    void backgroundRefreshKeepsMessageReadingPosition()
    {
        MailboxModulePage page; page.resize(900,600);
        MailboxPageSnapshot snapshot; snapshot.signedIn=true; snapshot.accountId="user-1";
        auto longMessage=message("long");
        longMessage.body=QStringLiteral("A long notification line.\n").repeated(200);
        snapshot.messages={longMessage}; page.render(snapshot); page.show();
        QCoreApplication::processEvents();
        auto* body=page.findChild<QTextEdit*>("mailboxDetailBody"); QVERIFY(body);
        auto* bar=body->verticalScrollBar(); QVERIFY(bar->maximum()>100);
        bar->setValue(100);
        page.render(snapshot);
        QCOMPARE(bar->value(),100);
    }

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
        QCOMPARE(page->messageCount(), 3);
    }

    void filtersSearchAndRefreshPreserveSelectionAndPlainText()
    {
        MailboxModulePage page;
        MailboxPageSnapshot snapshot;
        snapshot.accountId = QStringLiteral("user-1");
        snapshot.messages = {message(QStringLiteral("first")), message(QStringLiteral("second"), true)};
        snapshot.messages[1].title = QStringLiteral("<b>标题</b>");
        snapshot.messages[1].body = QStringLiteral("<a href=\"https://example.com\">正文</a>");
        snapshot.messages[1].sender = QStringLiteral("ExampleSender");
        snapshot.archivedMessages = {message(QStringLiteral("archived"), false, true)};
        page.render(snapshot);
        QVERIFY(page.selectMessage(QStringLiteral("second")));
        snapshot.messages.prepend(message(QStringLiteral("new")));
        snapshot.pendingCount = 2;
        page.render(snapshot);
        auto* list = page.findChild<QListWidget*>(QStringLiteral("mailboxMessageList"));
        QCOMPARE(list->currentItem()->data(Qt::UserRole).toString(), QStringLiteral("second"));
        auto* title = page.findChild<QLabel*>(QStringLiteral("mailboxDetailTitle"));
        QCOMPARE(title->textFormat(), Qt::PlainText);
        QCOMPARE(title->text(), QStringLiteral("<b>标题</b>"));
        QCOMPARE(page.findChild<QTextEdit*>(QStringLiteral("mailboxDetailBody"))->toPlainText(), snapshot.messages[2].body);

        auto* search = page.findChild<QLineEdit*>(QStringLiteral("mailboxSearch"));
        auto* filter = page.findChild<QComboBox*>(QStringLiteral("mailboxFilter"));
        search->setText(QStringLiteral("examplesender"));
        QCOMPARE(page.messageCount(), 1);
        QVERIFY(button(&page, "mailboxMarkAllReadButton")->isEnabled());
        filter->setCurrentIndex(1);
        QCOMPARE(page.messageCount(), 0);
        QVERIFY(!button(&page, "mailboxDeleteButton")->isEnabled());
        search->clear();
        QCOMPARE(page.messageCount(), 2);
        filter->setCurrentIndex(2);
        QCOMPARE(page.messageCount(), 1);
        QVERIFY(!button(&page, "mailboxRestoreButton")->isHidden());
        QVERIFY(button(&page, "mailboxArchiveButton")->isHidden());
        QVERIFY(!button(&page, "mailboxMarkAllReadButton")->isEnabled());
        snapshot.signedIn = false;
        page.render(snapshot);
        QCOMPARE(page.messageCount(), 0);
        QVERIFY(page.findChild<QTextEdit*>(QStringLiteral("mailboxDetailBody"))->toPlainText().isEmpty());
        QVERIFY(!search->isEnabled());
        QCOMPARE(filter->currentIndex(), 0);
    }

    void legacyRenderAndSyncFeedbackRemainUsable()
    {
        MailboxModulePage page;
        page.render(QList<SyncedInboxMessage>{message(QStringLiteral("legacy"))}, true);
        QCOMPARE(page.messageCount(), 1);
        QVERIFY(!button(&page, "mailboxRefreshButton")->isEnabled());
        QVERIFY(button(&page, "mailboxLoginButton")->isHidden());
        page.render(QList<SyncedInboxMessage>{message(QStringLiteral("legacy"))}, false,
                    QStringLiteral("连接中断"));
        QVERIFY(button(&page, "mailboxRefreshButton")->isEnabled());
        auto* status = page.findChild<QLabel*>(QStringLiteral("mailboxStatus"));
        QVERIFY(status->text().contains(QStringLiteral("连接中断")));
        MailboxPageSnapshot snapshot;
        snapshot.messages = {message(QStringLiteral("legacy"))};
        snapshot.pendingCount = 3;
        page.render(snapshot);
        QVERIFY(status->text().contains(QStringLiteral("3")));
        QVERIFY(!status->text().contains(QStringLiteral("连接中断")));
    }

    void routesAllMailboxMutationsAndShowsActionErrors()
    {
        FakeUserDataSync service;
        service.messages = {message(QStringLiteral("first")), message(QStringLiteral("second"))};
        service.archivedMessages = {message(QStringLiteral("archived"), false, true)};
        MailboxHost host;
        host.service = &service;
        MailboxPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<MailboxModulePage*>(plugin.widget());
        QVERIFY(page);
        auto* status = page->findChild<QLabel*>(QStringLiteral("mailboxStatus"));
        service.actionFailure = QStringLiteral("本地保存失败");
        button(page, "mailboxMarkReadButton")->click();
        QVERIFY(status->text().contains(service.actionFailure));
        QCOMPARE(service.markedMessageId, QString());
        QCOMPARE(page->messageCount(), 2);
        service.actionFailure.clear();
        button(page, "mailboxMarkAllReadButton")->click();
        QCOMPARE(service.allReadCalls, 1);
        QVERIFY(service.messages[0].read && service.messages[1].read);
        QVERIFY(!service.archivedMessages[0].read);
        QVERIFY(status->text().isEmpty());
        QVERIFY(!button(page, "mailboxMarkAllReadButton")->isEnabled());

        QVERIFY(page->selectMessage(QStringLiteral("first")));
        button(page, "mailboxArchiveButton")->click();
        QCOMPARE(service.archivedMessageId, QStringLiteral("first"));
        QCOMPARE(page->messageCount(), 1);
        auto* filter = page->findChild<QComboBox*>(QStringLiteral("mailboxFilter"));
        filter->setCurrentIndex(2);
        QCOMPARE(page->messageCount(), 2);
        QVERIFY(page->selectMessage(QStringLiteral("first")));
        button(page, "mailboxRestoreButton")->click();
        QCOMPARE(service.restoredMessageId, QStringLiteral("first"));
        QCOMPARE(page->messageCount(), 1);
        button(page, "mailboxDeleteButton")->click();
        QCOMPARE(service.deletedMessageId, QStringLiteral("archived"));
        QCOMPARE(page->messageCount(), 0);
        filter->setCurrentIndex(0);
        QVERIFY(page->selectMessage(QStringLiteral("first")));
        button(page, "mailboxDeleteButton")->click();
        QCOMPARE(service.deletedMessageId, QStringLiteral("first"));
        QCOMPARE(page->messageCount(), 1);
    }

    void accountStateControlsVisibilityAndRoutesLogin()
    {
        FakeUserDataSync service;
        service.messages = {message(QStringLiteral("private"))};
        FakeAccountSession account;
        MailboxEventBus events;
        MailboxHost host;
        host.service = &service;
        host.account = &account;
        host.events = &events;
        MailboxPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<MailboxModulePage*>(plugin.widget());
        QVERIFY(page);
        QCOMPARE(page->messageCount(), 0);
        button(page, "mailboxLoginButton")->click();
        QCOMPARE(events.event, PluginEvents::PluginWidgetOpenRequested);
        QCOMPARE(events.payload.value(QStringLiteral("capability")).toString(), PluginCapabilities::OnlineMusicSource);
        QVERIFY(!button(page, "mailboxRefreshButton")->isEnabled());
        account.value.state = AccountSessionState::Authenticating;
        account.publish();
        QVERIFY(!button(page, "mailboxLoginButton")->isEnabled());
        account.value = {QStringLiteral("server-1"), QStringLiteral("user-1"), QStringLiteral("测试用户"), {}, AccountSessionState::SignedIn, {}};
        account.publish();
        QCOMPARE(page->messageCount(), 1);
        QVERIFY(button(page, "mailboxLoginButton")->isHidden());
        QVERIFY(page->findChild<QLabel*>(QStringLiteral("mailboxSummary"))->text().contains(QStringLiteral("测试用户")));
        account.value.state = AccountSessionState::Refreshing;
        account.publish();
        QCOMPARE(page->messageCount(), 1);
        account.value.state = AccountSessionState::Failed;
        account.value.errorMessage = QStringLiteral("网络不可用，请重试");
        account.publish();
        QCOMPARE(page->messageCount(), 1);
        QVERIFY(button(page, "mailboxRefreshButton")->isEnabled());
        QVERIFY(!button(page, "mailboxLoginButton")->isHidden());
        button(page, "mailboxRefreshButton")->click();
        QCOMPARE(service.synchronizeCalls, 1);
        QVERIFY(page->findChild<QLabel*>(QStringLiteral("mailboxStatus"))->text().contains(account.value.errorMessage));

        account.value.userId = QStringLiteral("user-2");
        account.value.state = AccountSessionState::SignedIn;
        account.publish();
        QCOMPARE(page->messageCount(), 0);
        QVERIFY(page->findChild<QTextEdit*>(QStringLiteral("mailboxDetailBody"))->toPlainText().isEmpty());
        account.value = {};
        account.publish();
        QCOMPARE(page->messageCount(), 0);
        QVERIFY(!button(page, "mailboxRefreshButton")->isEnabled());
        button(page, "mailboxBackButton")->click();
        QCOMPARE(events.event, PluginEvents::PluginWidgetCloseRequested);
        QCOMPARE(events.payload.value(QStringLiteral("pluginId")).toString(), QStringLiteral("qt_music.mailbox"));
    }

    void lifecycleScopesObserversAndHandlesDestroyedCapabilities()
    {
        auto service = std::make_unique<FakeUserDataSync>();
        service->messages = {message(QStringLiteral("private"))};
        auto account = std::make_unique<FakeAccountSession>();
        account->value = {QStringLiteral("server-1"), QStringLiteral("user-1"), {}, {}, AccountSessionState::SignedIn, {}};
        MailboxHost host;
        host.service = service.get();
        host.account = account.get();
        MailboxPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        QPointer<QWidget> originalPage = plugin.widget();
        plugin.cleanup();
        QVERIFY(originalPage.isNull());
        QVERIFY(plugin.startPlugin());
        const int beforePublish = service->snapshotReads;
        service->publish();
        QCOMPARE(service->snapshotReads, beforePublish + 1);
        delete plugin.widget();
        QVERIFY(plugin.startPlugin());
        const int afterPageReplacement = service->snapshotReads;
        service->publish();
        QCOMPARE(service->snapshotReads, afterPageReplacement + 1);
        auto* page = qobject_cast<MailboxModulePage*>(plugin.widget());
        QVERIFY(page);
        QCOMPARE(page->messageCount(), 1);
        account.reset();
        host.account = nullptr;
        QCOMPARE(page->messageCount(), 0);
        QVERIFY(!button(page, "mailboxRefreshButton")->isEnabled());
        service.reset();
        host.service = nullptr;
        QCOMPARE(page->messageCount(), 0);
        QVERIFY(page->findChild<QLabel*>(QStringLiteral("mailboxStatus"))->text().contains(QStringLiteral("暂不可用")));
        QVERIFY(QMetaObject::invokeMethod(page, "markReadRequested", Q_ARG(QString, QStringLiteral("private"))));
        QVERIFY(QMetaObject::invokeMethod(page, "refreshRequested"));
        FakeUserDataSync replacement;
        replacement.messages = {message(QStringLiteral("new"))};
        host.service = &replacement;
        QVERIFY(plugin.startPlugin());
        page = qobject_cast<MailboxModulePage*>(plugin.widget());
        QVERIFY(page);
        QCOMPARE(page->messageCount(), 1);
    }
};

QTEST_MAIN(MailboxPluginTest)
#include "tst_mailboxplugin.moc"

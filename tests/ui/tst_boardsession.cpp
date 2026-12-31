#include "interface/IPhonePlayback.h"
#include "plugins/board_link/boardlinkplugin.h"
#include "tests/plugin_runtime/commandcapabilityhost.h"
#include <QComboBox>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QTest>
#include <memory>

// In-memory duplex UART. No port scan, disk music, or physical device needed.
class BoardWire final : public QIODevice
{
  public:
    QByteArray input;
    QList<QByteArray> frames;
    int waits = 0;
    int syncs = 0;
    std::function<void()> onWait;
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return input.size() + QIODevice::bytesAvailable(); }
    qint64 readData(char* data, qint64 size) override
    {
        const auto count = qMin(size, qint64(input.size()));
        if (count > 0)
        {
            memcpy(data, input.constData(), count);
            input.remove(0, count);
        }
        return count;
    }
    qint64 writeData(const char* data, qint64 size) override
    {
        const auto frame = QByteArray(data, size).trimmed();
        if (frame.startsWith("LX 0 SYNC "))
            ++syncs;
        if (!frame.startsWith("LX 0 "))
            frames << frame;
        return size;
    }
    bool waitForReadyRead(int ms) override
    {
        ++waits;
        if (onWait)
        {
            onWait();
            return true;
        }
        QThread::msleep(ms);
        return false;
    }
    int seq() const { return frames.isEmpty() ? -1 : frames.last().split(' ').value(1).toInt(); }
    void receive(const QByteArray& data)
    {
        input += data;
        emit readyRead();
    }
    void reply(int n, QJsonObject data)
    {
        data.insert("device", "LX1");
        data.insert("seq", n);
        data.insert("ok", !data.contains("error"));
        receive(QJsonDocument(data).toJson(QJsonDocument::Compact) + '\n');
    }
};

class BoardSessionTest final : public QObject, public IPhonePlayback
{
    Q_OBJECT
    Q_INTERFACES(IPhonePlayback)
    CommandCapabilityHost host;
    BoardWire wire;
    std::unique_ptr<BoardLinkPlugin> plugin;
    QJsonObject status, pc;
    QComboBox* sources = nullptr;
    int takes = 0;

    QString localAudioPath(const QString& id) override { return id.size() == 64 ? "fixture" : ""; }
    QJsonObject dispatch(const QJsonObject& r) override
    {
        if (r.value("op") == "take")
        {
            if (r.value("id") != pc.value("id"))
                return {{"error", "changed"}};
            pc.insert("playing", false);
            ++takes;
        }
        if (r.value("op") == "transfer")
        {
            pc.insert("playing", true);
            pc.insert("id", r.value("id"));
        }
        return pc;
    }
    void click(const QString& title)
    {
        for (auto* button : plugin->widget()->findChildren<QPushButton*>())
            if (button->text() == title)
            {
                QVERIFY(button->isEnabled());
                button->click();
                return;
            }
        QFAIL("Missing board control");
    }
    void select(int index)
    {
        QVERIFY(sources->isEnabled());
        sources->setCurrentIndex(index);
        emit sources->activated(index);
    }

  private slots:
    void init()
    {
        pc = {{"playing", true}, {"id", QString(64, 'b')}, {"position", 8800}, {"volume", 40}};
        status = {{"mode", "local"}, {"track", 1}, {"volume", 15}, {"localVolume", 15}, {"tf", 1},
                  {"source", "flash"}, {"playing", 1}, {"id", QString(64, 'a')}, {"position", 4100}};
        takes = wire.waits = 0;
        wire.frames.clear();
        wire.onWait = {};
        wire.input.clear();
        QVERIFY(wire.open(QIODevice::ReadWrite));
        host.extraCapabilities.insert(PluginCapabilities::PhonePlayback, this);
        plugin = std::make_unique<BoardLinkPlugin>(&wire);
        plugin->setCore(&host);
        QVERIFY(plugin->initialize());
        QVERIFY(plugin->startPlugin());
        wire.receive("LXB1 QtMusic.Lingxi 1\n");
        QVERIFY(wire.seq() > 0);
        wire.reply(wire.seq(), status);
        sources = nullptr;
        for (auto* box : plugin->widget()->findChildren<QComboBox*>())
            if (box->accessibleName() == QStringLiteral("音源"))
                sources = box;
        QVERIFY(sources && sources->isEnabled());
        QCOMPARE(sources->currentIndex(), 1);
    }
    void cleanup()
    {
        plugin.reset();
        if (wire.isOpen())
            wire.close();
    }
    void delayedSource()
    {
        int pulses = 0;
        QTimer heartbeat;
        connect(&heartbeat, &QTimer::timeout, this, [&] { ++pulses; });
        heartbeat.start(10);
        QElapsedTimer t;
        t.start();
        select(2);
        const auto returned = t.elapsed();
        const int request = wire.seq();
        QVERIFY(wire.frames.last().endsWith(" SOURCE 2"));
        qInfo() << "Source handler returned in" << returned << "ms, blocking reads" << wire.waits;
        QCOMPARE(wire.waits, 0);
        QCOMPARE(plugin->pendingOperationCount(), 1);
        QVERIFY(!sources->isEnabled());
        QString error;
        plugin->invokeTool("plugin.board.status", {}, &error);
        QCOMPARE(error, "BOARD_BUSY");
        QTest::qWait(125);
        QVERIFY(pulses >= 2);
        wire.reply(request + 99, status);
        QCOMPARE(plugin->pendingOperationCount(), 1);
        auto changed = status;
        changed.insert("source", "demo");
        wire.reply(request, changed);
        QCOMPARE(plugin->pendingOperationCount(), 0);
        QVERIFY(sources->isEnabled());
        QCOMPARE(sources->currentIndex(), 2);
        wire.reply(request, status);
        QCOMPARE(sources->currentIndex(), 2);
        qInfo() << "UI timer ticks while waiting" << pulses;
    }
    void handoffWaitsForTrack()
    {
        click(QStringLiteral("接到音箱"));
        QCOMPARE(wire.waits, 0);
        QVERIFY(wire.frames.last().endsWith(" STATUS"));
        wire.reply(wire.seq(), status);
        QVERIFY(wire.frames.last().contains(" HANDOFF "));
        QVERIFY(wire.frames.last().endsWith(" 8800 15"));
        QCOMPARE(takes, 0);
        status.insert("id", pc.value("id"));
        wire.reply(wire.seq(), status);
        QCOMPARE(takes, 1);
        QCOMPARE(plugin->pendingOperationCount(), 0);
    }
    void timeoutAndLateAck()
    {
        QElapsedTimer timer;
        timer.start();
        select(2);
        const auto dropped = wire.seq();
        const int syncs = wire.syncs;
        const auto returned = timer.elapsed();
        QTRY_COMPARE_WITH_TIMEOUT(plugin->pendingOperationCount(), 0, 3000);
        qInfo() << "No reply: click returned in" << returned << "ms, UI unlocked at" << timer.elapsed()
                << "ms, blocking reads" << wire.waits;
        QCOMPARE(wire.waits, 0);
        QVERIFY(wire.syncs > syncs);
        QCOMPARE(sources->currentIndex(), 1);
        select(0);
        const auto next = wire.seq();
        QVERIFY(dropped != next);
        status.insert("source", "demo");
        wire.reply(dropped, status);
        QCOMPARE(plugin->pendingOperationCount(), 1);
        status.insert("source", "tf");
        wire.reply(next, status);
        wire.reply(dropped, {{"error", "missing"}});
        QCOMPARE(sources->currentIndex(), 0);
        QCOMPARE(plugin->pendingOperationCount(), 0);
    }
    void oldPollAndMalformedFrame()
    {
        const auto count = wire.frames.size();
        QTRY_VERIFY_WITH_TIMEOUT(wire.frames.size() > count, 1650);
        const int poll = wire.seq();
        QVERIFY(wire.frames.last().endsWith(" STATUS"));
        select(2);
        const auto next = wire.seq();
        status.insert("source", "tf");
        wire.reply(poll, status);
        wire.receive(QByteArray(1800, 'a') + "\n{bad json}\n");
        QCOMPARE(plugin->pendingOperationCount(), 1);
        wire.reply(next, {{"error", "missing"}});
        QCOMPARE(sources->currentIndex(), 1);
        QCOMPARE(plugin->pendingOperationCount(), 0);
    }
    void disconnectAndStop()
    {
        select(2);
        const int previous = wire.seq();
        QVERIFY(!plugin->beginQuiesce(QDeadlineTimer(0)));
        wire.close();
        QCOMPARE(plugin->pendingOperationCount(), 0);
        QVERIFY(!sources->isEnabled());
        QVERIFY(plugin->stopPlugin());
        QVERIFY(wire.open(QIODevice::ReadWrite));
        QVERIFY(plugin->startPlugin());
        wire.receive("LXB1 QtMusic.Lingxi 1\n");
        wire.reply(wire.seq(), status);
        select(2);
        wire.reply(previous, status);
        QCOMPARE(plugin->pendingOperationCount(), 1);
        QLabel* waiting = nullptr;
        for (auto* label : plugin->widget()->findChildren<QLabel*>())
            if (label->text().contains(QStringLiteral("等待音箱确认")))
                waiting = label;
        QVERIFY(waiting);
        plugin->cancelPendingOperations();
        QCOMPARE(plugin->pendingOperationCount(), 0);
        QVERIFY(plugin->beginQuiesce(QDeadlineTimer(0)));
        QVERIFY(plugin->resumeAfterRollback());
        QVERIFY(!waiting->text().contains(QStringLiteral("等待音箱确认")));
    }
    void changedTrackDuringHandoff()
    {
        click(QStringLiteral("接到音箱"));
        wire.reply(wire.seq(), status);
        status.insert("id", pc.value("id"));
        pc.insert("id", QString(64, 'c'));
        wire.reply(wire.seq(), status);
        QVERIFY(wire.frames.last().endsWith(" PAUSE"));
        wire.reply(wire.seq(), status);
        QCOMPARE(takes, 0);
        QVERIFY(pc.value("playing").toBool());
        QCOMPARE(plugin->pendingOperationCount(), 0);
    }
    void disconnectDuringReturn()
    {
        click(QStringLiteral("转回电脑"));
        wire.reply(wire.seq(), status);
        QCOMPARE(pc.value("id"), status.value("id"));
        QVERIFY(wire.frames.last().endsWith(" PC"));
        wire.close();
        QCOMPARE(takes, 1);
        QVERIFY(!pc.value("playing").toBool());
        QCOMPARE(plugin->pendingOperationCount(), 0);
    }
    void reconnectPreservesSleepTimer()
    {
        for (const int minutes : {10, 0})
        {
            QVERIFY(plugin->stopPlugin());
            QVERIFY(wire.open(QIODevice::ReadWrite));
            QVERIFY(plugin->startPlugin());
            wire.receive("LXB1 QtMusic.Lingxi 1\n");
            status.insert("playing", 0);
            status.insert("sleep", minutes * 60);
            wire.reply(wire.seq(), status);
            QTest::qWait(25);
            QCOMPARE(wire.waits, 0);
            if (minutes)
            {
                QCOMPARE(plugin->pendingOperationCount(), 0);
                QVERIFY(wire.frames.last().endsWith(" STATUS"));
            }
            else
            {
                QCOMPARE(plugin->pendingOperationCount(), 1);
                QVERIFY(wire.frames.last().endsWith(" PC"));
                status.insert("mode", "pc");
                wire.reply(wire.seq(), status);
                QCOMPARE(plugin->pendingOperationCount(), 0);
            }
        }
    }
    void latestVolumeWins()
    {
        auto* volume = plugin->widget()->findChild<QSlider*>();
        QVERIFY(volume);
        auto set = [volume](int level) {
            volume->setValue(level);
            emit volume->sliderReleased();
        };
        set(22);
        QTRY_COMPARE_WITH_TIMEOUT(plugin->pendingOperationCount(), 1, 500);
        QVERIFY(wire.frames.last().endsWith(" VOLUME 22"));
        set(46);
        set(68);
        QTest::qWait(135);
        status.insert("volume", 22);
        wire.reply(wire.seq(), status);
        QCOMPARE(volume->value(), 68);
        QTRY_VERIFY_WITH_TIMEOUT(wire.frames.last().endsWith(" VOLUME 68"), 500);
        status.insert("volume", 68);
        wire.reply(wire.seq(), status);
        QCOMPARE(volume->value(), 68);
        QCOMPARE(plugin->pendingOperationCount(), 0);
        QCOMPARE(wire.waits, 0);
    }
    void toolResultIsConfirmedAndSanitized()
    {
        QString error;
        wire.onWait = [this] { wire.reply(wire.seq(), status); };
        const auto result = plugin->invokeTool("plugin.board.status", {}, &error);
        QVERIFY(error.isEmpty());
        QVERIFY(result.value("ok").toBool());
        QVERIFY(!result.contains("seq") && !result.contains("id"));
        QVERIFY(!result.value("message").toString().isEmpty());
        wire.onWait = [this] { wire.reply(wire.seq(), {{"error", "missing"}}); };
        QVERIFY(plugin->invokeTool("plugin.board.status", {}, &error).isEmpty());
        QCOMPARE(error, "BOARD_MISSING");
    }
    void invalidValuesStayOffWire()
    {
        QString error;
        const auto before = wire.frames.size();
        wire.onWait = [this] { wire.reply(wire.seq(), status); };
        plugin->invokeTool("plugin.board.source", {{"bank", "none"}}, &error);
        QCOMPARE(error, "BOARD_RANGE");
        plugin->invokeTool("plugin.board.volume", {{"level", 101}}, &error);
        QCOMPARE(error, "BOARD_RANGE");
        plugin->invokeTool("plugin.board.track", {{"index", 0}}, &error);
        QCOMPARE(error, "BOARD_RANGE");
        QCOMPARE(wire.frames.size(), before);
    }
    void assistantReturnsOnlyOnAck()
    {
        QObject owner;
        host.runtime.setPluginTools("board", plugin.get());
        wire.onWait = [this] { wire.reply(wire.seq(), status); };
        MusicCommandRequest request;
        request.command = "plugin.board.source";
        request.arguments = {{"bank", "demo"}};
        request.turnId = "phone";
        request.requestId = "change";
        QVERIFY(host.runtime.submit(&owner, request));
        QTRY_VERIFY_WITH_TIMEOUT(wire.frames.last().endsWith(" SOURCE 2"), 500);
        QCOMPARE(wire.waits, 0);
        QCOMPARE(host.runtime.readFeedback(&owner, 0).events.size(), 1);
        const int pending = wire.seq();
        wire.reply(pending + 1, status);
        QCOMPARE(host.runtime.readFeedback(&owner, 0).events.size(), 1);
        status.insert("source", "demo");
        wire.reply(pending, status);
        auto result = host.runtime.readFeedback(&owner, 0).events;
        QCOMPARE(result.size(), 2);
        QCOMPARE(result.last().code, "OK");
        QCOMPARE(result.last().data.value("source").toString(), "demo");
        QVERIFY(!result.last().data.contains("id") && !result.last().data.contains("seq"));
        QCOMPARE(plugin->pendingOperationCount(), 0);
        host.runtime.setPluginTools("board", nullptr);
    }
    void cancelledAssistantCannotContinue()
    {
        QObject owner;
        MusicCommandRequest request;
        request.command = "plugin.board.handoff";
        request.arguments = {{"target", "board"}};
        request.turnId = "phone";
        wire.onWait = [this] { wire.reply(wire.seq(), status); };
        for (const bool disable : {false, true})
        {
            host.runtime.setPluginTools("board", plugin.get());
            request.requestId = disable ? "disable" : "cancel";
            QVERIFY(host.runtime.submit(&owner, request));
            QTRY_COMPARE_WITH_TIMEOUT(plugin->pendingOperationCount(), 1, 500);
            const auto before = wire.frames.size();
            const auto old = wire.seq();
            if (disable)
            {
                host.runtime.setPluginTools("board", nullptr);
                host.runtime.setPluginTools("board", plugin.get());
            }
            else
                host.runtime.cancelOwner(&owner);
            QCOMPARE(plugin->pendingOperationCount(), 0);
            wire.reply(old, status);
            QCOMPARE(wire.frames.size(), before);
            QCOMPARE(takes, 0);
            const auto events = host.runtime.readFeedback(&owner, 0).events;
            QCOMPARE(events.size(), disable ? 4 : 2);
            QCOMPARE(events.last().code, disable ? "PLUGIN_TOOL_UNAVAILABLE" : "CANCELLED");
            QVERIFY(!events.last().data.value("submitted").toBool());
        }
        host.runtime.setPluginTools("board", nullptr);
    }
    void submittedChangeIsReportedOnCancel()
    {
        QObject owner;
        host.runtime.setPluginTools("board", plugin.get());
        MusicCommandRequest request;
        request.command = "plugin.board.light";
        request.arguments = {{"style", "warm"}};
        request.turnId = "phone";
        request.requestId = "light";
        QVERIFY(host.runtime.submit(&owner, request));
        QTRY_VERIFY_WITH_TIMEOUT(wire.frames.last().endsWith(" LED 2"), 500);
        host.runtime.cancelOwner(&owner);
        const auto results = host.runtime.readFeedback(&owner, 0).events;
        QCOMPARE(results.size(), 2);
        QVERIFY(results.last().data.value("submitted").toBool());
        QCOMPARE(plugin->pendingOperationCount(), 0);
        host.runtime.setPluginTools("board", nullptr);
    }
};

QTEST_MAIN(BoardSessionTest)
#include "tst_boardsession.moc"

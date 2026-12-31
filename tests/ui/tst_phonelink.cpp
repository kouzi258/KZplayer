#include "plugins/phone_link/phonelinkserver.h"
#include "tests/music_assistant/assistantfixtures.h"
#include "tests/plugin_runtime/commandcapabilityhost.h"
#include <QPluginLoader>
#include "interface/IPluginWidget.h"
#include "interface/IPluginMusicTools.h"
#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QScopeGuard>
#include <QTest>
#include <QSslSocket>
#include <QJsonDocument>
#include <QFile>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QJsonArray>
#include <QDir>
#include <QTimer>

// The actual desktop tool catalog, assistant and speed plugin. Only model
// responses and the audio backend are simulated; no account or API key is used.
struct PhoneAssistantFixture
{
    FakeNetwork network;
    FakeExecutor music;
    CommandCapabilityHost host;
    AssistantChatRuntime desktop;
    explicit PhoneAssistantFixture(AssistantModelConfig settings = config())
        : desktop(&host.runtime, ":memory:", true, [this]{ return music.revision; },
                  nullptr, settings, &network) {}
    QPluginLoader loader{QString::fromUtf8(QTMUSIC_SPEED_PLUGIN_PATH)};
    IBasePlugin* speed=nullptr;
    bool start(PhoneLinkServer& server)
    {
        speed=qobject_cast<IBasePlugin*>(loader.instance());
        if (!speed) return false;
        speed->setCore(&host);
        if (!speed->initialize() || !speed->startPlugin()) return false;
        host.runtime.setExecutor(&music);
        host.runtime.setPluginTools("speed",loader.instance());
        server.setAssistantProvider(&desktop);
        return server.assistantAvailable();
    }
    ~PhoneAssistantFixture()
    {
        host.runtime.setPluginTools("speed",nullptr);
        if (speed) { speed->cleanup(); speed->setCore(nullptr); }
    }
    void queueSpeed()
    {
        network.replies={tool("music_plugin_speed_set",R"({"rate":1.5})"),answer()};
    }
};

class PhoneTest : public QObject, public IPhonePlayback, public IPhoneInbox
{
    Q_OBJECT
    Q_INTERFACES(IPhonePlayback IPhoneInbox)
    QTemporaryFile audio;
    QString fixture;
    QString inbox, arrived;
    QString inboxDirectory() const override { return inbox; }
    void receivedAudio(const QString& file) override { arrived = file; }
    bool playing = false;
    int position = 12000;
    QJsonObject dispatch(const QJsonObject& obj) override {
        if (fixture.isEmpty()) return {{"response",obj.value("op")}};
        const QString op = obj.value("op").toString();
        if (op=="list") return {{"tracks",QJsonArray{QJsonObject{{"id","song"},{"title","Lake Echo"},{"artist","QtMusic"}}}}};
        if (op=="select" || op=="play" || op=="transfer") playing=true;
        if (op=="transfer" || op=="seek") position=obj.value("value").toInt();
        if (op=="pause" || op=="take") playing=false;
        return {{"id","song"},{"title","Lake Echo"},{"artist","QtMusic"},{"playing",playing},{"duration",48000},{"position",position},{"volume",40},{"mode","loop"}};
    }
    QString localAudioPath(const QString& id) override { return id=="song" ? (fixture.isEmpty()?audio.fileName():fixture) : QString(); }
    QJsonObject call(const QJsonObject& req, QByteArray* data = nullptr, const QByteArray& part = {})
    {
        QSslSocket s;
        s.setPeerVerifyMode(QSslSocket::VerifyNone);
        s.connectToHostEncrypted("127.0.0.1",PhoneLinkServer::port);
        if (!QTest::qWaitFor([&]{return s.isEncrypted();},3000)) { qWarning() << s.errorString(); return {}; }
        s.write(QJsonDocument(req).toJson(QJsonDocument::Compact)+'\n');
        if (!part.isEmpty()) {
            s.flush();
            QTest::qWait(10);
            s.write(part);
        }
        if (!QTest::qWaitFor([&]{return s.canReadLine();},3000)) return {};
        const auto result = QJsonDocument::fromJson(s.readLine()).object();
        if (data) {
            if (!QTest::qWaitFor([&]{return s.bytesAvailable()>=result.value("length").toInteger();},3000)) return {};
            *data = s.readAll();
        }
        return result;
    }
private slots:
    void fileTransfer()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        inbox = temp.path();
        PhoneLinkServer server(this);
        QVERIFY2(server.start(QHostAddress::LocalHost),qPrintable(server.error));
        auto key = call({{"op","pair"}}).value("pending").toString();
        server.approve();
        QCOMPARE(call({{"op","put"},{"token",key}}).value("error").toString(),"receive_disabled");
        server.revoke();
        key = call({{"op","pair"}}).value("pending").toString();
        server.approve(false,true);
        const QByteArray first = "fLaC"+QByteArray(384*1024-4,'b');
        const auto total = first.size()+5;
        QJsonObject req{{"op","put"},{"token",key},{"name","../song.flac"},{"transfer","sample-transfer-1234"},
                        {"offset",0},{"length",first.size()},{"total",total}};
        QCOMPARE(call(req).value("error").toString(),"invalid");
        req["name"]="song.flac";
        QFile old(temp.filePath("song.flac"));
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.write("preserved");
        old.close();
        QCOMPARE(call(req,nullptr,first).value("offset").toInteger(),first.size());
        QCOMPARE(call(req,nullptr,first).value("offset").toInteger(),first.size());
        req["length"]=5;
        req["offset"]=first.size();
        const auto ack = call(req,nullptr,"final");
        QCOMPARE(ack.value("saved").toString(),"song (1).flac");
        QCOMPARE(call(req,nullptr,"final"),ack);
        QFile output(arrived);
        QVERIFY(output.open(QIODevice::ReadOnly));
        QCOMPARE(output.readAll(),first+"final");
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(),"preserved");
        server.revoke();
        QVERIFY(!server.receivingAllowed());
        inbox.clear();
    }
    void continuousTransfers()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        inbox = dir.path();
        fixture = dir.filePath("source.flac");
        const auto cleanup = qScopeGuard([&] { inbox.clear(); fixture.clear(); });
        const QByteArray data = "fLaC" + QByteArray(1536 * 1024 - 4, 'n');
        QFile song(fixture);
        QVERIFY(song.open(QIODevice::WriteOnly));
        QCOMPARE(song.write(data + "tail"), data.size() + 4);
        song.close();
        PhoneLinkServer server(this);
        QVERIFY2(server.start(QHostAddress::LocalHost), qPrintable(server.error));
        const QString key = call({{"op","pair"}}).value("pending").toString();
        QVERIFY(!key.isEmpty());
        server.approve(false, true);
        QSslSocket wire;
        wire.setPeerVerifyMode(QSslSocket::VerifyNone);
        wire.connectToHostEncrypted("127.0.0.1", PhoneLinkServer::port);
        QVERIFY(QTest::qWaitFor([&] { return wire.isEncrypted(); }, 3000));
        const auto send = [&](QJsonObject request, const QByteArray& bytes = {}) {
            request.insert("token", key);
            request.insert("keepAlive", true);
            wire.write(QJsonDocument(request).toJson(QJsonDocument::Compact)+'\n');
            if (!bytes.isEmpty()) {
                wire.flush();
                QTest::qWait(5);
                wire.write(bytes);
            }
            if (!QTest::qWaitFor([&] { return wire.canReadLine(); }, 4000)) return QJsonObject{};
            return QJsonDocument::fromJson(wire.readLine()).object();
        };
        const auto state = send({{"op","state"}});
        QVERIFY(state.value("keepAlive").toBool());
        QCOMPARE(state.value("maxPart").toInt(), data.size());
        const auto info = send({{"op","stat"},{"id","song"},{"offset",0}});
        QVERIFY(!info.value("version").toString().isEmpty());
        QJsonObject req{{"op","audio"},{"id","song"},{"version",info.value("version")},
                        {"offset",0},{"length",data.size()}};
        for (const auto& block : {data, QByteArray("tail")}) {
            const auto result = send(req);
            QCOMPARE(result.value("length").toInt(), block.size());
            QCOMPARE(result.value("version"), info.value("version"));
            QVERIFY(QTest::qWaitFor([&] { return wire.bytesAvailable() >= block.size(); }, 4000));
            QCOMPARE(wire.read(block.size()), block);
            req["offset"] = data.size();
        }
        QJsonObject upload{{"op","put"},{"name","roundtrip.flac"},{"transfer","roundtrip-transfer-1"},
                           {"total",data.size()+4},{"offset",0},{"length",data.size()}};
        QCOMPARE(send(upload, data).value("offset").toInteger(), data.size());
        upload["offset"] = data.size();
        upload["length"] = 4;
        QCOMPARE(send(upload, "tail").value("saved").toString(), "roundtrip.flac");
        QFile copy(arrived);
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), data + "tail");
        server.revoke();
        // An open transport alone must never grant access to the next block.
        QVERIFY(!send(req).contains("length"));
    }
    void pairAndRevoke()
    {
        QVERIFY(audio.open());
        audio.write(QByteArray(512*1024,'a')); audio.flush();
        PhoneLinkServer server(this);
        QVERIFY2(server.start(QHostAddress::LocalHost), qPrintable(server.error));
        QCOMPARE(call({{"op","list"}}).value("error").toString(), "denied");
        auto key = call({{"op","pair"}}).value("pending").toString();
        QCOMPARE(key.size(),64);
        QCOMPARE(server.code().size(),6);
        QCOMPARE(call({{"op","state"},{"token",key}}).value("error").toString(),"waiting");
        server.approve();
        const auto library = call({{"op","state"},{"token",key}}).value("libraryId").toString();
        QVERIFY(!library.isEmpty());
        QCOMPARE(call({{"op","list"},{"token",key}}).value("response").toString(),"list");
        QCOMPARE(call({{"op","audio"},{"token",key},{"offset",0},{"id","../"}}).value("error").toString(),"missing");
        QByteArray data;
        QCOMPARE(call({{"op","audio"},{"token",key},{"offset",42},{"id","song"}},&data).value("size").toInt(),512*1024);
        QCOMPARE(data,QByteArray(384*1024,'a'));
        server.revoke();
        QCOMPARE(call({{"op","play"},{"token",key}}).value("error").toString(),"denied");
        server.stop();
        QVERIFY(!server.active());
        QVERIFY(server.start(QHostAddress::LocalHost));
        const auto fresh = call({{"op","pair"}}).value("pending").toString();
        QVERIFY(fresh != key);
        QVERIFY(!call({{"op","state"},{"token",fresh}}).contains("libraryId"));
        server.approve();
        QCOMPARE(call({{"op","state"},{"token",fresh}}).value("libraryId").toString(),library);
        QCOMPARE(call({{"op","state"},{"token",key}}).value("error").toString(),"denied");
        server.stop();
    }
    void privateAssistant()
    {
        PhoneAssistantFixture ai;
        PhoneLinkServer server(this);
        QVERIFY2(ai.start(server),qPrintable(ai.loader.errorString()));
        ai.network.replies={answer("private-desktop-reply")};
        QVERIFY(ai.desktop.sendMessage("private-desktop-text"));
        QTRY_VERIFY(!ai.desktop.chatState().value("busy").toBool());
        QVERIFY2(server.start(QHostAddress::LocalHost),qPrintable(server.error));
        const auto pair=[&] {return call({{"op","pair"}}).value("pending").toString();};
        auto token=pair();
        auto ask=[&](const QString& previous) {
            return call({{"op","assistant.ask"},{"token",token},{"previous",previous},
                         {"text",QStringLiteral("这首歌用一倍半播放")}});
        };
        auto current=[&] {
            return call({{"op","state"},{"chat",true},{"token",token}}).value("assistant").toObject();
        };
        QCOMPARE(ask("").value("error").toString(),"waiting");
        server.approve(false);
        QVERIFY(!ask("").value("assistant").toObject().value("reason").toString().isEmpty());
        QCOMPARE(ai.network.requests.size(),1);
        server.revoke();
        token=pair();
        server.approve(true);
        QVERIFY(current().value("turns").toArray().isEmpty());
        ai.queueSpeed();
        const auto response=ask("").value("assistant").toObject();
        QVERIFY(response.value("accepted").toBool());
        QTRY_COMPARE(ai.host.rate,1.5);
        QTRY_VERIFY(!current().value("busy").toBool());
        const auto snapshot=current();
        const auto latest=snapshot.value("latest").toString();
        QVERIFY(!latest.isEmpty());
        QVERIFY(QJsonDocument(snapshot).toJson().contains("1.5"));
        QVERIFY(!QJsonDocument(snapshot).toJson().contains("private-desktop"));
        QVERIFY(!QJsonDocument(snapshot).toJson().contains("test-secret"));
        QVERIFY(!QJsonDocument(ai.network.requests.last()).toJson().contains("private-desktop"));
        QCOMPARE(ai.desktop.history().size(),1);
        QCOMPARE(ai.network.requests.size(),3);
        QVERIFY(!ask("").value("assistant").toObject().value("accepted").toBool());
        QCOMPARE(ai.network.requests.size(),3);
        ai.network.delay=230;
        ai.host.rate=1;
        ai.queueSpeed();
        auto pending=ask(latest).value("assistant").toObject();
        QVERIFY(pending.value("accepted").toBool());
        auto stop=call({{"op","assistant.cancel"},{"token",token},{"previous",pending.value("latest")}}).value("assistant").toObject();
        QVERIFY(!stop.value("busy").toBool());
        QCOMPARE(stop.value("turns").toArray().last().toObject().value("state").toString(),"cancelled");
        ai.queueSpeed();
        QVERIFY(ask(pending.value("latest").toString()).value("assistant").toObject().value("accepted").toBool());
        server.revoke();
        QTest::qWait(300);
        QCOMPARE(ai.host.rate,1.0);
        QCOMPARE(ask("").value("error").toString(),"denied");
        token=pair();
        server.approve(true);
        const auto fresh=current();
        QVERIFY(fresh.value("turns").toArray().isEmpty());
        const auto declared = ai.desktop.availableTools().filter("plugin.speed.");
        QVERIFY(declared.contains("plugin.speed.get"));
        QVERIFY(declared.contains("plugin.speed.set"));
        QVERIFY(declared.contains("plugin.speed.adjust"));
        ai.host.runtime.setPluginTools("speed",nullptr);
        QCOMPARE(current().value("toolCount").toInt(),fresh.value("toolCount").toInt()-declared.size());
        QVERIFY(ai.desktop.availableTools().filter("plugin.speed.").isEmpty());
        QVERIFY(!current().value("prompts").toArray().contains(QStringLiteral("这首歌用一倍半播放")));
    }
    void offlinePhoneTracksLivePluginCatalog()
    {
        AssistantModelConfig settings;
        settings.keyReader = [] { return QString(); };
        PhoneAssistantFixture ai(settings);
        PhoneLinkServer server(this);
        QVERIFY2(ai.start(server), qPrintable(ai.loader.errorString()));
        QVERIFY2(server.start(QHostAddress::LocalHost), qPrintable(server.error));
        const auto token = call({{"op","pair"}}).value("pending").toString();
        QVERIFY(!token.isEmpty());
        server.approve(true);
        const auto snapshot = [&] {
            return call({{"op","state"},{"chat",true},{"token",token}}).value("assistant").toObject();
        };
        const auto ask = [&](const QString &text) {
            const auto last = snapshot().value("latest").toString();
            return call({{"op","assistant.ask"},{"token",token},{"previous",last},{"text",text}})
                .value("assistant").toObject();
        };
        const auto sample = QStringLiteral("这首歌用一倍半播放");
        const auto before = snapshot();
        QVERIFY(before.value("reason").toString().isEmpty());
        QVERIFY(before.value("prompts").toArray().contains(sample));
        QVERIFY(ask("先把音量调到三十，再开单曲循环，然后调成一倍半").value("accepted").toBool());
        QTRY_VERIFY(!snapshot().value("busy").toBool());
        QCOMPARE(ai.host.rate, 1.5);
        QCOMPARE(ai.music.volume, 30);
        QCOMPARE(ai.music.mode, "repeat-one");
        const auto result = snapshot().value("turns").toArray().last().toObject().value("reply").toString();
        QVERIFY2(result.contains("30%") && result.contains("单曲循环") && result.contains("1.5"), qPrintable(result));
        QVERIFY(ask("播放速度慢一点").value("accepted").toBool());
        QTRY_COMPARE(ai.host.rate, 1.25);
        QTRY_VERIFY(!snapshot().value("busy").toBool());
        ai.host.runtime.setPluginTools("speed", nullptr);
        const auto after = snapshot();
        QVERIFY(!after.value("prompts").toArray().contains(sample));
        QVERIFY(after.value("toolCount").toInt() < before.value("toolCount").toInt());
        const auto request = ask("先把音量调到八十，再调成两倍速");
        QVERIFY(!request.value("accepted").toBool());
        QVERIFY(request.value("notice").toString().contains("尚未执行"));
        QCOMPARE(ai.music.volume, 30);
        ai.host.runtime.setPluginTools("speed", ai.loader.instance());
        QVERIFY(snapshot().value("prompts").toArray().contains(sample));
        QVERIFY(ask("恢复原速").value("accepted").toBool());
        QTRY_COMPARE(ai.host.rate, 1.0);
        QTRY_VERIFY(!snapshot().value("busy").toBool());
        QVERIFY(ai.network.requests.isEmpty());
        QVERIFY(ai.desktop.history().isEmpty());
    }
#ifdef QTMUSIC_BOARD_PLUGIN_PATH
    void boardAssistant()
    {
        if (!qEnvironmentVariableIsSet("QTMUSIC_LINGXI_TEST")) QSKIP("Requires the provisioned Lingxi board");
        QPluginLoader board(QString::fromUtf8(QTMUSIC_BOARD_PLUGIN_PATH));
        auto* plugin=qobject_cast<IBasePlugin*>(board.instance());
        auto* tools=qobject_cast<IPluginMusicTools*>(board.instance());
        QVERIFY2(plugin && tools,qPrintable(board.errorString()));
        FakeNetwork network;
        FakeExecutor music;
        CommandCapabilityHost host;
        host.extraCapabilities.insert(PluginCapabilities::PhonePlayback,this);
        host.runtime.setExecutor(&music);
        plugin->setCore(&host);
        const auto invoke=[&](const QString &op,const QJsonObject &args=QJsonObject{}){
            QString error;
            return tools->invokeTool("plugin.board."+op,args,&error);
        };
        auto cleanup=qScopeGuard([&] {
            host.runtime.setPluginTools("qt_music.board_link",nullptr);
            invoke("light",{{"style","music"}});
            invoke("volume",{{"level",20}});
            plugin->cleanup();plugin->setCore(nullptr);
        });
        QVERIFY(plugin->initialize());QVERIFY(plugin->startPlugin());
        host.runtime.setPluginTools("qt_music.board_link",board.instance());
        auto settings=config();settings.keyReader=[] {return QString();};settings.turnTimeoutMs=8000;
        AssistantChatRuntime desktop(&host.runtime,":memory:",true,[&]{return music.revision;},nullptr,settings,&network);
        PhoneLinkServer server(this);server.setAssistantProvider(&desktop);
        QVERIFY2(server.start(QHostAddress::LocalHost),qPrintable(server.error));
        QTRY_VERIFY_WITH_TIMEOUT(invoke("status").value("ok").toBool(),9000);
        const auto token=call({{"op","pair"}}).value("pending").toString();
        QVERIFY(!token.isEmpty());
        server.approve(true);
        auto snapshot=[&]{return call({{"op","state"},{"chat",true},{"token",token}}).value("assistant").toObject();};
        const auto initial=snapshot();
        QVERIFY(initial.value("reason").toString().isEmpty());
        QVERIFY(initial.value("prompts").toArray().contains(QStringLiteral("灵犀音箱状态")));
        auto result=call({{"op","assistant.ask"},{"previous",""},{"token",token},
            {"text",QStringLiteral("灵犀音箱打开暖光，音量调到十九")}}).value("assistant").toObject();
        QVERIFY(result.value("accepted").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!snapshot().value("busy").toBool(),5500);
        const auto turns=snapshot().value("turns").toArray();
        QCOMPARE(turns.size(),1);
        const auto reply=turns.first().toObject().value("reply").toString();
        QVERIFY2(reply.contains("19") && reply.contains(QStringLiteral("暖光")),qPrintable(reply));
        const auto state=invoke("status");
        QCOMPARE(state.value("led").toInt(),2);
        QCOMPARE(state.value("localVolume").toInt(),19);
        QVERIFY(network.requests.isEmpty());QVERIFY(desktop.history().isEmpty());
        server.revoke();
        QVERIFY(!snapshot().contains("turns"));
    }
#endif
    void assistantConsent()
    {
        QTemporaryDir received;
        QVERIFY(received.isValid());
        inbox=received.path();
        FakeNetwork network;
        CommandCapabilityHost host;
        AssistantChatRuntime desktop(&host.runtime,":memory:",true,[]{ return 1; },nullptr,config(),&network);
        host.extraCapabilities.insert(PluginCapabilities::AssistantChat,&desktop);
        host.extraCapabilities.insert(PluginCapabilities::PhonePlayback,this);
        QPluginLoader loader(QString::fromUtf8(QTMUSIC_PHONE_PLUGIN_PATH));
        auto* plugin=qobject_cast<IBasePlugin*>(loader.instance());
        auto* surface=qobject_cast<IPluginWidget*>(loader.instance());
        QVERIFY2(plugin && surface,qPrintable(loader.errorString()));
        plugin->setCore(&host);
        auto cleanup=qScopeGuard([&]{plugin->cleanup(); plugin->setCore(nullptr);});
        QVERIFY(plugin->initialize() && plugin->startPlugin());
        auto* page=surface->widget();
        auto* addresses=page->findChild<QComboBox*>();
        auto* start=page->findChild<QPushButton*>("phoneLinkToggle");
        auto* allow=page->findChild<QCheckBox*>("phoneLinkAssistant");
        auto* files=page->findChild<QCheckBox*>("phoneReceive");
        auto* approve=page->findChild<QPushButton*>("phoneLinkApprove");
        QVERIFY(addresses && start && allow && approve && files);
        page->resize(720,480);
        page->show();
        addresses->addItem("Loopback",QStringList{"127.0.0.1",""});
        addresses->setCurrentIndex(addresses->count()-1);
        start->setEnabled(true);
        start->click();
        for (const bool granted : {false,true}) {
            const auto token=call({{"op","pair"}}).value("pending").toString();
            QVERIFY(!token.isEmpty());
            QTRY_VERIFY(allow->isVisible() && approve->isVisible());
            QVERIFY(files->isVisible() && !files->isChecked());
            QVERIFY(page->height()<=480 && page->width()<=720);
            files->setChecked(!granted);
            allow->setChecked(granted);
            approve->click();
            QCOMPARE(call({{"op","state"},{"token",token}}).value("receive").toBool(),!granted);
            QCOMPARE(call({{"op","rate"},{"token",token},{"value",175}}).value("rate").toInt(),175);
            QCOMPARE(host.rate,1.75);
            QCOMPARE(call({{"op","rate"},{"token",token},{"value",300}}).value("error").toString(),"invalid");
            auto state=call({{"op","state"},{"chat",true},{"token",token}}).value("assistant").toObject();
            QCOMPARE(state.contains("toolCount"),granted);
            QCOMPARE(state.contains("reason"),!granted);
            QVERIFY(call({{"op","disconnect"},{"token",token}}).value("ok").toBool());
        }
        inbox.clear();
    }
    // Optional, loopback-only fixture used to verify the APK in an emulator.
    void emulatorSession()
    {
        const QDir dir(qEnvironmentVariable("QTMUSIC_PHONE_FIXTURE"));
        if (!qEnvironmentVariableIsSet("QTMUSIC_PHONE_FIXTURE")) QSKIP("No Android integration fixture");
        fixture = dir.filePath("tone.wav");
        inbox = dir.absolutePath();
        QVERIFY(QFile::exists(fixture));
        PhoneAssistantFixture ai;
        PhoneLinkServer server(this);
        server.setRateProvider(&ai.host);
        QVERIFY2(ai.start(server),qPrintable(ai.loader.errorString()));
        ai.queueSpeed();
        ai.network.delay=450;
        QVERIFY2(server.start(QHostAddress::LocalHost),qPrintable(server.error));
        QTimer timer;
        connect(&timer,&QTimer::timeout,this,[&] {
            if (!server.code().isEmpty()) {
                QFile code(dir.filePath("code.txt"));
                if (code.open(QIODevice::WriteOnly)) code.write(server.code().toLatin1());
                QFile accept(dir.filePath("approve.txt"));
                if (accept.open(QIODevice::ReadOnly) && accept.readAll().trimmed()==server.code().toLatin1())
                    server.approve(true,true);
            }
        });
        timer.start(250);
        QVERIFY(QTest::qWaitFor([&] { return server.paired(); },180000));
        QVERIFY(QTest::qWaitFor([&] { return !server.paired(); },300000));
        // Revocation happens before the final reply is written. Drain the
        // disconnect acknowledgement and let the probe close its idle sockets.
        QTRY_VERIFY_WITH_TIMEOUT(server.findChildren<QSslSocket*>().isEmpty(), 10000);
        if (qEnvironmentVariableIsSet("QTMUSIC_TEST_PHONE_SPEED")) QCOMPARE(ai.host.rate,1.5);
        fixture.clear();
    }
};
QTEST_MAIN(PhoneTest)
#include "tst_phonelink.moc"

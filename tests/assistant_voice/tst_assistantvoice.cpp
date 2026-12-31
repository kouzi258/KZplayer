#include "assistant_voice/assistantvoiceruntime.h"
#include "assistant_voice/voicewav.h"
#include "testvoicebus.h"
#include "interface/PluginEvents.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <iostream>

static QByteArray wavBytes()
{
    QByteArray bytes("RIFF");
    auto add32 = [&bytes](quint32 value) { char raw[4]; qToLittleEndian(value, raw); bytes.append(raw, 4); };
    auto add16 = [&bytes](quint16 value) { char raw[2]; qToLittleEndian(value, raw); bytes.append(raw, 2); };
    add32(36 + 4800); bytes += "WAVEfmt "; add32(16);
    add16(1); add16(1); add32(24000); add32(48000); add16(2); add16(16);
    bytes += "data"; add32(4800); bytes.append(QByteArray(4800, '\0'));
    return bytes;
}
static int fixture(const QStringList& args)
{
    const QString root = args.at(2);
    std::string line;
    while (std::getline(std::cin, line)) {
        const auto request = QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
        if (!request.contains("id")) continue;
        auto output = [](const QJsonObject& object) { std::cout << QJsonDocument(object).toJson(QJsonDocument::Compact).constData() << std::endl; };
        if (args.contains("broken")) { std::cout << "not JSON" << std::endl; continue; }
        const auto method = request.value("method").toString();
        const auto params = request.value("params").toObject();
        QJsonObject result;
        if (method == "initialize") result = {{"protocolVersion", "2025-11-25"}, {"capabilities", QJsonObject{}},
                                              {"serverInfo", QJsonObject{{"name", "fixture"}, {"version", "1"}}}};
        else if (method == "tools/list") result = {{"tools", QJsonArray{QJsonObject{{"name", "synthesize_speech"}}}}};
        else if (params.value("name") == "get_voice_status") result = {{"structuredContent", QJsonObject{{"model_available", true}, {"prompt_available", true}}}};
        else {
            const auto arguments = params.value("arguments").toObject();
            const auto text = arguments.value("text").toString();
            if (text == "exit") return 7;
            if (text == "delay") QThread::msleep(300);
            const auto id = arguments.value("request_id").toString();
            QFile file(root + "/fixture.wav"); file.open(QIODevice::WriteOnly); file.write(wavBytes()); file.close();
            const QJsonObject segment{{"path", file.fileName()}, {"segment_index", text == "out-of-order" ? 1 : 0}};
            output({{"jsonrpc", "2.0"}, {"method", "notifications/progress"}, {"params", QJsonObject{
                {"progressToken", id}, {"progress", 1}, {"total", 1},
                {"message", QString::fromUtf8(QJsonDocument(QJsonObject{{"request_id", id}, {"segment", segment}}).toJson(QJsonDocument::Compact))}}}});
            result = {{"structuredContent", QJsonObject{{"request_id", id}, {"segments", QJsonArray{segment}}}}};
        }
        output({{"jsonrpc", "2.0"}, {"id", request.value("id")}, {"result", result}});
    }
    if (args.contains("slow-exit")) {
        QThread::msleep(80);
        std::cout << "late diagnostic" << std::endl;
        QThread::msleep(1900);
    }
    return 0;
}
static VoiceMcpConfig fixtureConfig(const QString& root, const QString& mode = {})
{
    return {QCoreApplication::applicationFilePath(), {"--mcp-fixture", root, mode}, root, 1000};
}
class AssistantVoiceTest : public QObject {
    Q_OBJECT
private slots:
    void validatesPcmAndRejectsTruncatedOrWrongFormat()
    {
        QTemporaryDir directory; QVERIFY(directory.isValid());
        const auto path = directory.filePath("test.wav");
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(wavBytes()); file.close();
        VoiceWav wav; QString error;
        QVERIFY2(VoiceWav::read(path, &wav, &error), qPrintable(error));
        QCOMPARE(wav.pcm.size(), 4800); QCOMPARE(wav.format.sampleRate(), 24000);
        auto bytes = wavBytes(); bytes.chop(1);
        QVERIFY(file.open(QIODevice::WriteOnly)); file.write(bytes); file.close();
        QVERIFY(!VoiceWav::read(path, &wav, &error));
        bytes = wavBytes(); bytes[22] = 2;
        QVERIFY(file.open(QIODevice::WriteOnly)); file.write(bytes); file.close();
        QVERIFY(!VoiceWav::read(path, &wav, &error));
    }
    void realStdioHandshakeProgressAndRestart()
    {
        QTemporaryDir directory;
        VoiceMcpClient client(fixtureConfig(directory.path()));
        QSignalSpy initialized(&client, &VoiceMcpClient::initialized), done(&client, &VoiceMcpClient::synthesisFinished);
        QSignalSpy segment(&client, &VoiceMcpClient::segmentReady), failed(&client, &VoiceMcpClient::failed);
        client.start(); QTRY_COMPARE(initialized.size(), 1);
        QVERIFY(client.synthesize("hello", "first"));
        QTRY_COMPARE(done.size(), 1); QCOMPARE(segment.size(), 1);
        QCOMPARE(done.first().at(0).toString(), QString("first"));
        QVERIFY(client.synthesize("exit", "second")); QTRY_COMPARE(failed.size(), 1);
        client.start(); QTRY_COMPARE(initialized.size(), 2);
        QVERIFY(client.synthesize("hello", "third")); QTRY_COMPARE(done.size(), 2);
    }
    void cancellationDropsLateAudioAndProtocolPollutionFails()
    {
        QTemporaryDir directory;
        VoiceMcpClient client(fixtureConfig(directory.path()));
        QSignalSpy initialized(&client, &VoiceMcpClient::initialized), done(&client, &VoiceMcpClient::synthesisFinished);
        QSignalSpy segment(&client, &VoiceMcpClient::segmentReady), failed(&client, &VoiceMcpClient::failed);
        client.start(); QTRY_COMPARE(initialized.size(), 1);
        QVERIFY(client.synthesize("delay", "cancelled")); client.cancel();
        QTRY_COMPARE(failed.size(), 1); QCOMPARE(segment.size(), 0); QCOMPARE(done.size(), 0);
        QVERIFY(client.ready()); client.shutdown();
        VoiceMcpClient broken(fixtureConfig(directory.path(), "broken"));
        QSignalSpy invalid(&broken, &VoiceMcpClient::failed);
        broken.start(); QTRY_COMPARE(invalid.size(), 1);
        QVERIFY(invalid.first().at(1).toString().contains(QStringLiteral("无效协议")));
    }
    void slowShutdownDoesNotBlockOrLeakOldOutput()
    {
        QTemporaryDir directory;
        VoiceMcpClient client(fixtureConfig(directory.path(), "slow-exit"));
        QSignalSpy initialized(&client, &VoiceMcpClient::initialized);
        QSignalSpy failed(&client, &VoiceMcpClient::failed);
        QSignalSpy done(&client, &VoiceMcpClient::synthesisFinished);
        client.start();
        QTRY_COMPARE(initialized.size(), 1);
        int ticks = 0;
        QTimer pulse;
        connect(&pulse, &QTimer::timeout, this, [&] { ++ticks; });
        pulse.start(10);
        QElapsedTimer timer;
        timer.start();
        client.shutdown();
        const auto elapsed = timer.elapsed();
        qInfo() << "Voice shutdown returned in" << elapsed << "ms";
        QVERIFY(elapsed < 150);
        QVERIFY(!client.ready());
        client.start();
        client.start();
        QTRY_COMPARE_WITH_TIMEOUT(initialized.size(), 2, 4000);
        QVERIFY(ticks >= 3);
        QVERIFY(client.synthesize("hello", "new-request"));
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.first().at(0).toString(), QString("new-request"));
        QCOMPARE(failed.size(), 0);
        client.shutdown();
    }
    void startupFailureTerminatesQueuedRequest()
    {
        TestVoiceBus bus;
        AssistantVoiceRuntime runtime(&bus, {"missing-python", {}, {}, 1000});
        bus.publish(PluginEvents::AssistantVoiceSpeak, {{"ownerId", "test"}, {"requestId", "missing"}, {"text", "hello"}});
        QVERIFY(bus.events.last().payload.value("state") == "error");
        QCOMPARE(bus.events.last().payload.value("pendingCount").toInt(), 0);
    }
    void deadlineTerminatesInferenceAndCanRestart()
    {
        QTemporaryDir directory;
        auto config = fixtureConfig(directory.path()); config.timeoutMs = 50;
        VoiceMcpClient client(config);
        QSignalSpy initialized(&client, &VoiceMcpClient::initialized), failed(&client, &VoiceMcpClient::failed);
        client.start(); QTRY_COMPARE(initialized.size(), 1);
        QVERIFY(client.synthesize("delay", "deadline"));
        QTRY_COMPARE(failed.size(), 1); QVERIFY(failed.first().at(1).toString().contains(QStringLiteral("超时")));
        client.start(); QTRY_COMPARE(initialized.size(), 2);
    }
    void hostRejectsOutOfOrderAndEscapedAudioWithoutPlayback()
    {
        QTemporaryDir directory;
        for (const auto& text : {QString("out-of-order"), QString("outside")}) {
            TestVoiceBus bus;
            auto config = fixtureConfig(directory.path());
            if (text == "outside") { QDir().mkpath(directory.filePath("allowed")); config.outputDirectory = directory.filePath("allowed"); }
            AssistantVoiceRuntime runtime(&bus, config);
            bus.publish(PluginEvents::AssistantVoiceSpeak, {{"ownerId", "test"}, {"requestId", "invalid"}, {"text", text}});
            auto failed = [&bus] {
                for (const auto& event : bus.events) if (event.payload.value("state") == "error") return true;
                return false;
            };
            QTRY_VERIFY(failed());
            for (const auto& event : bus.events) QVERIFY(event.payload.value("state") != "playing");
        }
    }
    void ownerCancellationClearsQueueAndIgnoresLateSegments()
    {
        QTemporaryDir directory; TestVoiceBus bus;
        AssistantVoiceRuntime runtime(&bus, fixtureConfig(directory.path()));
        bus.publish(PluginEvents::AssistantVoiceSpeak, {{"ownerId", "test"}, {"requestId", "active"}, {"text", "delay"}});
        bus.publish(PluginEvents::AssistantVoiceSpeak, {{"ownerId", "test"}, {"requestId", "queued"}, {"text", "delay"}});
        auto generating = [&bus] {
            for (const auto& event : bus.events) if (event.payload.value("state") == "synthesizing") return true;
            return false;
        };
        QTRY_VERIFY(generating());
        bus.publish(PluginEvents::AssistantVoiceCancel, {{"ownerId", "test"}});
        QCOMPARE(bus.events.last().payload.value("pendingCount").toInt(), 0);
        int cancelled = 0;
        for (const auto& event : bus.events) if (event.payload.value("state") == "cancelled" &&
            !event.payload.value("requestId").toString().isEmpty()) ++cancelled;
        QCOMPARE(cancelled, 2);
        QTest::qWait(400);
        for (const auto& event : bus.events) QVERIFY(event.payload.value("state") != "playing");
    }
    void liveSynthesisAndPlayback()
    {
        if (qEnvironmentVariable("QTMUSIC_VOICE_LIVE") != "1") QSKIP("Set QTMUSIC_VOICE_LIVE=1 for real CUDA/audio acceptance.");
        TestVoiceBus bus;
        AssistantVoiceRuntime runtime(&bus);
        bus.publish(PluginEvents::AssistantVoiceSpeak, {{"ownerId", "acceptance"}, {"requestId", "host_live_acceptance"},
            {"text", QStringLiteral("你好呀，我是小汐。语音系统已经准备好啦。")}, {"volume", .65}});
        auto terminal = [&bus] {
            for (const auto& event : bus.events) if (event.type == PluginEvents::AssistantVoiceStatus &&
                (event.payload.value("state") == "completed" || event.payload.value("state") == "error")) return event.payload;
            return QVariantMap{};
        };
        QTRY_VERIFY_WITH_TIMEOUT(!terminal().isEmpty(), 180000);
        QCOMPARE(terminal().value("state").toString(), QString("completed"));
        bool playing = false;
        for (const auto& event : bus.events) playing |= event.payload.value("state") == "playing";
        QVERIFY(playing);
    }
};
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().contains("--mcp-fixture")) return fixture(app.arguments());
    AssistantVoiceTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_assistantvoice.moc"

#include "music_commands/musiccommandparser.h"
#include <QTest>
class MusicCommandParserTest : public QObject {
    Q_OBJECT
private slots:
    void applicationControls() {
        MusicCommandRequest request;
        QString error;
        for (const auto& value : QStringList{"/next", "/previous", "/server.status",
                 "/volume.set {\"value\":0}", "/volume.set {\"value\":100}",
                 "/mute.set {\"muted\":false}", "/mode.set {\"mode\":\"repeat-one\"}",
                 "/app.open {\"page\":\"settings\"}"})
            QVERIFY2(parseCommandLine(value, &request, &error), qPrintable(value + " " + error));
        for (const auto& value : QStringList{"/volume.set {\"value\":101}",
                 "/volume.set {\"value\":-1}", "/volume.set {\"value\":12.5}",
                 "/mute.set {\"muted\":1}", "/mute.set {\"muted\":\"false\"}",
                 "/mode.set {\"mode\":\"unknown\"}", "/app.open {\"page\":\"file:///secret\"}",
                 "/next {\"source\":\"x\"}", "/server.status {\"token\":\"x\"}"})
            QVERIFY2(!parseCommandLine(value, &request, &error), qPrintable(value));
    }
    void videoCommands() {
        MusicCommandRequest request;
        QString error;
        QVERIFY2(parseCommandLine(QStringLiteral("/video.play {\"source\":\"C:/MV/中文 视频.mp4\"}"), &request, &error), qPrintable(error));
        QCOMPARE(request.command, QString("video.play"));
        QCOMPARE(request.arguments.value("source").toString(), QStringLiteral("C:/MV/中文 视频.mp4"));
        for (const auto& command : {"/video.open", "/video.pause", "/video.resume", "/video.stop", "/video.status"})
            QVERIFY2(parseCommandLine(command, &request, &error), qPrintable(error));
        QVERIFY(!parseCommandLine("/video.play {}", &request, &error));
        QVERIFY(!parseCommandLine("/video.play {\"source\":12}", &request, &error));
        QVERIFY(!parseCommandLine("/video.pause {\"source\":\"x\"}", &request, &error));
    }
    void valid() {
        MusicCommandRequest request;
        request.requestId = "do-not-preserve";
        QString error;
        QVERIFY2(parseCommandLine(QStringLiteral(" /status {} "), &request, &error), qPrintable(error));
        QCOMPARE(request.command, QStringLiteral("status"));
        QVERIFY(request.arguments.isEmpty());
        QVERIFY(request.requestId.isEmpty());
        QVERIFY(parseCommandLine(QStringLiteral("/help"), &request, &error));
    }
    void rejectsMalformed_data() {
        QTest::addColumn<QString>("text");
        for (const auto& value : QStringList{"", "status", "/Status", "/status []",
             "/status {} && whoami", "/status\n/help", "/status\r", "/status{}", "/unknown",
             "/status {\"x\":1}", "/status {\"requestId\":\"injected\"}", "/status {\"歌名\":\"夜晚\"}"})
            QTest::newRow(qPrintable(value)) << value;
        QTest::newRow("size-limit") << QString(9000, QChar('a'));
    }
    void rejectsMalformed() {
        QFETCH(QString, text);
        MusicCommandRequest request;
        request.command = "old";
        QString error;
        QVERIFY(!parseCommandLine(text, &request, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(request.command.isEmpty());
    }
};
QTEST_GUILESS_MAIN(MusicCommandParserTest)
#include "tst_musiccommandparser.moc"

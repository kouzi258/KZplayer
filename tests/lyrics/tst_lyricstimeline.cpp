#include "lyricstimeline.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

namespace {
QString writeFile(const QString& path, const QByteArray& contents)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return {};
    if (file.write(contents) != contents.size()) return {};
    return path;
}
}

class LyricsTimelineTest final : public QObject
{
    Q_OBJECT

private slots:
    void inlineMarkersAreLocalToEachLine()
    {
        QTemporaryDir dir;
        const auto path =
            writeFile(dir.filePath("mixed.lrc"),
                      QStringLiteral("[00:01.00][00:08.00]<00:01.25>窗<00:01.6>边<00:02.700> 🌌<00:03.00>\n"
                                     "[00:01]At the window\n[00:04]普通歌词\n"
                                     "[00:06]早<00:06.25>晨\n[offset:+150]\n")
                          .toUtf8());
        LyricsTimeline t;
        QVERIFY(t.parseFile(path));
        QCOMPARE(t.lineAt(0), QStringLiteral("窗边 🌌\nAt the window"));
        const auto a = t.wordsAt(0);
        QCOMPARE(a.size(), 3);
        QCOMPARE(a[0].startMs, 1400);
        QCOMPARE(a[0].endMs, 1750);
        QCOMPARE(a[1].startMs, 1750);
        QCOMPARE(a[1].endMs, 2850);
        QCOMPARE(a.last().offset + a.last().length, QStringLiteral("窗边 🌌").size());
        QCOMPARE(lyricCursorAt(a, 1300).to, 0);
        QCOMPARE(lyricCursorAt(a, 1575).fraction, .5);
        QCOMPARE(lyricCursorAt(a, 1750).from, 1);
        QCOMPARE(lyricCursorAt(a, 3600).fraction, 1.);
        QVERIFY(t.wordsAt(1).isEmpty());
        QCOMPARE(t.lineAt(1), QStringLiteral("普通歌词"));
        QCOMPARE(t.wordsAt(2).size(), 2);
        QCOMPARE(t.wordsAt(2).last().endMs, 8150);
        QCOMPARE(t.wordsAt(3).size(), 3);
        QCOMPARE(t.wordsAt(3).first().startMs, 8400);
        QCOMPARE(t.wordsAt(3).last().endMs, 10150);
        QVERIFY(t.wordsAt(-1).isEmpty());
        t.clear();
        QVERIFY(t.wordsAt(0).isEmpty());
    }

    void damagedTimingDoesNotLeakTagsOrDamageNeighbors()
    {
        QTemporaryDir dir;
        LyricsTimeline t;
        QVERIFY(t.parseFile(writeFile(dir.filePath("broken.lrc"),
                                      "[00:02]<00:02.00>one <00:02.80>two<00:02.30>!\n"
                                      "[00:04]<00:04>north <00:70.90>star\n"
                                      "[00:06]echo <soft>\n"
                                      "[00:08]A[00:08.50]B[00:09]\n"
                                      "[00:10.00]clear\n[00:10.00]<00:10.00>cl<00:10.25>ear<00:11.00>\n"
                                      "[00:12]\n[offset:-100]\n")));
        QCOMPARE(t.lineAt(0), QStringLiteral("one two!"));
        QVERIFY(t.wordsAt(0).isEmpty());
        QCOMPARE(t.lineAt(1), QStringLiteral("north star"));
        QVERIFY(t.wordsAt(1).isEmpty());
        QCOMPARE(t.lineAt(2), QStringLiteral("echo <soft>"));
        QCOMPARE(t.lineAt(3), QStringLiteral("AB"));
        QCOMPARE(t.wordsAt(3).size(), 2);
        QCOMPARE(t.wordsAt(3).last().startMs, 8400);
        QCOMPARE(t.lineAt(4), QStringLiteral("clear"));
        QCOMPARE(t.wordsAt(4).size(), 2);
        QVERIFY(t.lineAt(5).isEmpty());
    }

    void plainYrcKeepsGapsAndCanBeFoundNextToAudio()
    {
        QTemporaryDir dir;
        const auto media = writeFile(dir.filePath("evening.flac"), "placeholder");
        const auto path =
            writeFile(dir.filePath("evening.yrc"), "[1000,2400](1200,200,0)A(1900,800,0)BC(2800,600,0)D\n"
                                                   "[3800,1200](3800,200,0)E(4100,0,0)F\n");
        LyricsTimeline t;
        QVERIFY(t.parseFile(path));
        QCOMPARE(t.lineAt(0), QStringLiteral("ABCD"));
        const auto words = t.wordsAt(0);
        QCOMPARE(words.size(), 3);
        QCOMPARE(lyricCursorAt(words, 1199).to, 0);
        QCOMPARE(lyricCursorAt(words, 1799).to, 1);
        QCOMPARE(lyricCursorAt(words, 1799).fraction, 1.);
        QCOMPARE(lyricCursorAt(words, 2300).fraction, .5);
        QCOMPARE(lyricCursorAt(words, 2300).to, 3);
        QCOMPARE(lyricCursorAt(words, 1350).fraction, .75);
        QCOMPARE(t.lineAt(1), QStringLiteral("EF"));
        QVERIFY(t.wordsAt(1).isEmpty());
        QCOMPARE(LyricsTimeline::findLocalFile(media, {}, {}, {}), path);
    }

    void timedSidecarWinsOverPlainSiblingUnlessExplicitlyChosen()
    {
        QTemporaryDir directory;
        const auto track = writeFile(directory.filePath("shore.mp3"), "placeholder");
        const auto lrc = writeFile(directory.filePath("shore.lrc"), "[00:01]AB\n[00:01]translation\n");
        const auto yrc =
            writeFile(directory.filePath("shore.yrc"), "[1000,1000](1000,250,0)A(1250,750,0)B\n");
        LyricsTimeline t;
        QVERIFY(t.loadForTrack(track, {}, {}, {}));
        QCOMPARE(t.wordsAt(0).size(), 2);
        QCOMPARE(t.lineAt(0), QStringLiteral("AB\ntranslation"));
        QVERIFY(t.hasWordTiming());
        QVERIFY(t.loadForTrack(track, lrc, {}, {}));
        QVERIFY(!t.hasWordTiming());
        QVERIFY(t.wordsAt(0).isEmpty());
        QVERIFY(t.loadForTrack(track, yrc, {}, {}));
        QCOMPARE(t.wordsAt(0).size(), 2);
        QVERIFY(!writeFile(yrc, "[0,1000](1,0,0)broken").isEmpty());
        QVERIFY(t.loadForTrack(track, {}, {}, {}));
        QCOMPARE(t.lineAt(0), QStringLiteral("AB\ntranslation"));
        QVERIFY(t.wordsAt(0).isEmpty());
        QVERIFY(!t.loadForTrack("", {}, {}, {}));
        QVERIFY(!t.hasWordTiming());
        QVERIFY(t.isEmpty());
    }

    void malformedMarksFallBackWithoutBreakingUnicodeOrLineEndings()
    {
        QTemporaryDir dir;
        LyricsTimeline t;
        const auto text = QStringLiteral("[00:01]a<00:wrong>b\r[00:03]<00:03>e<00:03.5>\u0301cho\r"
                                         "[00:05]<00:05>星<00:05.25>光<00:06>\r[00:10]last\r");
        QVERIFY(t.parseFile(writeFile(dir.filePath("mixed.lrc"), text.toUtf8())));
        QCOMPARE(t.lineAt(0), QStringLiteral("ab"));
        QVERIFY(t.wordsAt(0).isEmpty());
        QCOMPARE(t.lineAt(1), QStringLiteral("e\u0301cho"));
        QVERIFY(t.wordsAt(1).isEmpty());
        QCOMPARE(t.lineAt(2), QStringLiteral("星光"));
        QCOMPARE(t.wordsAt(2).size(), 2);
        QCOMPARE(t.lineAt(3), QStringLiteral("last"));
    }

    void parsesBilingualMultiTimestampAndOffset()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = writeFile(directory.filePath("song.lrc"),
            QByteArray("[ar:Band]\n[offset:+250]\n"
                       "[00:01.00][00:03.00]Hello\n"
                       "[00:01.00]你好\n"
                       "[00:02.50]\n"
                       "[00:03.00]Hello\n"));
        QVERIFY(!path.isEmpty());

        LyricsTimeline timeline;
        QVERIFY(timeline.parseFile(path));
        QCOMPARE(timeline.currentLineIndex(1249), -1);
        QCOMPARE(timeline.currentLineIndex(1250), 0);
        QCOMPARE(timeline.timeAt(0), 1250);
        QCOMPARE(timeline.lineAt(0), QStringLiteral("Hello\n你好"));
        QCOMPARE(timeline.currentLineIndex(2750), 1);
        QCOMPARE(timeline.lineAt(1), QString());
        QCOMPARE(timeline.currentLineIndex(3250), 2);
        QCOMPARE(timeline.lineAt(2), QStringLiteral("Hello"));
        QCOMPARE(timeline.timeAt(-1), -1);
        QCOMPARE(timeline.timeAt(3), -1);
        QCOMPARE(timeline.currentLineIndex(1250), 0);

        timeline.clear();
        QVERIFY(timeline.isEmpty());
        QCOMPARE(timeline.currentLineIndex(9999), -1);
    }

    void resolvesExplicitAndTitleArtistSidecars()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString media = writeFile(directory.filePath("Aaron Smith&Luvli - Dancin.mp3"), "music");
        const QString exact = writeFile(directory.filePath("Aaron Smith&Luvli - Dancin.lrc"), "[00:01]Exact");
        const QString hint = writeFile(directory.filePath("override.lrc"), "[00:01]Hint");
        QVERIFY(!media.isEmpty() && !exact.isEmpty() && !hint.isEmpty());

        QCOMPARE(LyricsTimeline::findLocalFile(media, hint, "Dancin", "Aaron Smith&Luvli"), hint);
        QCOMPARE(LyricsTimeline::findLocalFile(media, QUrl::fromLocalFile(hint).toString(),
                                              "Dancin", "Aaron Smith&Luvli"), hint);
        QCOMPARE(LyricsTimeline::findLocalFile(media, QString(), "Dancin", "Aaron Smith&Luvli"), exact);
        QVERIFY(QFile::remove(exact));
        const QString alternate = writeFile(directory.filePath(
            "Dancin - Aaron Smith&Luvli - Aaron Smith&Luvli.lrc"), "[00:01]Alternate");
        QVERIFY(!alternate.isEmpty());
        QCOMPARE(LyricsTimeline::findLocalFile(media, "https://example.test/lyrics.lrc",
                                              "Dancin", "Aaron Smith&Luvli"), alternate);
    }

    void avoidsAmbiguousSidecars()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString media = writeFile(directory.filePath("track.mp3"), "music");
        QVERIFY(!media.isEmpty());
        QVERIFY(!writeFile(directory.filePath("Dancin - Aaron Smith.lrc"), "[00:01]One").isEmpty());
        QVERIFY(!writeFile(directory.filePath("Aaron Smith - Dancin.lrc"), "[00:01]Two").isEmpty());
        QVERIFY(LyricsTimeline::findLocalFile(media, {}, "Dancin", "Aaron Smith").isEmpty());
    }

    void dottedPathsKeepTheOrdinaryAndTimedPair()
    {
        QTemporaryDir directory;
        QVERIFY(QDir(directory.path()).mkdir("mix.mp3"));
        const auto name = directory.filePath("mix.mp3/song.flac.live");
        const auto media = writeFile(name + ".OPUS", "fixture");
        const auto ordinary = writeFile(name + ".lrc", "[00:01]AB\n");
        const auto timed = writeFile(name + ".yrc", "[1000,800](1000,400,0)A(1400,400,0)B\n");
        QVERIFY(!media.isEmpty() && !ordinary.isEmpty() && !timed.isEmpty());
        QCOMPARE(LyricsTimeline::findLocalFile(media, {}, {}, {}), ordinary);
        LyricsTimeline timeline;
        QVERIFY(timeline.loadForTrack(media, {}, {}, {}));
        QVERIFY(timeline.hasWordTiming());
        QVERIFY(timeline.loadForTrack(media, ordinary, {}, {}));
        QVERIFY(!timeline.hasWordTiming());
        QVERIFY(QFile::remove(ordinary));
        QCOMPARE(LyricsTimeline::findLocalFile(media, {}, {}, {}), timed);
    }

    void decodesUtf16Lyrics()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QByteArray bytes("\xFF\xFE", 2);
        const QString source = QStringLiteral("[00:01.00]你好\n");
        for (QChar character : source) {
            const ushort value = character.unicode();
            bytes.append(char(value & 0xff));
            bytes.append(char(value >> 8));
        }
        const QString path = writeFile(directory.filePath("utf16.lrc"), bytes);
        QVERIFY(!path.isEmpty());
        LyricsTimeline timeline;
        QVERIFY(timeline.parseFile(path));
        QCOMPARE(timeline.lineAt(0), QStringLiteral("你好"));
    }

#ifdef Q_OS_WIN
    void decodesLegacyGbkLyrics()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = writeFile(directory.filePath("legacy.lrc"),
                                       QByteArray("[00:01.00]\xC4\xE3\xBA\xC3\n"));
        QVERIFY(!path.isEmpty());
        LyricsTimeline timeline;
        QVERIFY(timeline.parseFile(path));
        QCOMPARE(timeline.lineAt(0), QStringLiteral("你好"));
    }
#endif
};

QTEST_GUILESS_MAIN(LyricsTimelineTest)
#include "tst_lyricstimeline.moc"

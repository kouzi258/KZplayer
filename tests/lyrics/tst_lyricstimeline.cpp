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

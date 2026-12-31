#include "vlcplaybackbackend.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QtTest>

#include <memory>

class VlcPlaybackEndTest final : public QObject
{
    Q_OBJECT

private slots:
    void reportsTwoConsecutiveMediaEnds();
};

namespace
{
QString shortWavePath(const QString& directory)
{
    const QString path = QDir(directory).filePath(
        QStringLiteral("QtMusicVlcPlaybackEndTest.wav"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    QDataStream stream(&file);
    stream.setByteOrder(QDataStream::LittleEndian);
    const quint32 pcmBytes = 8000 * 2;
    stream.writeRawData("RIFF", 4);
    stream << quint32(36 + pcmBytes);
    stream.writeRawData("WAVEfmt ", 8);
    stream << quint32(16) << quint16(1) << quint16(1);
    stream << quint32(8000) << quint32(16000);
    stream << quint16(2) << quint16(16);
    stream.writeRawData("data", 4);
    stream << pcmBytes;
    const QByteArray silence(pcmBytes, '\0');
    if (file.write(silence) != qint64(pcmBytes))
        return {};
    return path;
}
}

void VlcPlaybackEndTest::reportsTwoConsecutiveMediaEnds()
{
    // Keep this tiny fixture in the build directory: VLC can hold its Windows
    // file handle briefly after EndReached, delaying temporary-dir removal.
    const QString path = shortWavePath(QCoreApplication::applicationDirPath());
    QVERIFY(!path.isEmpty());

    qputenv("VLC_PLUGIN_PATH",
            QDir(QCoreApplication::applicationDirPath())
                .filePath(QStringLiteral("plugins")).toUtf8());
    qputenv("VLC_AOUT", "dummy");
    auto backend = std::make_unique<VlcPlaybackBackend>();
    backend->setVolume(0);
    QSignalSpy ended(backend.get(), &IPlaybackBackend::mediaEnded);
    QSignalSpy errors(backend.get(), &IPlaybackBackend::errorOccurred);
    PlayableMedia media;
    media.mediaId = QStringLiteral("short-wav");
    media.playbackUrl = QUrl::fromLocalFile(path);

    for (quint64 session = 1; session <= 2; ++session)
    {
        QElapsedTimer timer;
        timer.start();
        QVERIFY(backend->open(session, media));
        qInfo() << "VLC session" << session << "open ms" << timer.elapsed();
        if (session == 1) {
            QVERIFY(!backend->setPlaybackRate(0.0));
            QVERIFY(backend->setPlaybackRate(1.5));
        }
        backend->play();
        QCOMPARE(backend->playbackRate(), 1.5);
        qInfo() << "VLC session" << session << "play call ms" << timer.elapsed();
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), int(session), 10000);
        qInfo() << "VLC session" << session << "ended ms" << timer.elapsed();
        QCOMPARE(ended.last().first().toULongLong(), session);
        QCOMPARE(errors.size(), 0);
    }
    QElapsedTimer cleanupTimer;
    cleanupTimer.start();
    backend.reset();
    qInfo() << "VLC backend destruction ms" << cleanupTimer.elapsed();
}

QTEST_GUILESS_MAIN(VlcPlaybackEndTest)
#include "tst_vlcplaybackendend.moc"

#include "commonpage.h"
#include "library_core/libraryprojectionadapter.h"
#include "listitembox.h"
#include "phoneplaybackbridge.h"
#include "playbackcoordinator.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFontDatabase>
#include <QJsonArray>
#include <QLabel>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>

namespace {
Music song(int number, bool liked = false)
{
    Music track;
    const QString name = QStringLiteral("track-%1").arg(number);
    track.setMusicId(name);
    track.setMusicName(name);
    track.setMusicSinger(QStringLiteral("Artist"));
    track.setMusicAlbum(QStringLiteral("Album"));
    track.setMusicDuration(187000);
    track.setMusicUrl(QUrl::fromLocalFile(QStringLiteral("C:/sample/%1.mp3").arg(name)));
    track.setSourcePresence(true, false);
    track.setIsLike(liked);
    return track;
}

MusicList songs(int count, int favorite = -1)
{
    MusicList list;
    for (int i = 0; i < count; ++i)
        list.append(song(i, i == favorite));
    return list;
}
}

class LibraryViewsTest final : public QObject
{
    Q_OBJECT
    static ListItemBox* visibleRow(CommonPage& page, const QString& id)
    {
        for (auto* row : page.findChildren<ListItemBox*>()) {
            auto* label = row->findChild<QLabel*>("trackRowTitle");
            if (label && row->isVisible() && label->text() == id) return row;
        }
        return nullptr;
    }

private slots:
    void initTestCase()
    {
#ifdef Q_OS_WIN
        QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + "/Fonts/msyh.ttc");
#endif
    }

    void lyricPathChangesOnlyTheLastFileSuffix()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        Music track;
        for (const auto& suffix : {"mp3", "FLAC", "MpGa", "opus", "m4a", "wav"}) {
            const QString base = directory.filePath(QStringLiteral("mix.mp3/EP.flac.02"));
            track.setMusicUrl(QUrl::fromLocalFile(base + "." + suffix));
            QCOMPARE(track.getLrcFilePath(), base + ".lrc");
        }
        track.setMusicUrl(QUrl::fromLocalFile("my.flac/album.03.MP3"));
        QCOMPARE(track.getLrcFilePath(), QStringLiteral("my.flac/album.03.lrc"));
        track.setMusicUrl(QUrl::fromLocalFile("relative.flac"));
        QCOMPARE(track.getLrcFilePath(), QStringLiteral("relative.lrc"));
        track.setMusicUrl(QUrl("https://example.test/song.mp3"));
        QVERIFY(track.getLrcFilePath().isEmpty());
    }

    void favoriteRefreshPreservesPositionAndSelection()
    {
        CommonPage page;
        page.setMusicListType(LOCAL_PAGE);
        page.resize(900, 580);
        auto tracks = songs(120);
        page.reFresh(tracks);
        page.show();
        auto* view = page.findChild<QAbstractItemView*>("libraryMusicList");
        QVERIFY(view);
        QTRY_VERIFY(view->verticalScrollBar()->maximum() > 0);
        const auto selected = view->model()->index(83, 0);
        view->setCurrentIndex(selected);
        view->scrollTo(selected, QAbstractItemView::PositionAtCenter);
        QCoreApplication::processEvents();
        const int top = view->verticalScrollBar()->value();
        QVERIFY(top > 0);

        auto changed = songs(120, 83);
        page.reFresh(changed);
        QCoreApplication::processEvents();
        QCOMPARE(view->currentIndex().row(), 83);
        QCOMPARE(view->verticalScrollBar()->value(), top);
        QCOMPARE(page.getMusicIdByIndex(83), QStringLiteral("track-83"));
        auto visible = page.visibleMusicList();
        QCOMPARE(visible.end() - visible.begin(), 120);
        QVERIFY((visible.begin() + 83)->getIsLike());
    }

    void recycledRowsActOnTheVisibleSong()
    {
        CommonPage page;
        page.setMusicListType(LOCAL_PAGE);
        page.resize(900, 580);
        auto tracks = songs(5000, 4999);
        page.setMvAssets({QStringLiteral("track-4999")});
        page.reFresh(tracks);
        page.show();
        auto* view = page.findChild<QAbstractItemView*>("libraryMusicList");
        QVERIFY(view);
        QTRY_VERIFY(view->verticalScrollBar()->maximum() > 0);
        QCOMPARE(view->model()->rowCount(), 5000);
        QSignalSpy favorites(&page, &CommonPage::updataLikeMusic);
        QSignalSpy playlists(&page, &CommonPage::addToPlaylistRequested);
        QSignalSpy videos(&page, &CommonPage::mvRequested);
        QSignalSpy play(&page, &CommonPage::playMusicByIndex);
        for (int number : {0, 4999, 1500, 317, 0, 4999}) {
            const auto index = view->model()->index(number, 0);
            view->scrollTo(index, QAbstractItemView::PositionAtCenter);
            const auto id = QStringLiteral("track-%1").arg(number);
            QTRY_VERIFY(visibleRow(page, id));
            auto* row = visibleRow(page, id);
            QCOMPARE(view->indexAt(row->mapTo(view->viewport(), row->rect().center())).row(), number);
            auto* mv = row->findChild<QPushButton*>("musicMvButton");
            QVERIFY(mv);
            QCOMPARE(mv->isVisible(), number == 4999);
            if (mv->isVisible()) {
                QTest::mouseClick(mv, Qt::LeftButton);
                QCOMPARE(videos.count(), 1);
                QCOMPARE(videos.takeFirst().at(0).toString(), id);
            }
            for (auto* button : row->findChildren<QPushButton*>()) {
                if (button->toolTip() == QStringLiteral("添加到歌单"))
                    QTest::mouseClick(button, Qt::LeftButton);
                if (button->toolTip() == QStringLiteral("收藏"))
                    QTest::mouseClick(button, Qt::LeftButton);
            }
            QCOMPARE(playlists.count(), 1);
            QCOMPARE(playlists.takeFirst().at(0).toString(), id);
            QCOMPARE(favorites.count(), 1);
            const auto change = favorites.takeFirst();
            QCOMPARE(change.at(0).toBool(), number != 4999);
            QCOMPARE(change.at(1).toString(), id);
            QVERIFY(page.findChildren<ListItemBox*>().size() < 16);
        }
        auto* title = visibleRow(page, "track-4999")->findChild<QLabel*>("trackRowTitle");
        QTest::mouseClick(title, Qt::LeftButton);
        QTest::mouseDClick(title, Qt::LeftButton);
        QTRY_COMPARE(play.count(), 1);
        QCOMPARE(play.first().at(1).toInt(), 4999);
    }

    void phoneCanReadAcrossTheEntireLibraryWithoutATailPenalty()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MusicList tracks;
        const int count = 20000;
        for (int i = 0; i < count; ++i) {
            auto track = song(i);
            const auto path = dir.filePath(track.getMusicId() + ".mp3");
            if (i == 0 || i == count - 1) {
                QFile audio(path);
                QVERIFY(audio.open(QIODevice::WriteOnly));
                QCOMPARE(audio.write("fixture"), 7);
            }
            track.setMusicUrl(QUrl::fromLocalFile(path));
            tracks.append(track);
        }
        PhonePlaybackBridge bridge(tracks, nullptr, nullptr);
        auto list = [&](int offset) {
            return bridge.dispatch({{"op", "list"}, {"offset", offset}}).value("tracks").toArray();
        };
        // A first-page request must not hash all URLs on the GUI thread.
        QList<qint64> cold, warm;
        for (int i = 0; i < 5; ++i) {
            PhonePlaybackBridge fresh(tracks, nullptr, nullptr);
            const QJsonObject request{{"op", "list"}};
            QElapsedTimer timer;
            timer.start();
            const auto page = fresh.dispatch(request);
            cold << timer.nsecsElapsed();
            timer.restart();
            const auto repeated = fresh.dispatch(request);
            warm << timer.nsecsElapsed();
            QCOMPARE(page, repeated);
        }
        std::sort(cold.begin(), cold.end());
        std::sort(warm.begin(), warm.end());
        qInfo() << "First page in ns, median cold/warm:" << cold[2] << warm[2];
        QVERIFY2(cold[2] < warm[2] * 20 + 8000000, "Opening the first page rebuilds the full catalog");
        const auto first = list(0);
        const auto last = list(count - 1);
        QCOMPARE(first.size(), 80);
        QCOMPARE(last.size(), 1);
        const auto firstId = first.at(0).toObject().value("id").toString();
        const auto lastId = last.at(0).toObject().value("id").toString();
        const auto headPath = dir.filePath("track-0.mp3");
        const auto tailPath = dir.filePath("track-19999.mp3");
        QCOMPARE(bridge.localAudioPath(firstId), headPath);
        QCOMPARE(bridge.localAudioPath(lastId), tailPath);
        QList<qint64> head, tail;
        for (int i = 0; i < 9; ++i) {
            QElapsedTimer clock;
            clock.start();
            const auto headResult = bridge.localAudioPath(firstId);
            head << clock.nsecsElapsed();
            clock.restart();
            const auto tailResult = bridge.localAudioPath(lastId);
            tail << clock.nsecsElapsed();
            QCOMPARE(headResult, headPath);
            QCOMPARE(tailResult, tailPath);
        }
        std::sort(head.begin(), head.end());
        std::sort(tail.begin(), tail.end());
        // Relative guard with generous slack for virtual machines and filesystem jitter.
        qInfo() << "Repeated phone lookups in ns, median first/last:" << head[4] << tail[4];
        QVERIFY2(tail[4] < head[4] * 20 + 3000000, "Reading the last song repeatedly scans the entire library");
    }

    void phoneCatalogPaginatesOnlyLocalTracks()
    {
        auto tracks = songs(40);
        auto remote = song(91);
        remote.setMusicUrl(QUrl("https://example.invalid/stream.mp3"));
        tracks.append(remote);
        remote.setMusicUrl(QUrl("file://fileserver/share/other.mp3"));
        tracks.append(remote);
        for (int i = 40; i < 80; ++i) tracks.append(song(i));
        PhonePlaybackBridge bridge(tracks, nullptr, nullptr);
        auto page = [&](int offset) {
            return bridge.dispatch({{"op", "list"}, {"offset", offset}});
        };
        const auto exact = page(-1);
        const auto rows = exact.value("tracks").toArray();
        QCOMPARE(rows.size(), 80);
        QVERIFY(!exact.value("more").toBool());
        for (int i = 0; i < rows.size(); ++i) {
            const auto row = rows.at(i).toObject();
            const auto url = song(i).getMusicUrl();
            const auto expected = QCryptographicHash::hash(url.toEncoded(), QCryptographicHash::Sha256);
            QCOMPARE(row.value("id").toString(), QString::fromLatin1(expected.toHex()));
            QCOMPARE(row.value("title").toString(), song(i).getMusicName());
        }
        tracks.append(song(80));
        QVERIFY(page(0).value("more").toBool());
        const auto last = page(80);
        QCOMPARE(last.value("tracks").toArray().size(), 1);
        QCOMPARE(last.value("tracks").toArray().first().toObject().value("title").toString(), "track-80");
        QVERIFY(!last.value("more").toBool());
        QVERIFY(page(81).value("tracks").toArray().isEmpty());
        QVERIFY(page(2000000000).value("tracks").toArray().isEmpty());
    }

    void phoneCatalogTracksReplacementAndChecksFilesOnEveryRead()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString oldPath = dir.filePath("old.mp3");
        const QString newPath = dir.filePath(QStringLiteral("新 音频.FLAC"));
        const QString badPath = dir.filePath("unsupported.txt");
        for (const auto& path : {oldPath, newPath, badPath}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write("control"), 7);
        }
        auto track = song(0);
        track.setMusicUrl(QUrl::fromLocalFile(oldPath));
        MusicList tracks;
        tracks.append(track);
        PhonePlaybackBridge bridge(tracks, nullptr, nullptr);
        auto first = [&] {
            return bridge.dispatch({{"op", "list"}}).value("tracks").toArray().first().toObject();
        };
        const auto oldId = first().value("id").toString();
        QCOMPARE(bridge.localAudioPath(oldId), oldPath);
        const auto previous = tracks;
        const auto version = tracks.catalogRevision();
        QVERIFY(tracks.setLiked("track-0", true));
        QCOMPARE(tracks.catalogRevision(), version);
        QVERIFY(!previous.at(0).getIsLike());
        QCOMPARE(bridge.localAudioPath(oldId), oldPath);

        // The same number of entries and the same asset ID can point to a different file.
        MusicList replacement;
        track.setMusicUrl(QUrl::fromLocalFile(newPath));
        replacement.append(track);
        tracks = replacement;
        QVERIFY(bridge.localAudioPath(oldId).isEmpty());
        const auto newId = first().value("id").toString();
        QVERIFY(newId != oldId);
        QCOMPARE(bridge.localAudioPath(newId), newPath);
        QVERIFY(QFile::remove(newPath));
        QVERIFY(bridge.localAudioPath(newId).isEmpty());
        QVERIFY(QFile::copy(oldPath, newPath));
        QCOMPARE(bridge.localAudioPath(newId), newPath);

        track.setMusicName("edited");
        track.setMusicUrl(QUrl::fromLocalFile(badPath));
        tracks.upsert(track);
        QVERIFY(bridge.localAudioPath(newId).isEmpty());
        QCOMPARE(first().value("title").toString(), "edited");
        QVERIFY(bridge.localAudioPath(first().value("id").toString()).isEmpty());
        tracks = previous;
        QCOMPARE(bridge.localAudioPath(oldId), oldPath);
        tracks.clear();
        QVERIFY(bridge.localAudioPath(oldId).isEmpty());
        QVERIFY(bridge.dispatch({{"op", "list"}}).value("tracks").toArray().isEmpty());
        tracks.append(track);
        QVERIFY(bridge.localAudioPath(oldId).isEmpty());
    }

    void mergedSourcesAndReorderedHistoryKeepTheirIdentity()
    {
        LibraryTrack server;
        server.assetId = "one";
        server.entryId = "remote";
        server.hasServerSource = true;
        server.sourceUrl = QUrl("https://example.invalid/one.mp3");
        server.downloadUrl = server.sourceUrl;
        LibraryTrack local;
        local.assetId = "one";
        local.entryId = "local";
        local.hasLocalSource = true;
        local.downloadComplete = true;
        local.sourceUrl = song(1).getMusicUrl();
        for (bool localFirst : {false, true}) {
            const auto merged = LibraryProjectionAdapter::toMusicList(
                localFirst ? QList<LibraryTrack>{local, server} : QList<LibraryTrack>{server, local});
            QCOMPARE(merged.size(), 1);
            auto found = merged.findMusicByMusicId("one");
            QVERIFY(found != merged.end());
            QVERIFY(found->hasLocalSource() && found->hasServerSource() && found->isDownloadComplete());
            QCOMPARE(found->getLibraryEntryId(), local.entryId);
            QCOMPARE(found->getMusicUrl(), local.sourceUrl);
            QCOMPARE(found->getDownloadUrl(), server.downloadUrl.toString());
        }

        auto history = songs(4);
        history.touchHistory(history.at(1));
        history.touchHistory(history.at(0));
        QCOMPARE(history.size(), 4);
        QCOMPARE(history.findMusicByMusicId("track-0") - history.begin(), 3);
        QCOMPARE(history.findMusicByMusicId("track-1") - history.begin(), 2);
        QCOMPARE(history.findMusicByMusicId("track-2") - history.begin(), 0);
        QCOMPARE(history.findMusicByMusicId("track-3") - history.begin(), 1);
        history.append(song(2));
        QVERIFY(history.setLiked("track-2", true));
        QVERIFY(history.at(0).getIsLike());
        QVERIFY(!history.at(4).getIsLike());
    }

    void favoriteButtonWaitsForConfirmationAndChangesOnlyOneRow()
    {
        CommonPage page;
        page.setMusicListType(LOCAL_PAGE);
        page.resize(900, 560);
        page.reFresh(songs(600));
        page.show();
        auto* view = page.findChild<QAbstractItemView*>("libraryMusicList");
        QVERIFY(view);
        QTRY_VERIFY(visibleRow(page, "track-1"));
        auto* row = visibleRow(page, "track-1");
        QPushButton* button = nullptr;
        for (auto* b : row->findChildren<QPushButton*>())
            if (b->toolTip() == QStringLiteral("收藏")) button = b;
        QVERIFY(button);
        QSignalSpy requested(&page, &CommonPage::updataLikeMusic);
        QSignalSpy changed(view->model(), &QAbstractItemModel::dataChanged);
        QSignalSpy reset(view->model(), &QAbstractItemModel::modelReset);
        // A failed save does not change the icon or invert the next request.
        QTest::mouseClick(button, Qt::LeftButton);
        QTest::mouseClick(button, Qt::LeftButton);
        QCOMPARE(requested.size(), 2);
        QVERIFY(requested.at(0).at(0).toBool());
        QVERIFY(requested.at(1).at(0).toBool());
        QCOMPARE(changed.size(), 0);
        QVERIFY(!page.visibleMusicList().at(1).getIsLike());

        page.updateFavorite("track-1", true);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(changed.first().at(0).value<QModelIndex>().row(), 1);
        QCOMPARE(changed.first().at(1).value<QModelIndex>().row(), 1);
        QCOMPARE(reset.size(), 0);
        QVERIFY(page.visibleMusicList().at(1).getIsLike());
        QTest::mouseClick(button, Qt::LeftButton);
        QCOMPARE(requested.size(), 3);
        QVERIFY(!requested.last().at(0).toBool());
    }

    void favoritesRemovalPreservesSourceFiltersAndPlaybackOrder()
    {
        CommonPage page;
        page.resize(900, 570);
        page.setMusicListType(LIKE_PAGE);
        MusicList tracks;
        for (int i = 0; i < 5; ++i) {
            auto track = song(i, i != 4);
            track.setSourcePresence(i != 1, i != 0);
            tracks.append(track);
        }
        page.reFresh(tracks);
        page.show();
        auto* view = page.findChild<QAbstractItemView*>("libraryMusicList");
        auto* filter = page.findChild<QComboBox*>();
        QVERIFY(view && filter);
        QCOMPARE(view->model()->rowCount(), 4);
        filter->setCurrentIndex(1);
        QTRY_VERIFY(visibleRow(page, "track-2"));
        QCOMPARE(view->model()->rowCount(), 3);
        QCOMPARE(page.getMusicIdByIndex(1), "track-2");
        QSignalSpy reset(view->model(), &QAbstractItemModel::modelReset);
        QSignalSpy removed(view->model(), &QAbstractItemModel::rowsRemoved);
        connect(&page, &CommonPage::updataLikeMusic, &page, [&](bool liked, const QString& id) {
            page.updateFavorite(id, liked);
        });
        auto* second = visibleRow(page, "track-2");
        for (auto* button : second->findChildren<QPushButton*>())
            if (button->toolTip() == QStringLiteral("收藏")) QTest::mouseClick(button, Qt::LeftButton);
        QCOMPARE(removed.count(), 1);
        QCOMPARE(reset.count(), 0);
        QCOMPARE(view->model()->rowCount(), 2);
        QCOMPARE(page.getMusicIdByIndex(1), "track-3");
        QTRY_VERIFY(visibleRow(page, "track-3"));
        QVERIFY(!visibleRow(page, "track-2"));
        filter->setCurrentIndex(2);
        auto queue = page.visibleMusicList();
        QCOMPARE(queue.size(), 2);
        QCOMPARE(queue.at(0).getMusicId(), "track-1");
        QCOMPARE(queue.at(1).getMusicId(), "track-3");
        page.updateFavorite("track-3", false);
        page.updateFavorite("track-1", false);
        QTRY_VERIFY(!view->isVisible());
        QCOMPARE(page.visibleMusicList().size(), 0);
        filter->setCurrentIndex(0);
        QTRY_VERIFY(visibleRow(page, "track-0"));
        QCOMPARE(view->model()->rowCount(), 1);
        QVERIFY(page.getMusicIdByIndex(-1).isEmpty());
        QVERIFY(page.getMusicIdByIndex(1).isEmpty());
    }

    void historyReorderKeepsVisibleAnchorAndSelectedSong()
    {
        CommonPage page;
        page.setMusicListType(HISTORY_PAGE);
        page.resize(930, 600);
        auto history = [](int from, int to) {
            MusicList tracks;
            for (int number = from; number < to; ++number) {
                auto track = song(number);
                track.setIsHistory(true);
                tracks.append(track);
            }
            tracks.append(song(9999)); // Local but not played.
            return tracks;
        };
        page.reFresh(history(100, 300));
        page.show();
        auto* view = page.findChild<QAbstractItemView*>("libraryMusicList");
        QVERIFY(view);
        QTRY_VERIFY(view->verticalScrollBar()->maximum() > 0);
        QCOMPARE(view->model()->rowCount(), 200);
        const auto selected = view->model()->index(194, 0);
        view->setCurrentIndex(selected);
        view->scrollTo(selected, QAbstractItemView::PositionAtCenter);
        view->verticalScrollBar()->setValue(view->verticalScrollBar()->value() + 7);
        QTRY_VERIFY(visibleRow(page, "track-294"));
        const auto oldY = view->visualRect(selected).y();
        for (int from : {0, 60, 90, 100, 50, 0, 70, 100}) {
            page.reFresh(history(from, 300));
            QCoreApplication::processEvents();
            QCOMPARE(view->currentIndex().row(), 294 - from);
            QCOMPARE(view->visualRect(view->currentIndex()).y(), oldY);
            QVERIFY(visibleRow(page, "track-294"));
            QVERIFY(page.findChildren<ListItemBox*>().size() < 16);
            QCOMPARE(page.visibleMusicList().at(294 - from).getMusicId(), "track-294");
        }
        page.updateFavorite("track-294", true);
        QVERIFY(page.visibleMusicList().at(194).getIsLike());
        page.reFresh(MusicList{});
        QTRY_VERIFY(!view->isVisible());
        page.reFresh(history(0, 5));
        QTRY_VERIFY(visibleRow(page, "track-0"));
        QCOMPARE(view->verticalScrollBar()->value(), 0);
        QVERIFY(!visibleRow(page, "track-294"));
    }

    void pendingFavoriteStaysWithOneSongAcrossScrolling()
    {
        CommonPage page;
        page.resize(900, 570);
        page.setMusicListType(LOCAL_PAGE);
        page.reFresh(songs(400));
        page.show();
        auto* view = page.findChild<QAbstractItemView*>("libraryMusicList");
        QVERIFY(view);
        QTRY_VERIFY(visibleRow(page, "track-0"));
        auto favorite = [&](const QString& id) -> QPushButton* {
            auto* row = visibleRow(page, id);
            return row ? row->findChild<QPushButton*>("musicFavoriteButton") : nullptr;
        };
        QVERIFY(favorite("track-0"));
        QSignalSpy requested(&page, &CommonPage::updataLikeMusic);
        page.setFavoritePending("track-0", true);
        QVERIFY(!favorite("track-0")->isEnabled());
        favorite("track-0")->click();
        QCOMPARE(requested.size(), 0);
        view->scrollToBottom();
        QTRY_VERIFY(favorite("track-399"));
        QVERIFY(favorite("track-399")->isEnabled());
        view->scrollToTop();
        QTRY_VERIFY(favorite("track-0"));
        QVERIFY(!favorite("track-0")->isEnabled());
        page.setFavoritePending("track-0", false);
        QVERIFY(favorite("track-0")->isEnabled());
        favorite("track-0")->click();
        QCOMPARE(requested.size(), 1);
        QVERIFY(requested.first().at(0).toBool());
    }

    void restoredPhoneHandleAndSelectionUseTheCompleteLocalQueue()
    {
        // Only the sound device is substituted. All indexing, metadata mapping
        // and queue transitions use the production playback coordinator.
        class SilentOutput final : public IPlaybackBackend {
        public:
            bool open(quint64, const PlayableMedia&) override { return true; }
            void play() override {}
            void pause() override {}
            void stop() override {}
            void seek(qint64) override {}
            void setVolume(int) override {}
            void setMuted(bool) override {}
        } output;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("resume.mp3");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("fixture");
        file.close();
        const auto url = QUrl::fromLocalFile(path);
        const auto id = QString::fromLatin1(QCryptographicHash::hash(
            url.toEncoded(), QCryptographicHash::Sha256).toHex());
        auto tracks = songs(100);
        auto remote = song(401);
        remote.setMusicUrl(QUrl("https://example.invalid/song.mp3"));
        tracks.append(remote);
        auto resume = song(100);
        resume.setMusicUrl(url);
        tracks.append(resume);
        for (int i = 101; i < 190; ++i) tracks.append(song(i));
        DefaultMediaSourceResolver resolver;
        PlaybackCoordinator player(&resolver, &output);
        PhonePlaybackBridge bridge(tracks, &player, nullptr);
        // Request a remembered ID before fetching even the first page.
        QCOMPARE(bridge.localAudioPath(id), path);
        const auto first = bridge.dispatch({{"op", "list"}});
        QVERIFY(first.value("more").toBool());
        QCOMPARE(first.value("tracks").toArray().size(), 80);
        const auto selected = bridge.dispatch({{"op", "select"}, {"id", id}});
        QVERIFY(!selected.contains("error"));
        const auto initial = player.queueSnapshot();
        QCOMPARE(initial.currentIndex, 100);
        QCOMPARE(bridge.dispatch({{"op", "transfer"}, {"id", id}, {"value", -1}})
                     .value("error").toString(), "invalid");
        QCOMPARE(initial.items.size(), 190);
        QCOMPARE(initial.items.at(100).url, url);
        QCOMPARE(initial.items.at(189).musicId, "track-189");
        QVERIFY(tracks.setLiked("track-100", true));
        QCOMPARE(player.queueSnapshot().currentIndex, 100);

        auto duplicate = song(190);
        duplicate.setMusicUrl(url);
        tracks.append(duplicate);
        const auto moved = bridge.dispatch({{"op", "transfer"}, {"id", id}, {"value", 9000}});
        QVERIFY(!moved.contains("error"));
        QCOMPARE(player.queueSnapshot().items.size(), 191);
        QCOMPARE(player.queueSnapshot().currentIndex, 190);
        QCOMPARE(player.queueSnapshot().items.last().musicId, "track-190");
        tracks = songs(191);
        QCOMPARE(bridge.dispatch({{"op", "select"}, {"id", id}}).value("error").toString(), "missing");
        QCOMPARE(bridge.dispatch({{"op", "transfer"}, {"id", id}}).value("error").toString(), "missing");
        QVERIFY(bridge.localAudioPath(id).isEmpty());
        QCOMPARE(player.queueSnapshot().currentIndex, 190);
        QCOMPARE(player.queueSnapshot().items.last().url, url);
    }

    void longRowNumbersStayReadableAndDragDoesNotTriggerAnotherSong()
    {
        CommonPage page;
        page.setMusicListType(LOCAL_PAGE);
        page.resize(790, 560);
        page.reFresh(songs(30000));
        page.show();
        auto* view = page.findChild<QAbstractItemView*>("libraryMusicList");
        QVERIFY(view);
        QTRY_VERIFY(visibleRow(page, "track-0"));
        auto* old = visibleRow(page, "track-0")->findChild<QPushButton*>("musicFavoriteButton");
        QVERIFY(old);
        QSignalSpy requested(&page, &CommonPage::updataLikeMusic);
        QTest::mousePress(old, Qt::LeftButton);
        view->scrollToBottom();
        QTRY_VERIFY(visibleRow(page, "track-29999"));
        QTest::mouseRelease(old, Qt::LeftButton);
        QCOMPARE(requested.size(), 0);
        QLabel* number = nullptr;
        for (auto* label : visibleRow(page, "track-29999")->findChildren<QLabel*>()) {
            if (label->text() == QStringLiteral("30000")) number = label;
        }
        QVERIFY(number && number->isVisible());
        QVERIFY(number->fontMetrics().horizontalAdvance(number->text()) <= number->contentsRect().width());
        for (int i = 0; i < 25; ++i) {
            const int target = (i * 1367) % view->model()->rowCount();
            view->scrollTo(view->model()->index(target, 0), QAbstractItemView::PositionAtCenter);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCoreApplication::processEvents();
            QVERIFY(visibleRow(page, QStringLiteral("track-%1").arg(target)));
            QVERIFY(page.findChildren<ListItemBox*>().size() < 16);
        }
    }

    void legacyFavoriteSaveReportsFailureAndPersistsOnlyTheSelectedSong()
    {
        // The older MusicInfo path is still used when LibraryCore is unavailable.
        QVERIFY(!QSqlDatabase::contains());
        const auto cleanup = qScopeGuard([] {
            QSqlDatabase::removeDatabase(QSqlDatabase::defaultConnection);
        });
        auto db = QSqlDatabase::addDatabase("QSQLITE");
        db.setDatabaseName(":memory:");
        QVERIFY(db.open());
        QSqlQuery sql(db);
        QVERIFY(sql.exec("CREATE TABLE MusicInfo (musicId TEXT PRIMARY KEY, musicName TEXT, "
                         "musicSinger TEXT, albumName TEXT, musicUrl TEXT, duration INTEGER, "
                         "isLike INTEGER, isHistory INTEGER)"));
        auto selected = song(1);
        QVERIFY(selected.InsertMusicToDB());
        QVERIFY(song(2).InsertMusicToDB());
        selected.setIsLike(true);
        QVERIFY(selected.InsertMusicToDB());
        QVERIFY(sql.exec("SELECT musicId FROM MusicInfo WHERE isLike=1"));
        QVERIFY(sql.next());
        QCOMPARE(sql.value(0).toString(), "track-1");
        QVERIFY(!sql.next());
        QVERIFY(sql.exec("PRAGMA query_only=ON"));
        selected.setIsLike(false);
        QVERIFY(!selected.InsertMusicToDB());
        QVERIFY(sql.exec("SELECT COUNT(*) FROM MusicInfo WHERE isLike=1"));
        QVERIFY(sql.next());
        QCOMPARE(sql.value(0).toInt(), 1);
    }
};

QTEST_MAIN(LibraryViewsTest)
#include "tst_libraryviews.moc"

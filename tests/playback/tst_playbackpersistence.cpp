#include "playback_state/playbacksessionruntime.h"
#include "widgets/playbackpreferencesdialog.h"
#include "volumetool.h"
#include "themeruntime.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QDir>
#include <QPushButton>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

class SessionResolver final : public IMediaSourceResolver
{
public:
    int calls = 0;
    bool deferred = false;
    quint64 session = 0;
    PlaybackQueueItem item;
    void resolve(quint64 id, const PlaybackQueueItem& source) override {
        ++calls; session = id; item = source;
        if (!deferred) complete();
    }
    void cancelBefore(quint64) override {}
    void complete() {
        PlayableMedia media;
        media.mediaId = item.musicId;
        media.playbackUrl = item.url;
        media.sourceKind = MediaSourceKind::Local;
        media.durationMs = item.durationMs;
        emit mediaResolved(session, media);
    }
};

class SessionBackend final : public IPlaybackBackend
{
public:
    quint64 session = 0;
    int opens = 0;
    int plays = 0;
    int seeks = 0;
    qint64 lastSeek = -1;
    bool open(quint64 id, const PlayableMedia&) override { session = id; ++opens; return true; }
    void play() override { ++plays; emit stateChanged(session, PlaybackBackendState::Playing); }
    void pause() override { emit stateChanged(session, PlaybackBackendState::Paused); }
    void stop() override { emit stateChanged(session, PlaybackBackendState::Stopped); }
    void seek(qint64 position) override { ++seeks; lastSeek = position; tick(position); }
    void setVolume(int) override {}
    void setMuted(bool) override {}
    void tick(qint64 position) { emit positionChanged(session, position); }
};

static QVector<PlaybackQueueItem> tracks()
{
    PlaybackQueueItem local;
    local.musicId = QStringLiteral("local-song");
    local.libraryEntryId = QStringLiteral("entry-1");
    local.title = QStringLiteral("夜间音乐");
    local.artist = QStringLiteral("歌手");
    local.album = QStringLiteral("专辑");
    local.url = QUrl::fromLocalFile(QStringLiteral("D:/音乐/夜间.flac"));
    local.durationMs = 180000;
    auto remote = local;
    remote.musicId = QStringLiteral("remote-song");
    remote.url = QUrl(QStringLiteral("https://music.test/media/remote-song"));
    remote.coverUrl = QStringLiteral("https://music.test/cover.jpg");
    remote.lyricUrl = QStringLiteral("https://music.test/song.lrc");
    remote.downloadUrl = QStringLiteral("https://music.test/download/remote-song");
    remote.requestContextId = QStringLiteral("bound-server-id");
    remote.requestedQualityProfile = QStringLiteral("auto");
    remote.quality = QStringLiteral("FLAC");
    return {local, remote};
}

static bool executeSql(const QString& path, const QString& sql)
{
    const QString name = QUuid::createUuid().toString();
    bool result;
    {
        auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        database.setDatabaseName(path);
        result = database.open();
        if (result) {
            QSqlQuery query(database);
            result = query.exec(sql);
            if (!result) qWarning() << query.lastError();
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(name);
    return result;
}

class PlaybackPersistenceTest final : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() {
        QFontDatabase::addApplicationFont(QDir(qEnvironmentVariable("WINDIR")).filePath(QStringLiteral("Fonts/msyh.ttc")));
    }
    void sqliteRoundTripAndProgressOnlyUpdate() {
        QTemporaryDir directory; QVERIFY(directory.isValid());
        const auto path = directory.filePath(QStringLiteral("database/playback.db"));
        QString error;
        {
            PlaybackStateStore store; QVERIFY2(store.open(path, false, &error), qPrintable(error));
            PlaybackPreferences preferences; preferences.rememberVolume = false; preferences.startupVolume = 0;
            QVERIFY(store.savePreferences(preferences, &error));
            PersistentPlaybackState state;
            state.items = tracks(); state.currentIndex = 1; state.positionMs = 72001;
            state.durationMs = 180000; state.volume = 63; state.muted = true;
            state.mode = PlaybackMode::RepeatOne; state.wasPlaying = true;
            QVERIFY(store.saveSession(state, true, &error));
            state.items.clear(); state.positionMs = 84002;
            QVERIFY(store.saveSession(state, false, &error));
        }
        PlaybackStateStore reopened; QVERIFY(reopened.open(path, false, &error));
        PlaybackPreferences preferences; PersistentPlaybackState state;
        QVERIFY2(reopened.load(&preferences, &state, &error), qPrintable(error));
        QVERIFY(!preferences.rememberVolume); QCOMPARE(preferences.startupVolume, 0);
        QCOMPARE(state.items.size(), 2); QCOMPARE(state.currentIndex, 1);
        QCOMPARE(state.positionMs, 84002); QCOMPARE(state.volume, 63); QVERIFY(state.muted);
        QCOMPARE(state.mode, PlaybackMode::RepeatOne); QVERIFY(state.wasPlaying);
        QCOMPARE(state.items[0].url, tracks()[0].url);
        QCOMPARE(state.items[1].requestContextId, tracks()[1].requestContextId);
        QCOMPARE(state.items[1].requestedQualityProfile, QStringLiteral("auto"));
        QCOMPARE(state.items[1].coverUrl, tracks()[1].coverUrl);
        QCOMPARE(state.items[1].downloadUrl, tracks()[1].downloadUrl);
    }

    void failedSessionWriteIsAtomicAndReadOnlyCannotWrite() {
        QTemporaryDir directory; const auto path = directory.filePath(QStringLiteral("playback.db"));
        QString error;
        {
            PlaybackStateStore store; QVERIFY(store.open(path, false, &error));
            PersistentPlaybackState state; state.items = tracks(); state.currentIndex = 1; state.positionMs = 12345;
            QVERIFY(store.saveSession(state, true, &error));
            QVERIFY(executeSql(path, QStringLiteral("CREATE TRIGGER reject_session BEFORE UPDATE ON playback_session BEGIN SELECT RAISE(ABORT,'test write failure'); END")));
            state.items = {tracks()[0]}; state.currentIndex = 0; state.positionMs = 99000;
            QVERIFY(!store.saveSession(state, true, &error)); QVERIFY(!error.isEmpty());
            PlaybackPreferences changed; changed.startupVolume = 77;
            QVERIFY(!store.savePreferencesAndSession(changed, state, &error));
        }
        PlaybackStateStore store; QVERIFY(store.open(path, true, &error));
        PlaybackPreferences preferences; PersistentPlaybackState state;
        QVERIFY(store.load(&preferences, &state, &error));
        QCOMPARE(preferences.startupVolume, 20);
        QCOMPARE(state.items.size(), 2); QCOMPARE(state.currentIndex, 1); QCOMPARE(state.positionMs, 12345);
        QVERIFY(!store.savePreferences(preferences, &error));
        QVERIFY(!store.saveSession(state, true, &error));
    }

    void unsupportedOrCorruptDataDoesNotGetOverwritten() {
        QTemporaryDir directory; const auto path = directory.filePath(QStringLiteral("playback.db"));
        QString error;
        {
            PlaybackStateStore store; QVERIFY(store.open(path, false, &error));
            QVERIFY(executeSql(path, QStringLiteral("PRAGMA user_version=99")));
        }
        PlaybackStateStore unsupported;
        QVERIFY(!unsupported.open(path, false, &error)); QVERIFY(!unsupported.isWritable());
        QVERIFY(!unsupported.savePreferences({}, &error));
        QVERIFY(executeSql(path, QStringLiteral("PRAGMA user_version=1")));
        QVERIFY(executeSql(path, QStringLiteral("INSERT INTO playback_preferences VALUES(1,'broken-json')")));
        SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
        PlaybackSessionRuntime runtime(&player);
        QVERIFY(!runtime.start(path, false, &error)); QVERIFY(!runtime.isWritable());
        QVERIFY(!runtime.setPreferences({}, &error)); QCOMPARE(resolver.calls, 0);
    }

    void invalidSavedCurrentNeverAppliesItsOffsetToAnotherSong() {
        QTemporaryDir directory; const auto path = directory.filePath(QStringLiteral("playback.db"));
        QString error; PlaybackStateStore store; QVERIFY(store.open(path, false, &error));
        PersistentPlaybackState saved;
        saved.items = tracks(); saved.items.prepend(PlaybackQueueItem{});
        saved.currentIndex = 0; saved.positionMs = 99000; saved.durationMs = 111000; saved.wasPlaying = true;
        QVERIFY(store.saveSession(saved, true, &error));
        PlaybackPreferences preferences; PersistentPlaybackState loaded;
        QVERIFY(store.load(&preferences, &loaded, &error));
        QCOMPARE(loaded.items.size(), 2); QCOMPARE(loaded.currentIndex, 0);
        QCOMPARE(loaded.positionMs, 0); QCOMPARE(loaded.durationMs, 180000); QVERIFY(!loaded.wasPlaying);
    }

    void readOnlyRuntimeRestoresButNeverOverwrites() {
        QTemporaryDir directory; const auto path = directory.filePath(QStringLiteral("playback.db"));
        QString error;
        {
            PlaybackStateStore store; QVERIFY(store.open(path, false, &error));
            PersistentPlaybackState saved; saved.items = tracks(); saved.currentIndex = 1;
            saved.volume = 57; saved.positionMs = 15000; saved.durationMs = 180000;
            QVERIFY(store.saveSession(saved, true, &error));
        }
        SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
        PlaybackSessionRuntime runtime(&player); QVERIFY(runtime.start(path, true, &error));
        QCOMPARE(player.snapshot().volume, 57); QCOMPARE(player.snapshot().positionMs, 15000);
        QVERIFY(!runtime.isWritable()); player.setVolume(99); QVERIFY(runtime.flush(&error));
        QVERIFY(!runtime.setPreferences({}, &error)); runtime.shutdown();
        PlaybackStateStore reader; QVERIFY(reader.open(path, true, &error));
        PlaybackPreferences preferences; PersistentPlaybackState saved;
        QVERIFY(reader.load(&preferences, &saved, &error)); QCOMPARE(saved.volume, 57);
        const auto missing = directory.filePath(QStringLiteral("missing.db"));
        PlaybackStateStore absent; QVERIFY(!absent.open(missing, true, &error)); QVERIFY(!QFile::exists(missing));
    }

    void exitAndRestartRestoresPausedQueueVolumeModeAndPosition() {
        QTemporaryDir directory; const auto path = directory.filePath(QStringLiteral("playback.db"));
        QString error;
        {
            SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
            PlaybackSessionRuntime runtime(&player); QVERIFY(runtime.start(path, false, &error));
            player.setVolume(64); player.setMuted(true); player.setPlaybackMode(PlaybackMode::Loop);
            player.replaceQueue(tracks(), 1); backend.tick(77007); player.pause();
            // Destruction is an actual exit flush, without waiting for the checkpoint timer.
        }
        SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
        PlaybackSessionRuntime runtime(&player); QVERIFY2(runtime.start(path, false, &error), qPrintable(error));
        QCOMPARE(player.snapshot().volume, 64); QVERIFY(player.snapshot().muted);
        QCOMPARE(player.snapshot().mode, PlaybackMode::Loop);
        QCOMPARE(player.snapshot().status, PlaybackStatus::Paused);
        QCOMPARE(player.snapshot().positionMs, 77007); QCOMPARE(player.queueSnapshot().currentIndex, 1);
        QCOMPARE(resolver.calls, 0); QCOMPARE(backend.opens, 0); QCOMPARE(backend.plays, 0);
        player.play();
        QCOMPARE(resolver.item.requestContextId, QStringLiteral("bound-server-id"));
        QCOMPARE(backend.lastSeek, 77007); QCOMPARE(player.snapshot().positionMs, 77007);
        player.pause(); player.play(); QCOMPARE(backend.seeks, 1);
    }

    void fixedVolumeAndDisabledPositionApplyOnRestart() {
        QTemporaryDir directory; const auto path = directory.filePath(QStringLiteral("playback.db"));
        QString error;
        {
            SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
            PlaybackSessionRuntime runtime(&player); QVERIFY(runtime.start(path, false, &error));
            player.replaceQueue(tracks(), 1); backend.tick(48000); player.setVolume(90);
            auto preferences = runtime.preferences(); preferences.rememberVolume = false;
            preferences.startupVolume = 0; preferences.restorePosition = false;
            QVERIFY(runtime.setPreferences(preferences, &error));
            QCOMPARE(player.snapshot().volume, 90); // A startup preference does not change this session's audio.
        }
        SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
        PlaybackSessionRuntime runtime(&player); QVERIFY(runtime.start(path, false, &error));
        QCOMPARE(player.snapshot().volume, 0); QCOMPARE(player.snapshot().positionMs, 0);
        QCoreApplication::processEvents(); QCOMPARE(backend.opens, 0);
        QCOMPARE(player.queueSnapshot().currentIndex, 1); player.play(); QCOMPARE(backend.lastSeek, 0);
    }

    void disablingMemoryClearsSavedQueueAndClearQueuePersists() {
        QTemporaryDir directory; const auto path = directory.filePath(QStringLiteral("playback.db"));
        QString error;
        SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
        PlaybackSessionRuntime runtime(&player); QVERIFY(runtime.start(path, false, &error));
        player.replaceQueue(tracks(), 1); backend.tick(88000); QVERIFY(runtime.flush(&error));
        auto preferences = runtime.preferences(); preferences.restoreQueue = false;
        QVERIFY(runtime.setPreferences(preferences, &error)); QCOMPARE(player.queueSnapshot().items.size(), 2);
        PlaybackStateStore reader; QVERIFY(reader.open(path, true, &error));
        PersistentPlaybackState saved; PlaybackPreferences loaded;
        QVERIFY(reader.load(&loaded, &saved, &error)); QVERIFY(saved.items.isEmpty()); QCOMPARE(saved.positionMs, 0);
        preferences.restoreQueue = true; QVERIFY(runtime.setPreferences(preferences, &error));
        player.clearQueue(); QVERIFY(runtime.flush(&error));
        QVERIFY(reader.load(&loaded, &saved, &error)); QVERIFY(saved.items.isEmpty()); QCOMPARE(saved.currentIndex, -1);
    }

    void explicitAutoplayResumesAndNewUserActionCancelsQueuedAutoplay() {
        QTemporaryDir directory; const auto path = directory.filePath(QStringLiteral("playback.db"));
        QString error;
        {
            SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
            PlaybackSessionRuntime runtime(&player); QVERIFY(runtime.start(path, false, &error));
            player.replaceQueue(tracks(), 0); backend.tick(22000);
            auto preferences = runtime.preferences(); preferences.autoPlay = true;
            QVERIFY(runtime.setPreferences(preferences, &error));
        }
        {
            SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
            PlaybackSessionRuntime runtime(&player); QVERIFY(runtime.start(path, false, &error));
            QCOMPARE(backend.plays, 0); QTRY_COMPARE(backend.plays, 1); QCOMPARE(backend.lastSeek, 22000);
        }
        {
            SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
            PlaybackSessionRuntime runtime(&player); QVERIFY(runtime.start(path, false, &error));
            player.clearQueue(); QCoreApplication::processEvents(); QCOMPARE(backend.plays, 0);
        }
    }

    void restoredSeekCanBeChangedWhilePausedOrResolving() {
        SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
        resolver.deferred = true;
        player.restoreQueue(tracks(), 0, 44000); player.seekTo(55000);
        QCOMPARE(player.snapshot().positionMs, 55000); QCOMPARE(backend.opens, 0);
        player.play(); player.seekTo(66000); resolver.complete(); QCOMPARE(backend.lastSeek, 66000);
        player.restoreQueue(tracks(), 0, 88000); player.playIndex(1); resolver.complete();
        QCOMPARE(player.snapshot().positionMs, 0); QCOMPARE(backend.lastSeek, 66000);
        player.restoreQueue(tracks(), 1, 99000); player.stop(); player.play(); resolver.complete();
        QCOMPARE(player.snapshot().positionMs, 0);
    }

    void positionIsCheckpointedWithoutWaitingForExit() {
        QTemporaryDir directory; const auto path = directory.filePath(QStringLiteral("playback.db"));
        QString error;
        SessionResolver resolver; SessionBackend backend; PlaybackCoordinator player(&resolver, &backend);
        PlaybackSessionRuntime runtime(&player); QVERIFY(runtime.start(path, false, &error));
        player.replaceQueue(tracks(), 0); QVERIFY(runtime.flush(&error));
        QTest::qWait(300); backend.tick(33445); // Only progress changes after control debounce has settled.
        PlaybackStateStore reader; QVERIFY(reader.open(path, true, &error));
        PersistentPlaybackState saved; PlaybackPreferences preferences;
        QTRY_VERIFY_WITH_TIMEOUT(reader.load(&preferences, &saved, &error) && saved.positionMs == 33445, 6000);
    }

    void settingsControlsAndVolumeProjection() {
        PlaybackPreferencesDialog dialog({}, true);
        auto* remember = dialog.findChild<QCheckBox*>(QStringLiteral("rememberPlaybackVolume"));
        auto* volume = dialog.findChild<QSpinBox*>(QStringLiteral("startupPlaybackVolume"));
        auto* queue = dialog.findChild<QCheckBox*>(QStringLiteral("restorePlaybackQueue"));
        auto* position = dialog.findChild<QCheckBox*>(QStringLiteral("restorePlaybackPosition"));
        QVERIFY(remember && volume && queue && position); QVERIFY(!volume->isEnabled());
        remember->setChecked(false); QVERIFY(volume->isEnabled()); volume->setValue(37);
        queue->setChecked(false); QVERIFY(!position->isEnabled()); QCOMPARE(dialog.preferences().startupVolume, 37);
        PlaybackPreferencesDialog readOnly({}, false);
        QVERIFY(!readOnly.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->isEnabled());
        VolumeTool tool; QSignalSpy volumeChanges(&tool, &VolumeTool::setMusicVolume);
        tool.renderPlaybackVolume(74, true); QCOMPARE(volumeChanges.count(), 0);
        QCOMPARE(tool.findChild<QSlider*>()->value(), 74);
        QSignalSpy muted(&tool, &VolumeTool::setMusicMuted); tool.onSilenceBtnClicked();
        QCOMPARE(muted.count(), 1); QCOMPARE(muted.at(0).at(0).toBool(), false);
        QSignalSpy preferencesRequests(&tool, &VolumeTool::playbackPreferencesRequested);
        tool.findChild<QPushButton*>(QStringLiteral("playbackPreferencesButton"))->click();
        QCOMPARE(preferencesRequests.count(), 1);
        const auto review = qEnvironmentVariable("QTMUSIC_PLAYBACK_REVIEW_DIR");
        if (!review.isEmpty()) {
            QVERIFY(QDir().mkpath(review)); qApp->setProperty("qtMusicReducedMotion", true);
            for (const auto& theme : {QStringLiteral("studio_light"), QStringLiteral("stage_dark")}) {
                ThemeRuntime::instance().apply(*qApp, QtMusicTheme::themeById(theme));
                dialog.show(); QCoreApplication::processEvents();
                QVERIFY(dialog.width() <= 500); QVERIFY(dialog.height() <= 480);
                QVERIFY(dialog.grab().save(QDir(review).filePath(theme + QStringLiteral("-preferences.png"))));
                dialog.hide(); tool.show(); QCoreApplication::processEvents();
                QVERIFY(tool.grab().save(QDir(review).filePath(theme + QStringLiteral("-volume.png"))));
                tool.hide();
            }
        }
    }
};
QTEST_MAIN(PlaybackPersistenceTest)
#include "tst_playbackpersistence.moc"

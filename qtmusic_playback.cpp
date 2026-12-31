#include "qtmusic.h"
#include "qtmusicshell.h"
#include "qtmusic_helpers.h"
#include "immersiveplaybackpage.h"
#include "playbackqueuemapper.h"
#include "audio_analysis/audioanalysisbus.h"
#include "audio_analysis/audioanalysisruntime.h"
#include "audio_output/audiooutputcontroller.h"
#include "audio_output/audiooutputhotplugmonitor.h"
#include "audio_output/audiooutputsettingsstore.h"
#include "audio_output/playbackaudiooutputsessionswitcher.h"
#include "audio_output/vlcaudiooutputadapter.h"
#include "vlcplaybackbackend.h"
#include "library_core/librarycore.h"
#include "library_core/libraryprojectionadapter.h"
#include "library_core/libraryuserdatacoordinator.h"
#include "playback_state/playbacksessionruntime.h"
#include "widgets/playbackpreferencesdialog.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QPixmap>
#include <QPoint>
#include "widgets/musicfeedback.h"
#include <QUrl>
#include <QVariant>

#include <memory>

using namespace QtMusicInternal;

namespace
{
double activePlaybackRate(PlaybackCoordinator* coordinator)
{
    const auto* rate = coordinator
        ? qobject_cast<IPlaybackRate*>(coordinator->playbackBackend()) : nullptr;
    return rate ? rate->playbackRate() : 1.;
}

QString playbackTimeText(qint64 milliseconds)
{
    const qint64 normalized = qMax<qint64>(0, milliseconds);
    return QStringLiteral("%1:%2")
        .arg(normalized / 1000 / 60, 2, 10, QChar('0'))
        .arg(normalized / 1000 % 60, 2, 10, QChar('0'));
}
}

void QtMusic::initPlayer()
{
    playbackCoordinator = new PlaybackCoordinator(this);
    playbackCoordinator->setLanConnectionService(
        lanConnectionService);
    if (auto* vlcBackend = qobject_cast<VlcPlaybackBackend*>(
            playbackCoordinator->playbackBackend()))
    {
        audioOutputBackend =
            new VlcAudioOutputAdapter(vlcBackend, this);
        audioOutputSessionSwitcher =
            new PlaybackAudioOutputSessionSwitcher(
                playbackCoordinator,
                audioOutputBackend,
                this);
        audioOutputController = new AudioOutputController(
            audioOutputBackend,
            audioOutputSessionSwitcher,
            std::make_unique<AudioOutputSettingsStore>(),
            this);
        audioOutputHotplugMonitor =
            new AudioOutputHotplugMonitor(this);
        connect(audioOutputHotplugMonitor,
                &AudioOutputHotplugMonitor::refreshRequested,
                audioOutputController,
                &AudioOutputController::refreshAudioOutputs);
        connect(audioOutputController,
                &AudioOutputController::audioOutputAttentionRequired,
                this,
                [this](const QString& message) {
            MusicFeedback::notify(this, tr("音频输出设备已断开"), message, MusicFeedback::Tone::Warning);
        });
        volumeTool->setAudioOutputService(audioOutputController);
        audioOutputController->initialize();
    }
    audioAnalysisRuntime =
        new AudioAnalysis::AudioAnalysisRuntime(this);
    connect(playbackCoordinator,
            &PlaybackCoordinator::snapshotChanged,
            this,
            &QtMusic::onPlaybackSnapshotChanged);
    connect(playbackCoordinator,
            &PlaybackCoordinator::snapshotChanged,
            audioAnalysisRuntime,
            &AudioAnalysis::AudioAnalysisRuntime::updatePlayback);
    connect(playbackCoordinator,
            &PlaybackCoordinator::analysisMediaChanged,
            audioAnalysisRuntime,
            &AudioAnalysis::AudioAnalysisRuntime::setMedia);
    connect(playbackCoordinator,
            &PlaybackCoordinator::analysisSessionInvalidated,
            audioAnalysisRuntime,
            &AudioAnalysis::AudioAnalysisRuntime::invalidateSession);
    connect(playbackCoordinator,
            &PlaybackCoordinator::currentItemChanged,
            this,
            &QtMusic::onPlaybackCurrentItemChanged);
    connect(playbackCoordinator,
            &PlaybackCoordinator::queueSnapshotChanged,
            this,
            [this](const PlaybackQueueSnapshot& snapshot) {
        if (immersivePlaybackPage)
        {
            immersivePlaybackPage->renderQueue(snapshot);
        }
    });
    connect(playbackCoordinator,
            &PlaybackCoordinator::metadataAvailableChanged,
            this,
            &QtMusic::onPlaybackMetadataAvailableChanged);
    connect(playbackCoordinator,
            &PlaybackCoordinator::errorOccurred,
            this,
            [](const PlaybackError& error) {
        qWarning() << "Playback error:" << error.message;
    });

    initImmersivePlaybackPage();
    connect(volumeTool, &VolumeTool::playbackPreferencesRequested, this, [this] {
        if (!playbackSessionRuntime) return;
        PlaybackPreferencesDialog dialog(playbackSessionRuntime->preferences(),
                                         playbackSessionRuntime->isWritable(), this);
        if (dialog.exec() != QDialog::Accepted) return;
        QString error;
        if (!playbackSessionRuntime->setPreferences(dialog.preferences(), &error))
            MusicFeedback::warning(this, QStringLiteral("无法保存播放偏好"), error);
    });
    connect(audioAnalysisRuntime->bus(),
            &AudioAnalysis::AudioAnalysisBus::frameReady,
            immersivePlaybackPage,
            &ImmersivePlaybackPage::renderAudioAnalysis);
    onPlaybackSnapshotChanged(playbackCoordinator->snapshot());
    immersivePlaybackPage->renderQueue(
        playbackCoordinator->queueSnapshot());
    audioAnalysisRuntime->updatePlayback(
        playbackCoordinator->snapshot());
}

void QtMusic::initImmersivePlaybackPage()
{
    immersivePlaybackPage = new ImmersivePlaybackPage(this);
    immersivePlaybackPage->setGeometry(rect());
    immersivePlaybackPage->hide();

    ui->musicCover->setCursor(Qt::PointingHandCursor);
    ui->musicCover->setToolTip(QStringLiteral("打开正在播放"));
    ui->musicName->setCursor(Qt::PointingHandCursor);
    ui->musicName->setToolTip(QStringLiteral("打开正在播放"));
    ui->musicSinger->setCursor(Qt::PointingHandCursor);
    ui->musicSinger->setToolTip(QStringLiteral("打开正在播放"));
    ui->musicCover->installEventFilter(this);
    ui->musicName->installEventFilter(this);
    ui->musicSinger->installEventFilter(this);

    connect(immersivePlaybackPage,
            &ImmersivePlaybackPage::closeRequested,
            this,
            &QtMusic::hideImmersivePlaybackPage);
    connect(immersivePlaybackPage,
            &ImmersivePlaybackPage::togglePlaybackRequested,
            playbackCoordinator,
            &PlaybackCoordinator::togglePlayback);
    connect(immersivePlaybackPage,
            &ImmersivePlaybackPage::previousRequested,
            playbackCoordinator,
            &PlaybackCoordinator::previous);
    connect(immersivePlaybackPage,
            &ImmersivePlaybackPage::nextRequested,
            playbackCoordinator,
            &PlaybackCoordinator::next);
    connect(immersivePlaybackPage,
            &ImmersivePlaybackPage::playbackModeRequested,
            playbackCoordinator,
            &PlaybackCoordinator::cyclePlaybackMode);
    connect(immersivePlaybackPage,
            &ImmersivePlaybackPage::seekRequested,
            playbackCoordinator,
            &PlaybackCoordinator::seekRatio);
    connect(immersivePlaybackPage,
            &ImmersivePlaybackPage::lyricSeekRequested,
            playbackCoordinator,
            &PlaybackCoordinator::seekTo);
    connect(immersivePlaybackPage,
            &ImmersivePlaybackPage::timedLineReached,
            this,
            &QtMusic::updateImmersiveLyrics);
    connect(immersivePlaybackPage,
            &ImmersivePlaybackPage::seekPreviewRequested,
            playbackCoordinator,
            &PlaybackCoordinator::previewSeekRatio);
    connect(immersivePlaybackPage,
            &ImmersivePlaybackPage::volumeRequested,
            this,
            [this](int volume) {
        if (volume > 0)
        {
            playbackCoordinator->setMuted(false);
        }
        playbackCoordinator->setVolume(volume);
    });
    connect(immersivePlaybackPage,
            &ImmersivePlaybackPage::queueIndexRequested,
            playbackCoordinator,
            &PlaybackCoordinator::playIndex);
}

void QtMusic::showImmersivePlaybackPage()
{
    if (!immersivePlaybackPage || !playbackCoordinator)
    {
        return;
    }

    const PlaybackSnapshot snapshot =
        playbackCoordinator->snapshot();
    immersivePlaybackPage->renderPlayback(snapshot, activePlaybackRate(playbackCoordinator));
    immersivePlaybackPage->renderQueue(
        playbackCoordinator->queueSnapshot());
    updateImmersiveLyrics(snapshot.positionMs);
    if (audioAnalysisRuntime)
    {
        audioAnalysisRuntime->bus()->registerConsumer(
            immersivePlaybackPage);
    }
    immersivePlaybackPage->showPage();
}

void QtMusic::hideImmersivePlaybackPage()
{
    if (immersivePlaybackPage)
    {
        if (audioAnalysisRuntime)
        {
            audioAnalysisRuntime->bus()->unregisterConsumer(
                immersivePlaybackPage);
        }
        immersivePlaybackPage->resetAudioAnalysis();
        immersivePlaybackPage->hidePage();
    }
}

void QtMusic::updateImmersiveLyrics(qint64 positionMs)
{
    if (!immersivePlaybackPage)
    {
        return;
    }

    ImmersiveLyricsSnapshot lyrics;
    const int currentIndex =
        lyricsTimeline.currentLineIndex(positionMs);
    lyrics.hasLyrics = !lyricsTimeline.isEmpty();
    if (lyrics.hasLyrics)
    {
        lyrics.currentTimeMs = lyricsTimeline.timeAt(currentIndex);
        lyrics.previousLines = {lyricsTimeline.lineAt(currentIndex - 3),
                                lyricsTimeline.lineAt(currentIndex - 2),
                                lyricsTimeline.lineAt(currentIndex - 1)};
        lyrics.currentLine = lyricsTimeline.lineAt(currentIndex);
        lyrics.words = lyricsTimeline.wordsAt(currentIndex);
        lyrics.hasWordTiming = lyricsTimeline.hasWordTiming();
        lyrics.nextTimed = !lyricsTimeline.wordsAt(currentIndex + 1).isEmpty();
        lyrics.nextLines = {lyricsTimeline.lineAt(currentIndex + 1),
                            lyricsTimeline.lineAt(currentIndex + 2),
                            lyricsTimeline.lineAt(currentIndex + 3)};
        lyrics.lineTimes = {lyricsTimeline.timeAt(currentIndex - 3),
                            lyricsTimeline.timeAt(currentIndex - 2),
                            lyricsTimeline.timeAt(currentIndex - 1),
                            lyricsTimeline.timeAt(currentIndex),
                            lyricsTimeline.timeAt(currentIndex + 1),
                            lyricsTimeline.timeAt(currentIndex + 2),
                            lyricsTimeline.timeAt(currentIndex + 3)};
    }
    immersivePlaybackPage->renderLyrics(lyrics);
}

QVector<PlaybackQueueItem> QtMusic::buildPlaybackQueueItems(CommonPage* page, MusicList& sourceList) const
{
    QVector<PlaybackQueueItem> items;
    for (const Music& music : sourceList)
    {
        const bool include =
            (page == ui->likePage && music.getIsLike()) ||
            (page == ui->localPage && music.getMusicUrl().isLocalFile()) ||
            (page == ui->recentPage && music.getIsHistory());

        if (include)
        {
            items.append(PlaybackQueueMapper::fromMusic(music));
        }
    }
    return items;
}


void QtMusic::on_volume_clicked()
{

    QPoint point = ui->volume->mapToGlobal(QPoint(0, 0));


    QPoint volumeLeftTop = point - QPoint(volumeTool->width()/2, volumeTool->height());

    volumeLeftTop.setX(volumeLeftTop.x()+15);
    volumeLeftTop.setY(volumeLeftTop.y()+30);


    volumeTool->move(volumeLeftTop);


    volumeTool->show();
}


void QtMusic::onLrcWordClicked()
{
    showImmersivePlaybackPage();
}




void QtMusic::onPlayMusic()
{
    if (playbackCoordinator)
    {
        playbackCoordinator->togglePlayback();
    }
}


void QtMusic::onPlayUpClicked()
{
    if (playbackCoordinator)
    {
        playbackCoordinator->previous();
    }
}


void QtMusic::onPlayDownClicked()
{
    if (playbackCoordinator)
    {
        playbackCoordinator->next();
    }
}


void QtMusic::onPlaybackModeClicked()
{
    if (playbackCoordinator)
    {
        playbackCoordinator->cyclePlaybackMode();
    }
}


void QtMusic::onPlayAll(PageType pageType)
{
    qDebug()<<"播放所有";

    CommonPage* page = ui->localPage;
    MusicList* sourceList = &musicList;
    switch(pageType)
    {
    case PageType::LIKE_PAGE:
        page = ui->likePage;
        {
            MusicList visible = page->visibleMusicList();
            playAllMusicOfCommonPage(page, visible, 0);
        }
        return;
        break;
    case PageType::LOCAL_PAGE:
        page = ui->localPage;
        break;
    case PageType::HISTORY_PAGE:
        page = ui->recentPage;
        sourceList = &recentMusicList;
        break;
    case PageType::ONLINE_PAGE:
        qDebug()<<"在线播放由在线音乐插件处理";
        return;
    default:
        qDebug()<<"暂不支持的页面";
    }


    playAllMusicOfCommonPage(page, *sourceList, 0);
}


void QtMusic::playAllMusicOfCommonPage(CommonPage *page, MusicList& sourceList, int index)
{
    currentPage = page;
    updateBtformAnimal();
    if (playbackCoordinator)
    {
        playbackCoordinator->replaceQueue(
            buildPlaybackQueueItems(page, sourceList),
            index);
    }
}


void QtMusic::playMusicByIndex(CommonPage *page, int index)
{
    if (page == ui->likePage)
    {
        MusicList visible = page->visibleMusicList();
        playAllMusicOfCommonPage(page, visible, index);
        return;
    }
    if (page == ui->recentPage)
    {
        playAllMusicOfCommonPage(page, recentMusicList, index);
        return;
    }

    playAllMusicOfCommonPage(page, musicList, index);
}

void QtMusic::onPlaylistPlayRequested(const QList<PlaylistSong>& songs, int index)
{
    if (songs.isEmpty() || index < 0 || index >= songs.size())
    {
        return;
    }

    currentPage = nullptr;
    QVector<PlaybackQueueItem> items;
    for (const PlaylistSong& song : songs)
    {
        PlaybackQueueItem item = PlaybackQueueMapper::fromPlaylistSong(song);
        const QUrl songUrl = QUrl::fromEncoded(song.sourceUrl.toUtf8());
        for (const Music& localMusic : musicList)
        {
            if ((!song.musicId.isEmpty()
                 && localMusic.getMusicId() == song.musicId)
                || (!songUrl.isEmpty()
                    && localMusic.getMusicUrl() == songUrl))
            {
                const PlaybackQueueItem projected =
                    PlaybackQueueMapper::fromMusic(localMusic);
                // A local file is the preferred playable representation. A remote
                // projection must retain the playlist's server request context so
                // authentication and offline-cache fallback keep working.
                if (projected.url.isLocalFile())
                {
                    item = projected;
                }
                break;
            }
        }
        items.append(item);
    }
    if (playbackCoordinator)
    {
        playbackCoordinator->replaceQueue(items, index);
    }
}


void QtMusic::setPlayerMuted(bool isMuted)
{
    if (playbackCoordinator)
    {
        playbackCoordinator->setMuted(isMuted);
    }
}


void QtMusic::setPlayerVolume(int volume)
{
    if (playbackCoordinator)
    {
        playbackCoordinator->setVolume(volume);
    }
}


void QtMusic::onPlaybackSnapshotChanged(
    const PlaybackSnapshot& snapshot)
{
    volumeTool->renderPlaybackVolume(snapshot.volume, snapshot.muted);
    if (!snapshot.hasCurrent) m_resumeNeedsHistory = false;
    if (m_resumeNeedsHistory && snapshot.status == PlaybackStatus::Playing) {
        m_resumeNeedsHistory = false;
        onPlaybackCurrentItemChanged(snapshot.currentItem);
    }
    if (immersivePlaybackPage)
    {
        immersivePlaybackPage->renderPlayback(snapshot, activePlaybackRate(playbackCoordinator));
    }

    ui->play->setIconStem(
        snapshot.status == PlaybackStatus::Playing
                || snapshot.status == PlaybackStatus::Recovering
            ? QStringLiteral("play_on")
            : QStringLiteral("play3"));

    switch (snapshot.mode)
    {
    case PlaybackMode::Loop:
        ui->playMode->setIconStem(QStringLiteral("list_play"));
        ui->playMode->setToolTip(QStringLiteral("列表循环"));
        break;
    case PlaybackMode::RepeatOne:
        ui->playMode->setIconStem(QStringLiteral("single_play"));
        ui->playMode->setToolTip(QStringLiteral("单曲循环"));
        break;
    case PlaybackMode::Random:
    default:
        ui->playMode->setIconStem(QStringLiteral("shuffle_2"));
        ui->playMode->setToolTip(QStringLiteral("随机播放"));
        break;
    }

    ui->currentTime->setText(playbackTimeText(snapshot.positionMs));
    ui->totalTime->setText(playbackTimeText(snapshot.durationMs));
    ui->progressBar->setStep(
        snapshot.durationMs > 0
            ? snapshot.positionMs
                / static_cast<float>(snapshot.durationMs)
            : 0.0f);

    if (!snapshot.hasCurrent)
    {
        ui->musicName->setText(QStringLiteral("未在播放"));
        ui->musicSinger->setText(QStringLiteral("选择一首音乐"));
        ui->musicName->setToolTip({});
        ui->musicSinger->setToolTip({});
        ui->musicCover->setPixmap(QPixmap());
        if (immersivePlaybackPage)
        {
            immersivePlaybackPage->setCoverPixmap(QPixmap());
        }
        lyricsTimeline.clear();
        updateImmersiveLyrics(0);
    }
    else
    {
        updateImmersiveLyrics(snapshot.positionMs);
    }
}


void QtMusic::onPlaybackCurrentItemChanged(
    const PlaybackQueueItem& item)
{
    m_resumeNeedsHistory = m_restoringPlayback;
    ui->musicName->setText(
        item.title.isEmpty()
            ? QStringLiteral("未知歌曲")
            : item.title);
    ui->musicSinger->setText(
        item.artist.isEmpty()
            ? QStringLiteral("未知歌手")
            : item.artist);
    ui->musicName->setToolTip(ui->musicName->text());
    ui->musicSinger->setToolTip(ui->musicSinger->text());
    lyricsTimeline.clear();

    const QString fallbackCover = QStringLiteral(":/images/rec/001.png");
    QPixmap albumArt;
    if (!item.coverUrl.isEmpty())
    {
        const QUrl coverUrl(item.coverUrl);
        const QString coverPath = coverUrl.isLocalFile()
            ? coverUrl.toLocalFile()
            : item.coverUrl;
        if (coverPath != fallbackCover) albumArt.load(coverPath);
    }
    const QPixmap cover = albumArt.isNull() ? QPixmap(fallbackCover) : albumArt;
    ui->musicCover->setPixmap(cover);
    ui->musicCover->setScaledContents(true);
    if (immersivePlaybackPage)
    {
        immersivePlaybackPage->setCoverPixmap(albumArt);
    }
    if (currentPage)
    {
        currentPage->setMusicImage(cover);
    }

    if (!m_restoringPlayback && libraryCore && libraryCore->isReady()
        && !item.musicId.isEmpty()
        && !item.libraryEntryId.isEmpty())
    {
        LibraryPlaybackRecord record;
        record.assetId = item.musicId;
        record.entryId = item.libraryEntryId;
        record.title = item.title;
        record.artist = item.artist;
        record.album = item.album;
        record.sourceUrl = item.url;
        record.coverUrl = item.coverUrl;
        record.lyricUrl = item.lyricUrl;
        record.durationMs = item.durationMs;

        QString error;
        const bool recorded = libraryUserDataCoordinator
            ? libraryUserDataCoordinator->recordPlayback(record, &error)
            : libraryCore->recordPlayback(record, &error);
        if (recorded
            && ui->stackedWidget->currentWidget() == ui->recentPage)
        {
            QString projectionError;
            recentMusicList = LibraryProjectionAdapter::toMusicList(
                libraryCore->tracks(LibraryView::Recent, &projectionError));
            if (projectionError.isEmpty())
            {
                ui->recentPage->reFresh(recentMusicList);
            }
            else
            {
                qWarning() << "Unable to refresh recent projection:" << projectionError;
            }
        }
        else
        {
            qWarning() << "Unable to record LibraryCore playback:" << error;
        }
    }
    else if (!m_restoringPlayback)
    {
        playbackHistory.record(item,
                               &recentMusicList,
                               ui->recentPage);
    }

    lyricsTimeline.loadForTrack(
        item.url.isLocalFile() ? item.url.toLocalFile() : QString(),
        item.lyricUrl, item.title, item.artist);
    updateImmersiveLyrics(0);
}


void QtMusic::onMusicSliderChanged(float ration)
{
    if (playbackCoordinator)
    {
        playbackCoordinator->seekRatio(ration);
    }
}


void QtMusic::onPlaybackMetadataAvailableChanged(bool available)
{
    if (!available || !playbackCoordinator)
    {
        return;
    }

    const QVariant coverimage =
        playbackCoordinator->metadata(QStringLiteral("ThumbnailImage"));
    if(coverimage.isValid())
    {
        QImage image = coverimage.value<QImage>();
        const QPixmap cover = QPixmap::fromImage(image);
        ui->musicCover->setPixmap(cover);
        if (immersivePlaybackPage)
        {
            immersivePlaybackPage->setCoverPixmap(cover);
        }
        if (currentPage)
        {
            currentPage->setMusicImage(cover);
        }
    }
    ui->musicCover->setScaledContents(true);
}





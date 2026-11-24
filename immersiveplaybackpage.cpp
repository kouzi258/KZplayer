#include "immersiveplaybackpage.h"

#include "ambientbackgroundwidget.h"
#include "audiohorizonwidget.h"
#include "musicslider.h"
#include "themediconbutton.h"
#include "vinylrecordwidget.h"
#include "widgets/elidedlabel.h"

#include <QAbstractItemView>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QShortcut>
#include <QShowEvent>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QStyle>
#include "widgets/pagetransitioncontroller.h"
#include <QVBoxLayout>
#include <QWindow>

namespace
{
QString playbackTimeText(qint64 milliseconds)
{
    const qint64 normalized = qMax<qint64>(0, milliseconds);
    return QStringLiteral("%1:%2")
        .arg(normalized / 60000, 2, 10, QChar('0'))
        .arg(normalized / 1000 % 60, 2, 10, QChar('0'));
}

ThemedIconButton* transportButton(QWidget* parent,
                                  const QString& iconStem,
                                  int extent,
                                  const QString& toolTip)
{
    auto* button = new ThemedIconButton(parent);
    button->setIconStem(iconStem);
    button->setIconSize(QSize(qMax(20, extent / 2),
                              qMax(20, extent / 2)));
    button->setFixedSize(extent, extent);
    button->setFlat(true);
    button->setToolTip(toolTip);
    return button;
}
}

ImmersivePlaybackPage::ImmersivePlaybackPage(QWidget* parent)
    : ThemeAwareWidget(parent)
    , m_background(new AmbientBackgroundWidget(this))
    , m_content(new QWidget(this))
    , m_rootLayout(new QVBoxLayout(m_content))
    , m_bodyLayout(new QHBoxLayout)
    , m_lyricsColumn(new QWidget(m_content))
    , m_centerColumn(new QWidget(m_content))
    , m_queueColumn(new QFrame(m_content))
    , m_trackMeta(new QFrame(m_centerColumn))
    , m_transportBar(new QFrame(m_centerColumn))
    , m_playbackDock(new QFrame(m_centerColumn))
    , m_progressRow(new QWidget(m_playbackDock))
    , m_dockLayout(new QGridLayout(m_playbackDock))
    , m_lyricsView(new ImmersiveLyricsView(m_lyricsColumn))
    , m_vinyl(new VinylRecordWidget(m_content))
    , m_audioHorizon(new AudioHorizonWidget(m_content))
    , m_trackStateLabel(new QLabel(QStringLiteral("等待播放"), m_content))
    , m_titleLabel(new ElidedLabel(m_content))
    , m_artistLabel(new ElidedLabel(m_content))
    , m_errorLabel(new QLabel(m_content))
    , m_currentTimeLabel(new QLabel(QStringLiteral("00:00"), m_content))
    , m_durationLabel(new QLabel(QStringLiteral("00:00"), m_content))
    , m_compactLyricLabel(new QLabel(QStringLiteral("当前歌曲暂无歌词"), m_content))
    , m_queueCountLabel(new QLabel(m_queueColumn))
    , m_progressSlider(new MusicSlider(m_content))
    , m_modeButton(transportButton(m_content,
                                   QStringLiteral("shuffle_2"),
                                   42,
                                   QStringLiteral("切换播放模式")))
    , m_previousButton(transportButton(m_content,
                                       QStringLiteral("up"),
                                       50,
                                       QStringLiteral("上一首")))
    , m_playButton(transportButton(m_content,
                                   QStringLiteral("play_2"),
                                   72,
                                   QStringLiteral("播放")))
    , m_nextButton(transportButton(m_content,
                                   QStringLiteral("down"),
                                   50,
                                   QStringLiteral("下一首")))
    , m_closeButton(new QPushButton(QStringLiteral("返回曲库"), m_content))
    , m_visualizerButton(new QPushButton(QStringLiteral("音乐可视化"), m_content))
    , m_visualizationStack(new QStackedWidget(m_centerColumn))
    , m_queueList(new QListWidget(m_queueColumn))
    , m_volumeSlider(new QSlider(Qt::Horizontal, m_queueColumn))
{
    setObjectName(QStringLiteral("immersivePlaybackPage"));
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_StyledBackground, false);
    setAttribute(Qt::WA_NoMousePropagation);
    setMinimumSize(0, 0);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);

    m_background->setObjectName(QStringLiteral("immersiveBackground"));
    m_content->setObjectName(QStringLiteral("immersiveContent"));
    m_lyricsColumn->setObjectName(QStringLiteral("immersiveLyricsColumn"));
    m_centerColumn->setObjectName(QStringLiteral("immersiveCenterColumn"));
    m_queueColumn->setObjectName(QStringLiteral("immersiveQueuePanel"));
    m_queueColumn->setProperty("queuePanel", true);
    m_trackMeta->setObjectName(QStringLiteral("immersiveTrackMeta"));
    m_transportBar->setObjectName(QStringLiteral("immersiveTransportBar"));
    m_playbackDock->setObjectName(QStringLiteral("immersivePlaybackDock"));
    m_progressRow->setObjectName(QStringLiteral("immersiveProgressRow"));
    m_queueList->setObjectName(QStringLiteral("immersiveQueueList"));
    m_closeButton->setObjectName(QStringLiteral("immersiveBackButton"));
    m_titleLabel->setObjectName(QStringLiteral("immersiveTrackTitle"));
    m_titleLabel->setText(QStringLiteral("未在播放"));
    m_artistLabel->setText(QStringLiteral("从曲库选择一首音乐"));
    m_trackStateLabel->setObjectName(QStringLiteral("immersiveTrackState"));
    m_errorLabel->setObjectName(QStringLiteral("immersivePlaybackError"));
    m_compactLyricLabel->setObjectName(QStringLiteral("immersiveCompactLyric"));

    auto* brandLabel = new QLabel(QStringLiteral("此刻的音乐"),
                                  m_content);
    brandLabel->setProperty("textRole", QStringLiteral("utility"));
    brandLabel->setObjectName(QStringLiteral("immersiveBrand"));
    m_closeButton->setMinimumSize(74, 36);

    auto* headerLayout = new QHBoxLayout;
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->addWidget(brandLabel);
    headerLayout->addStretch(1);
    m_visualizerButton->setObjectName(QStringLiteral("immersiveVisualizerToggle"));
    m_visualizerButton->setCheckable(true);
    m_visualizerButton->setMinimumSize(110, 36);
    m_visualizerButton->setVisible(false);
    headerLayout->addWidget(m_visualizerButton);
    headerLayout->addWidget(m_closeButton);
    connect(m_visualizerButton, &QPushButton::toggled, this, [this](bool enabled) {
        if (enabled) emit visualizationRequested();
        else m_visualizationStack->setCurrentIndex(0);
        m_visualizerButton->setText(enabled ? QStringLiteral("切换到歌词") : QStringLiteral("音乐可视化"));
        updateResponsiveLayout();
        PageTransitionController::install(m_centerColumn)->reveal();
    });

    auto* lyricsLayout = new QVBoxLayout(m_lyricsColumn);
    lyricsLayout->setContentsMargins(0, 0, 0, 0);
    lyricsLayout->addWidget(m_lyricsView, 1);
    connect(m_lyricsView, &ImmersiveLyricsView::lineSeekRequested,
            this, &ImmersivePlaybackPage::lyricSeekRequested);

    auto* centerLayout = new QVBoxLayout(m_centerColumn);
    centerLayout->setContentsMargins(0, 0, 0, 0);
    centerLayout->setSpacing(18);
    m_visualizationStack->setObjectName(QStringLiteral("immersiveVisualizationStack"));
    m_visualizationStack->setProperty("immersiveVisualizationHost", true);
    m_visualizationStack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    auto* recordPage = new QWidget(m_visualizationStack);
    auto* recordLayout = new QVBoxLayout(recordPage);
    recordLayout->setContentsMargins(0, 0, 0, 0);
    recordLayout->addStretch(1);
    m_visualizationStack->addWidget(recordPage);
    centerLayout->addWidget(m_visualizationStack, 1);
    m_vinyl->setMaximumSize(380, 380);
    recordLayout->addWidget(m_vinyl, 0, Qt::AlignCenter);
    m_audioHorizon->setObjectName(
        QStringLiteral("immersiveAudioHorizon"));
    recordLayout->addWidget(m_audioHorizon);
    recordLayout->addStretch(1);

    m_trackStateLabel->setAlignment(Qt::AlignCenter);
    m_trackStateLabel->setProperty("textRole", QStringLiteral("utility"));
    m_titleLabel->setAlignment(Qt::AlignCenter);
    m_titleLabel->setProperty("textRole", QStringLiteral("title"));
    m_titleLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_artistLabel->setAlignment(Qt::AlignCenter);
    m_artistLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_errorLabel->setAlignment(Qt::AlignCenter);
    m_errorLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_errorLabel->setWordWrap(true);
    m_errorLabel->hide();

    m_compactLyricLabel->setAlignment(Qt::AlignCenter);
    m_compactLyricLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_compactLyricLabel->setMinimumHeight(32);
    m_compactLyricLabel->hide();
    auto* trackMetaLayout = new QVBoxLayout(m_trackMeta);
    trackMetaLayout->setContentsMargins(10, 8, 10, 8);
    trackMetaLayout->setSpacing(2);
    trackMetaLayout->addWidget(m_trackStateLabel);
    trackMetaLayout->addWidget(m_titleLabel);
    trackMetaLayout->addWidget(m_artistLabel);
    trackMetaLayout->addWidget(m_errorLabel);
    trackMetaLayout->addWidget(m_compactLyricLabel);
    auto* progressLayout = new QHBoxLayout(m_progressRow);
    progressLayout->setContentsMargins(0, 0, 0, 0);
    progressLayout->setSpacing(10);
    m_currentTimeLabel->setProperty("textRole", QStringLiteral("utility"));
    m_durationLabel->setProperty("textRole", QStringLiteral("utility"));
    progressLayout->addWidget(m_currentTimeLabel);
    progressLayout->addWidget(m_progressSlider, 1);
    progressLayout->addWidget(m_durationLabel);

    m_playButton->setProperty("primaryTransport", true);
    auto* transportLayout = new QHBoxLayout(m_transportBar);
    transportLayout->setContentsMargins(6, 3, 6, 3);
    transportLayout->setSpacing(14);
    transportLayout->addStretch(1);
    transportLayout->addWidget(m_modeButton);
    transportLayout->addWidget(m_previousButton);
    transportLayout->addWidget(m_playButton);
    transportLayout->addWidget(m_nextButton);
    transportLayout->addStretch(1);
    m_dockLayout->setContentsMargins(0, 0, 0, 0);
    m_dockLayout->setSpacing(9);
    m_dockLayout->addWidget(m_trackMeta, 0, 0, 1, 2);
    m_dockLayout->addWidget(m_progressRow, 1, 0, 1, 2);
    m_dockLayout->addWidget(m_transportBar, 2, 0, 1, 2);
    centerLayout->addWidget(m_playbackDock);

    auto* queueTitle = new QLabel(QStringLiteral("接下来播放"), m_queueColumn);
    queueTitle->setProperty("textRole", QStringLiteral("subtitle"));
    m_queueCountLabel->setProperty("textRole", QStringLiteral("secondary"));
    auto* queueHeader = new QHBoxLayout;
    queueHeader->addWidget(queueTitle);
    queueHeader->addStretch(1);
    queueHeader->addWidget(m_queueCountLabel);

    m_queueList->setFrameShape(QFrame::NoFrame);
    m_queueList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_queueList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_queueList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_queueList->setSpacing(3);

    auto* volumeLabel = new QLabel(QStringLiteral("音量"), m_queueColumn);
    volumeLabel->setProperty("textRole", QStringLiteral("utility"));
    m_volumeSlider->setRange(0, 100);
    m_volumeSlider->setValue(20);
    auto* volumeLayout = new QHBoxLayout;
    volumeLayout->setSpacing(10);
    volumeLayout->addWidget(volumeLabel);
    volumeLayout->addWidget(m_volumeSlider, 1);

    auto* queueLayout = new QVBoxLayout(m_queueColumn);
    queueLayout->setContentsMargins(18, 18, 18, 18);
    queueLayout->setSpacing(12);
    queueLayout->addLayout(queueHeader);
    queueLayout->addWidget(m_queueList, 1);
    queueLayout->addLayout(volumeLayout);

    m_bodyLayout->setContentsMargins(0, 0, 0, 0);
    m_bodyLayout->setSpacing(26);
    m_bodyLayout->addWidget(m_lyricsColumn, 30);
    m_bodyLayout->addWidget(m_centerColumn, 44);
    m_bodyLayout->addWidget(m_queueColumn, 26);

    m_rootLayout->setContentsMargins(38, 24, 38, 28);
    m_rootLayout->setSpacing(14);
    m_rootLayout->addLayout(headerLayout);
    m_rootLayout->addLayout(m_bodyLayout, 1);

    connect(m_closeButton,
            &QPushButton::clicked,
            this,
            &ImmersivePlaybackPage::closeRequested);
    auto* closeShortcut = new QShortcut(
        QKeySequence(Qt::Key_Escape),
        this);
    closeShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(closeShortcut,
            &QShortcut::activated,
            this,
            &ImmersivePlaybackPage::closeRequested);
    connect(m_playButton,
            &QPushButton::clicked,
            this,
            &ImmersivePlaybackPage::togglePlaybackRequested);
    connect(m_previousButton,
            &QPushButton::clicked,
            this,
            &ImmersivePlaybackPage::previousRequested);
    connect(m_nextButton,
            &QPushButton::clicked,
            this,
            &ImmersivePlaybackPage::nextRequested);
    connect(m_modeButton,
            &QPushButton::clicked,
            this,
            &ImmersivePlaybackPage::playbackModeRequested);
    connect(m_progressSlider,
            &MusicSlider::setMusicSliderPositon,
            this,
            [this](float ratio) {
        emit seekRequested(ratio);
    });
    connect(m_progressSlider,
            &MusicSlider::seekPreviewed,
            this,
            [this](float ratio) {
        emit seekPreviewRequested(ratio);
    });
    connect(m_volumeSlider,
            &QSlider::valueChanged,
            this,
            [this](int volume) {
        emit volumeRequested(volume);
    });
    connect(m_queueList,
            &QListWidget::itemDoubleClicked,
            this,
            [this](QListWidgetItem* item) {
        if (item)
        {
            emit queueIndexRequested(
                item->data(Qt::UserRole).toInt());
        }
    });

    hide();
}

void ImmersivePlaybackPage::setVisualizerAvailable(bool available)
{
    if (!available) m_visualizerButton->setChecked(false);
    m_visualizerButton->setVisible(available);
}

void ImmersivePlaybackPage::showVisualization()
{
    if (!m_visualizerButton->isHidden()) m_visualizerButton->setChecked(true);
}

void ImmersivePlaybackPage::showPage()
{
    const bool wasVisible = isVisible();
    if (parentWidget())
    {
        move(0, 0);
        resize(parentWidget()->size());
    }
    show();
    raise();
    setFocus(Qt::OtherFocusReason);
    m_vinyl->setPlaying(
        m_playbackSnapshot.status == PlaybackStatus::Playing);
    if (!wasVisible) PageTransitionController::install(this)->reveal();
}

void ImmersivePlaybackPage::hidePage()
{
    hide();
}

bool ImmersivePlaybackPage::isPageVisible() const
{
    return isVisible();
}

void ImmersivePlaybackPage::renderPlayback(
    const PlaybackSnapshot& snapshot)
{
    m_playbackSnapshot = snapshot;
    const bool hasCurrent = snapshot.hasCurrent;
    m_titleLabel->setText(
        hasCurrent && !snapshot.currentItem.title.isEmpty()
            ? snapshot.currentItem.title
            : QStringLiteral("未在播放"));
    m_artistLabel->setText(
        hasCurrent
            ? trackSubtitle(snapshot.currentItem)
            : QStringLiteral("从曲库选择一首音乐"));
    m_titleLabel->setToolTip(m_titleLabel->text());
    m_artistLabel->setToolTip(m_artistLabel->text());

    switch (snapshot.status)
    {
    case PlaybackStatus::Resolving:
        m_trackStateLabel->setText(QStringLiteral("正在解析媒体"));
        break;
    case PlaybackStatus::Recovering:
        m_trackStateLabel->setText(
            QStringLiteral("正在恢复 %1/%2")
                .arg(snapshot.recoveryAttempt)
                .arg(snapshot.recoveryMaxAttempts));
        break;
    case PlaybackStatus::Opening:
        m_trackStateLabel->setText(QStringLiteral("正在打开"));
        break;
    case PlaybackStatus::Buffering:
        m_trackStateLabel->setText(QStringLiteral("正在缓冲"));
        break;
    case PlaybackStatus::Playing:
        m_trackStateLabel->setText(QStringLiteral("正在播放"));
        break;
    case PlaybackStatus::Paused:
        m_trackStateLabel->setText(QStringLiteral("已暂停"));
        break;
    case PlaybackStatus::Failed:
        m_trackStateLabel->setText(QStringLiteral("播放遇到问题"));
        break;
    case PlaybackStatus::Stopped:
        m_trackStateLabel->setText(QStringLiteral("准备播放"));
        break;
    case PlaybackStatus::Ended:
        m_trackStateLabel->setText(QStringLiteral("播放结束"));
        break;
    case PlaybackStatus::Empty:
    default:
        m_trackStateLabel->setText(QStringLiteral("等待播放"));
        break;
    }

    m_errorLabel->setText(snapshot.errorText);
    m_errorLabel->setVisible(!snapshot.errorText.isEmpty());
    m_currentTimeLabel->setText(playbackTimeText(snapshot.positionMs));
    m_durationLabel->setText(playbackTimeText(snapshot.durationMs));
    m_progressSlider->setStep(
        snapshot.durationMs > 0
            ? static_cast<float>(snapshot.positionMs)
                / static_cast<float>(snapshot.durationMs)
            : 0.0F);
    {
        const QSignalBlocker blocker(m_volumeSlider);
        m_volumeSlider->setValue(snapshot.muted ? 0 : snapshot.volume);
    }

    m_playButton->setIconStem(
        snapshot.status == PlaybackStatus::Playing
                || snapshot.status == PlaybackStatus::Recovering
            ? QStringLiteral("play_on")
            : QStringLiteral("play_2"));
    m_playButton->setToolTip(
        snapshot.status == PlaybackStatus::Playing
                || snapshot.status == PlaybackStatus::Recovering
            ? QStringLiteral("暂停")
            : QStringLiteral("播放"));
    switch (snapshot.mode)
    {
    case PlaybackMode::Loop:
        m_modeButton->setIconStem(QStringLiteral("list_play"));
        m_modeButton->setToolTip(QStringLiteral("列表循环"));
        break;
    case PlaybackMode::RepeatOne:
        m_modeButton->setIconStem(QStringLiteral("single_play"));
        m_modeButton->setToolTip(QStringLiteral("单曲循环"));
        break;
    case PlaybackMode::Random:
    default:
        m_modeButton->setIconStem(QStringLiteral("shuffle_2"));
        m_modeButton->setToolTip(QStringLiteral("随机播放"));
        break;
    }

    m_playButton->setEnabled(hasCurrent);
    m_previousButton->setEnabled(hasCurrent);
    m_nextButton->setEnabled(hasCurrent);
    m_modeButton->setEnabled(hasCurrent);
    m_progressSlider->setEnabled(hasCurrent && snapshot.durationMs > 0);
    m_vinyl->setPlaying(
        snapshot.status == PlaybackStatus::Playing);
    if (snapshot.status == PlaybackStatus::Empty
        || snapshot.status == PlaybackStatus::Stopped
        || snapshot.status == PlaybackStatus::Recovering
        || snapshot.status == PlaybackStatus::Ended
        || snapshot.status == PlaybackStatus::Failed)
    {
        resetAudioAnalysis();
    }
    updateQueueSelection(snapshot.currentIndex);
}

void ImmersivePlaybackPage::renderQueue(
    const PlaybackQueueSnapshot& snapshot)
{
    if (snapshot.revision == m_queueRevision
        && !m_queueCountLabel->text().isEmpty())
    {
        updateQueueSelection(snapshot.currentIndex);
        return;
    }
    m_queueRevision = snapshot.revision;
    m_queueCountLabel->setText(
        QStringLiteral("%1 首").arg(snapshot.items.size()));

    QVector<QString> identity;
    identity.reserve(snapshot.items.size());
    for (const PlaybackQueueItem& item : snapshot.items)
    {
        identity.append(item.musicId + QLatin1Char('|')
                        + item.url.toString(QUrl::FullyEncoded));
    }

    if (identity != m_queueIdentity)
    {
        m_queueIdentity = identity;
        m_queueList->clear();
        for (int index = 0; index < snapshot.items.size(); ++index)
        {
            const PlaybackQueueItem& item = snapshot.items.at(index);
            const QString title = item.title.isEmpty()
                ? QStringLiteral("未知歌曲")
                : item.title;
            const QString artist = item.artist.isEmpty()
                ? QStringLiteral("未知歌手")
                : item.artist;
            const QString detail = item.durationMs > 0
                ? QStringLiteral("%1  ·  %2")
                      .arg(artist)
                      .arg(playbackTimeText(item.durationMs))
                : artist;
            auto* listItem = new QListWidgetItem(
                QStringLiteral("%1   %2\n      %3")
                    .arg(index + 1, 2, 10, QChar('0'))
                    .arg(title)
                    .arg(detail),
                m_queueList);
            listItem->setData(Qt::UserRole, index);
            listItem->setSizeHint(QSize(220, 56));
        }
    }
    updateQueueSelection(snapshot.currentIndex);
}

void ImmersivePlaybackPage::renderLyrics(
    const ImmersiveLyricsSnapshot& snapshot)
{
    m_lyricsView->renderLyrics(snapshot);
    m_compactLyricLabel->setText(!snapshot.hasLyrics
        ? QStringLiteral("当前歌曲暂无歌词")
        : snapshot.currentTimeMs < 0 ? QStringLiteral("歌词即将开始")
        : snapshot.currentLine.isEmpty() ? QStringLiteral("♪")
        : QString(snapshot.currentLine).replace(QLatin1Char('\n'), QStringLiteral(" / ")));
}

void ImmersivePlaybackPage::setCoverPixmap(const QPixmap& cover)
{
    m_background->setCoverPixmap(cover);
    m_vinyl->setCoverPixmap(cover);
}

void ImmersivePlaybackPage::setVisualActivity(bool active)
{
    m_background->setAnimationEnabled(active);
    m_vinyl->setAnimationEnabled(active);
}

void ImmersivePlaybackPage::renderAudioAnalysis(
    const AudioAnalysis::Frame& frame)
{
    if (!isVisible()
        || frame.sessionId == 0
        || frame.sessionId != m_playbackSnapshot.sessionId)
    {
        return;
    }

    constexpr float Response = 0.28F;
    m_smoothedRms +=
        (frame.rms - m_smoothedRms) * Response;
    m_smoothedPeak +=
        (frame.peak - m_smoothedPeak) * Response;
    m_smoothedBeat +=
        (frame.beatStrength - m_smoothedBeat) * 0.36F;
    for (int band = 0;
         band < AudioAnalysis::SpectrumBandCount;
         ++band)
    {
        float& smoothed =
            m_smoothedBands[static_cast<std::size_t>(band)];
        smoothed +=
            (frame.bands[static_cast<std::size_t>(band)]
             - smoothed)
            * Response;
    }

    m_vinyl->setAudioEnergy(m_smoothedRms, m_smoothedPeak);
    m_background->setAudioEnergy(m_smoothedRms, m_smoothedBeat);
    m_audioHorizon->setLevels(
        m_smoothedBands,
        m_smoothedRms,
        m_smoothedBeat);
}

void ImmersivePlaybackPage::resetAudioAnalysis()
{
    m_smoothedRms = 0.0F;
    m_smoothedPeak = 0.0F;
    m_smoothedBeat = 0.0F;
    m_smoothedBands.fill(0.0F);
    m_vinyl->setAudioEnergy(0.0, 0.0);
    m_background->setAudioEnergy(0.0, 0.0);
    m_audioHorizon->reset();
}

void ImmersivePlaybackPage::keyPressEvent(QKeyEvent* event)
{
    if (event && event->key() == Qt::Key_Escape)
    {
        emit closeRequested();
        event->accept();
        return;
    }
    ThemeAwareWidget::keyPressEvent(event);
}

void ImmersivePlaybackPage::mousePressEvent(QMouseEvent* event)
{
    constexpr int DragRegionHeight = 96;
    QWidget* hostWindow = window();
    QWindow* nativeWindow = hostWindow
        ? hostWindow->windowHandle()
        : nullptr;
    if (event
        && event->button() == Qt::LeftButton
        && event->position().y() <= DragRegionHeight
        && nativeWindow
        && nativeWindow->startSystemMove())
    {
        event->accept();
        return;
    }

    ThemeAwareWidget::mousePressEvent(event);
}

void ImmersivePlaybackPage::resizeEvent(QResizeEvent* event)
{
    ThemeAwareWidget::resizeEvent(event);
    m_background->setGeometry(rect());
    m_content->setGeometry(rect());
    m_content->raise();
    updateResponsiveLayout();
}

void ImmersivePlaybackPage::showEvent(QShowEvent* event)
{
    ThemeAwareWidget::showEvent(event);
    m_background->setGeometry(rect());
    m_content->setGeometry(rect());
    m_content->raise();
    updateResponsiveLayout();
}

void ImmersivePlaybackPage::updateResponsiveLayout()
{
    const bool visualization = m_visualizerButton->isChecked();
    const bool showQueue = !visualization && width() >= 1180;
    const bool showLyrics = !visualization && width() >= 820;
    m_queueColumn->setVisible(showQueue);
    m_lyricsColumn->setVisible(showLyrics);
    m_compactLyricLabel->setVisible(!visualization && !showLyrics);
    if (m_playbackDock->property("visualization").toBool() != visualization) {
        m_playbackDock->setProperty("visualization", visualization);
        m_titleLabel->setProperty("compact", visualization);
        for (QWidget* widget : {static_cast<QWidget*>(m_playbackDock), static_cast<QWidget*>(m_titleLabel)}) {
            widget->style()->unpolish(widget);
            widget->style()->polish(widget);
        }
        m_dockLayout->removeWidget(m_trackMeta);
        m_dockLayout->removeWidget(m_transportBar);
        m_dockLayout->removeWidget(m_progressRow);
        m_dockLayout->setContentsMargins(visualization ? 20 : 0, visualization ? 12 : 0,
                                       visualization ? 20 : 0, visualization ? 12 : 0);
        m_dockLayout->setColumnStretch(0, 1);
        m_dockLayout->setColumnStretch(1, visualization ? 0 : 1);
        m_dockLayout->addWidget(m_trackMeta, 0, 0, 1, visualization ? 1 : 2);
        m_dockLayout->addWidget(m_transportBar, visualization ? 0 : 2, visualization ? 1 : 0, 1, visualization ? 1 : 2);
        m_dockLayout->addWidget(m_progressRow, 1, 0, 1, 2);
        m_trackMeta->layout()->setContentsMargins(visualization ? 0 : 10, visualization ? 0 : 8,
                                                visualization ? 12 : 10, visualization ? 0 : 8);
        const auto alignment = visualization ? Qt::AlignLeft | Qt::AlignVCenter : Qt::AlignCenter;
        for (auto* label : {m_trackStateLabel, m_titleLabel, m_artistLabel, m_errorLabel}) label->setAlignment(alignment);
        m_playButton->setFixedSize(visualization ? 56 : 72, visualization ? 56 : 72);
        m_playButton->setIconSize(visualization ? QSize(28,28) : QSize(36,36));
        for (auto* button : {m_previousButton, m_nextButton}) button->setFixedSize(visualization ? 42 : 50, visualization ? 42 : 50);
    }
    m_bodyLayout->setSpacing(width() < 1200 ? 16 : 26);
    m_bodyLayout->setStretch(0, showQueue ? 30 : 36);
    m_bodyLayout->setStretch(1, showQueue ? 44 : 64);
    m_bodyLayout->setStretch(2, showQueue ? 26 : 0);

    const int horizontalMargin = width() < 900 ? 18 : 38;
    const int verticalMargin = height() < 700 ? 14 : 24;
    m_rootLayout->setContentsMargins(horizontalMargin,
                                     verticalMargin,
                                     horizontalMargin,
                                     verticalMargin);
    const int recordExtent = qBound(
        250,
        qMin(width() / (showQueue ? 4 : 3), height() / 2),
        380);
    m_vinyl->setMaximumSize(recordExtent, recordExtent);
}

void ImmersivePlaybackPage::updateQueueSelection(int index)
{
    if (index < 0 || index >= m_queueList->count())
    {
        if (m_queueList->currentRow() != -1)
        {
            m_queueList->setCurrentRow(-1);
        }
        return;
    }
    if (m_queueList->currentRow() == index)
    {
        return;
    }
    m_queueList->setCurrentRow(index);
    if (QListWidgetItem* item = m_queueList->item(index))
    {
        m_queueList->scrollToItem(
            item,
            QAbstractItemView::PositionAtCenter);
    }
}

QString ImmersivePlaybackPage::trackSubtitle(
    const PlaybackQueueItem& item) const
{
    QStringList parts;
    if (!item.artist.isEmpty())
    {
        parts.append(item.artist);
    }
    if (!item.album.isEmpty())
    {
        parts.append(item.album);
    }
    return parts.isEmpty()
        ? QStringLiteral("未知歌手")
        : parts.join(QStringLiteral("  ·  "));
}

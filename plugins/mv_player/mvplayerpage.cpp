#include "widgets/pageinsets.h"
#include "mvplayerpage.h"
#include "mvcatalogwidget.h"
#include "mvplayercontrols.h"
#include "widgets/elidedlabel.h"

#include <QDialog>
#include <QCursor>
#include <QTimer>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHideEvent>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QPlatformSurfaceEvent>
#include <QPushButton>
#include <QSignalBlocker>
#include <QScopedValueRollback>
#include <QStackedLayout>
#include <QTabWidget>
#include <QUuid>
#include <QVBoxLayout>
#include <QWindow>
#include <functional>

namespace {
class MvFullScreenDialog final : public QDialog
{
public:
    MvFullScreenDialog(QWidget* parent, std::function<void()> exitFullScreen)
        : QDialog(parent, Qt::Window), m_exitFullScreen(std::move(exitFullScreen)) {}
    // QDialog::reject hides/destroys the native output before finished().
    // Transfer the surface while the old window and playback state still exist.
    void reject() override { m_exitFullScreen(); }
private:
    std::function<void()> m_exitFullScreen;
};

bool playingOrOpening(MvVideoBackend::State state)
{
    return state == MvVideoBackend::State::Playing || state == MvVideoBackend::State::Opening
        || state == MvVideoBackend::State::Buffering;
}
}

MvPlayerPage::MvPlayerPage(QWidget* parent)
    : QWidget(parent), m_backend(new MvVideoBackend(this))
{
    setObjectName(QStringLiteral("mvPlayerPage"));
    setProperty("motionDisabled", true);
    setProperty("pluginPage", true);
    setAcceptDrops(true);
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(12, 12, 12, 12);
    PageInsets::apply(this);
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("mvPlayerTabs"));
    m_tabs->setUsesScrollButtons(true);
    rootLayout->addWidget(m_tabs);
    auto* videoPage = new QWidget(m_tabs);
    m_tabs->addTab(videoPage, QStringLiteral("播放视频"));
    m_layout = new QVBoxLayout(videoPage);
    m_layout->setContentsMargins(0, 12, 0, 0);
    m_layout->setSpacing(10);

    auto* returnAudio = new QPushButton(tr("返回音乐"), m_tabs);
    returnAudio->setObjectName(QStringLiteral("mvReturnToAudio"));
    returnAudio->setCursor(Qt::PointingHandCursor);
    m_tabs->setCornerWidget(returnAudio);
    connect(returnAudio, &QPushButton::clicked, this, [this] {
        m_catalog->cancelResolution(true);
        if (m_backend->hasMedia()) pausePlayback();
        emit audioRequested();
    });

    auto* sourceRow = new QHBoxLayout;
    auto* local = new QPushButton(tr("打开本地视频"), videoPage);
    local->setObjectName(QStringLiteral("mvOpenLocal"));
    local->setCursor(Qt::PointingHandCursor);
    m_address = new QLineEdit(videoPage);
    m_address->setObjectName(QStringLiteral("mvSourceAddress"));
    m_address->setAccessibleName(tr("视频地址或本地文件路径"));
    m_address->setPlaceholderText(tr("粘贴视频、直播地址或本地路径，按回车播放"));
    m_address->setClearButtonEnabled(true);
    auto* open = new QPushButton(tr("播放地址"), videoPage);
    open->setObjectName(QStringLiteral("mvOpenStream"));
    open->setCursor(Qt::PointingHandCursor);
    open->setEnabled(false);
    connect(m_address, &QLineEdit::textChanged, open,
            [open](const QString& value) { open->setEnabled(!value.trimmed().isEmpty()); });
    sourceRow->addWidget(local);
    sourceRow->addWidget(m_address, 1);
    sourceRow->addWidget(open);
    m_layout->addLayout(sourceRow);
    m_catalog = new MvCatalogWidget(this);
    m_tabs->addTab(m_catalog, QStringLiteral("MV 视频库"));
    m_tabs->setTabVisible(1, false);
    connect(m_catalog, &MvCatalogWidget::sourceRequested, this, [this](const QUrl& url) {
        QScopedValueRollback<bool> bound(m_openingBoundSource, true);
        m_tabs->setCurrentIndex(0);
        openSource(url, m_catalog->resolvedTitle());
    });
    connect(m_catalog, &MvCatalogWidget::resolutionChanged, this, [this] { updateControls(); notifyVideoChanged(); });

    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (index == 1 && !m_fullScreen && playingOrOpening(m_backend->state()))
            pausePlayback();
    });

    m_surface = new QWidget(videoPage);
    m_surface->setObjectName(QStringLiteral("mvPlayerSurface"));
    m_surface->setFocusPolicy(Qt::StrongFocus);
    auto* surfaceLayout = new QVBoxLayout(m_surface);
    surfaceLayout->setContentsMargins(0, 0, 0, 0);
    surfaceLayout->setSpacing(6);
    m_info = new QWidget(m_surface);
    auto* caption = new QHBoxLayout(m_info);
    caption->setContentsMargins(1, 0, 1, 0);
    m_title = new ElidedLabel(m_info);
    m_title->setObjectName(QStringLiteral("mvMediaTitle"));
    m_title->setTextFormat(Qt::PlainText);
    m_status = new ElidedLabel(m_info);
    m_status->setObjectName(QStringLiteral("mvStatus"));
    m_status->setTextFormat(Qt::PlainText);
    m_status->setProperty("textRole", QStringLiteral("secondary"));
    m_status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_status->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    caption->addWidget(m_title, 1);
    caption->addWidget(m_status);
    surfaceLayout->addWidget(m_info);

    m_stage = new QStackedLayout;
    m_poster = new MvPoster(m_surface);
    m_stage->addWidget(m_poster);
    m_video = new QFrame(m_surface);
    m_video->setObjectName(QStringLiteral("mvVideoOutput"));
    m_video->setAttribute(Qt::WA_DontCreateNativeAncestors);
    m_video->setAttribute(Qt::WA_NativeWindow);
    m_video->setMinimumSize(240, 135);
    m_video->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_video->setFocusPolicy(Qt::ClickFocus);
    m_video->setStyleSheet(QStringLiteral("#mvVideoOutput { background: black; border: none; }"));
    m_stage->addWidget(m_video);
    surfaceLayout->addLayout(m_stage, 1);

    m_position = new MvSlider(m_surface);
    m_position->setObjectName(QStringLiteral("mvPosition"));
    m_position->setAccessibleName(tr("视频播放进度"));
    m_position->setRange(0, 10000);
    surfaceLayout->addWidget(m_position);

    using Key = MvTransportButton;
    m_bar = new QWidget(m_surface);
    m_bar->setObjectName(QStringLiteral("mvControlBar"));
    auto* controls = new QHBoxLayout(m_bar);
    controls->setContentsMargins(0, 0, 0, 0);
    controls->setSpacing(6);
    m_play = new Key(Key::Play, tr("播放"), m_bar);
    m_play->setObjectName(QStringLiteral("mvPlayPause"));
    m_stop = new Key(Key::Stop, tr("停止"), m_bar);
    m_stop->setObjectName(QStringLiteral("mvStop"));
    m_stop->setToolTip(tr("停止播放"));
    m_back = new Key(Key::BackFive, tr("后退 5 秒"), m_bar);
    m_back->setObjectName(QStringLiteral("mvBackFive"));
    m_back->setToolTip(tr("后退 5 秒（←）"));
    m_forward = new Key(Key::ForwardFive, tr("前进 5 秒"), m_bar);
    m_forward->setObjectName(QStringLiteral("mvForwardFive"));
    m_forward->setToolTip(tr("前进 5 秒（→）"));
    m_time = new QLabel(m_bar);
    m_time->setObjectName(QStringLiteral("mvTime"));
    m_time->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    m_mute = new Key(Key::Volume, tr("静音"), m_bar);
    m_mute->setObjectName(QStringLiteral("mvMute"));
    m_mute->setCheckable(true);
    m_volume = new MvSlider(m_bar);
    m_volume->setObjectName(QStringLiteral("mvVolume"));
    m_volume->setAccessibleName(tr("视频音量"));
    m_volume->setToolTip(tr("音量（↑ / ↓）"));
    m_volume->setRange(0, 100);
    m_volume->setValue(m_backend->volume());
    m_volume->setMinimumWidth(60);
    m_volume->setMaximumWidth(132);
    m_level = new QLabel(m_bar);
    m_level->setObjectName(QStringLiteral("mvVolumeValue"));
    m_level->setMinimumWidth(45);
    m_level->setAlignment(Qt::AlignCenter);
    m_fullScreenButton = new Key(Key::Expand, tr("全屏"), m_bar);
    m_fullScreenButton->setObjectName(QStringLiteral("mvFullScreen"));
    m_fullScreenButton->setToolTip(tr("全屏播放（F11），Esc 退出"));
    controls->addWidget(m_play);
    controls->addWidget(m_stop);
    controls->addWidget(m_back);
    controls->addWidget(m_forward);
    controls->addSpacing(5);
    controls->addWidget(m_time);
    controls->addStretch();
    controls->addWidget(m_mute);
    controls->addWidget(m_volume);
    controls->addWidget(m_level);
    controls->addWidget(m_fullScreenButton);
    surfaceLayout->addWidget(m_bar);
    m_idleWatch = new QTimer(this);
    m_idleWatch->setObjectName(QStringLiteral("mvFullScreenIdle"));
    m_idleWatch->setInterval(120);
    connect(m_idleWatch, &QTimer::timeout, this, &MvPlayerPage::watchPointer);
    m_layout->addWidget(m_surface, 1);

    connect(m_poster, &QPushButton::clicked, this, [this] {
        if (pendingOperationCount() > 0 || playingOrOpening(m_backend->state()))
            stopPlayback();
        else if (m_backend->hasMedia())
            resumePlayback();
        else
            chooseFile();
    });
    connect(m_back, &QPushButton::clicked, this, [this] { stepBy(-5000); });
    connect(m_forward, &QPushButton::clicked, this, [this] { stepBy(5000); });
    connect(local, &QPushButton::clicked, this, &MvPlayerPage::chooseFile);
    connect(open, &QPushButton::clicked, this, &MvPlayerPage::openAddress);
    connect(m_address, &QLineEdit::returnPressed, this, &MvPlayerPage::openAddress);
    connect(m_play, &QPushButton::clicked, this, &MvPlayerPage::togglePlayback);
    connect(m_stop, &QPushButton::clicked, this, [this] { stopPlayback(); });
    connect(m_fullScreenButton, &QPushButton::clicked, this, &MvPlayerPage::toggleFullScreen);
    connect(m_volume, &QSlider::valueChanged, this, [this](int value) {
        emit controlRequested();
        m_backend->setVolume(value);
    });
    connect(m_mute, &QPushButton::toggled, this, [this](bool muted) {
        emit controlRequested();
        m_backend->setMuted(muted);
    });
    connect(m_backend, &MvVideoBackend::volumeChanged, this, [this](int value) {
        const QSignalBlocker blocker(m_volume);
        m_volume->setValue(value);
        updateSoundControls();
        emit volumeChanged(value);
    });
    connect(m_backend, &MvVideoBackend::mutedChanged, this, [this](bool muted) {
        const QSignalBlocker blocker(m_mute);
        m_mute->setChecked(muted);
        updateSoundControls();
        emit mutedChanged(muted);
    });
    connect(m_position, &QSlider::sliderReleased, this, [this] {
        if (m_position->isEnabled())
            seekPlayback(m_backend->duration() * m_position->value() / m_position->maximum());
        updateTime();
    });
    connect(m_position, &QSlider::valueChanged, this, [this](int value) {
        if (m_position->isSliderDown())
            updateTime();
        else if (m_position->isEnabled())
            seekPlayback(m_backend->duration() * value / m_position->maximum());
    });
    connect(m_backend, &MvVideoBackend::stateChanged, this, &MvPlayerPage::updateControls);
    connect(m_backend, &MvVideoBackend::positionChanged, this, &MvPlayerPage::updateTime);
    connect(m_backend, &MvVideoBackend::durationChanged, this, &MvPlayerPage::updateTime);
    connect(m_backend, &MvVideoBackend::seekableChanged, this, &MvPlayerPage::updateControls);
    connect(m_backend, &MvVideoBackend::errorOccurred, this, &MvPlayerPage::showError);
    connect(m_backend, &MvVideoBackend::stateChanged, this, &MvPlayerPage::notifyVideoChanged);
    connect(m_backend, &MvVideoBackend::positionChanged, this, &MvPlayerPage::notifyVideoChanged);
    connect(m_backend, &MvVideoBackend::durationChanged, this, &MvPlayerPage::notifyVideoChanged);
    connect(m_backend, &MvVideoBackend::seekableChanged, this, &MvPlayerPage::notifyVideoChanged);
    connect(m_backend, &MvVideoBackend::volumeChanged, this, &MvPlayerPage::notifyVideoChanged);
    connect(m_backend, &MvVideoBackend::mutedChanged, this, &MvPlayerPage::notifyVideoChanged);
    setupShortcuts();
    updateSoundControls();
    updateControls();
}

void MvPlayerPage::setupShortcuts()
{
    // The address field and catalog editor live outside this focus subtree.
    m_surface->installEventFilter(this);
    for (auto* child : m_surface->findChildren<QWidget*>())
        child->installEventFilter(this);
}

// The native VLC child can consume mouse moves before Qt sees them. A small
// visibility-scoped poll keeps the controls reachable without a global hook.
void MvPlayerPage::syncFullScreenControls()
{
    const bool watch = m_fullScreen && m_active && !m_changingOutput && !pendingOperationCount() &&
                       m_backend->state() == MvVideoBackend::State::Playing && m_surface->isVisible();
    if (!watch) {
        m_idleWatch->stop();
        setControlsHidden(false);
    } else if (!m_idleWatch->isActive()) {
        m_pointer = QCursor::pos();
        m_idleElapsed.start();
        m_idleWatch->start();
    }
}

void MvPlayerPage::setControlsHidden(bool hidden)
{
    if (hidden == m_controlsHidden)
        return;
    m_controlsHidden = hidden;
    m_bar->setVisible(!hidden);
    m_position->setVisible(!hidden);
    m_info->setVisible(!hidden && (m_stage->currentWidget() == m_video || pendingOperationCount() > 0));
    if (m_fullScreenWindow) {
        const int inset = hidden ? 0 : 12;
        m_fullScreenWindow->layout()->setContentsMargins(inset, inset, inset, inset);
    }
    if (hidden) {
        m_surface->setFocus(Qt::OtherFocusReason);
        m_video->setCursor(Qt::BlankCursor);
    } else
        m_video->unsetCursor();
}

void MvPlayerPage::watchPointer()
{
    if (!m_fullScreen || !m_surface->isVisible()) {
        syncFullScreenControls();
        return;
    }
    const auto current = QCursor::pos();
    if (current != m_pointer || m_volume->isSliderDown() || m_position->isSliderDown() ||
        (!m_controlsHidden && (m_bar->underMouse() || m_position->underMouse()))) {
        m_pointer = current;
        m_idleElapsed.restart();
        setControlsHidden(false);
    } else if (m_idleElapsed.elapsed() >= 2600)
        setControlsHidden(true);
}

void MvPlayerPage::stepBy(qint64 milliseconds)
{
    if (!m_position->isEnabled() || m_position->isSliderDown())
        return;
    seekPlayback(qBound<qint64>(0, m_backend->position() + milliseconds, m_backend->duration()));
}

void MvPlayerPage::updateSoundControls()
{
    const bool muted = m_backend->isMuted();
    m_mute->setGlyph(muted || m_backend->volume() == 0 ? MvTransportButton::Muted : MvTransportButton::Volume,
                     muted ? tr("取消静音") : tr("静音"));
    m_mute->setToolTip(m_mute->text() + tr("（M）"));
    m_level->setText(QStringLiteral("%1%").arg(m_backend->volume()));
    m_level->setEnabled(!muted);
}

MvPlayerPage::~MvPlayerPage()
{
    m_changingOutput = true;
    m_video->removeEventFilter(this);
    if (m_fullScreenWindow) m_fullScreenWindow->removeEventFilter(this);
    m_backend->shutdown(); // Stop video output before QWidget destroys its native window.
}
void MvPlayerPage::setLibrary(QObject* capability) {
    m_catalog->setLibrary(capability);
    m_tabs->setTabVisible(1, capability != nullptr);
    m_tabs->setCurrentIndex(0);
    m_catalog->hide();
}

void MvPlayerPage::setActive(bool active)
{
    QScopedValueRollback<bool> applying(m_applyingControl, true);
    m_active = active;
    if (!active) {
        m_catalog->cancelResolution(true);
        if (m_fileDialog) delete m_fileDialog.data();
        m_backend->shutdown();
        m_playbackSessionId.clear();
        m_mediaTitle.clear();
        m_address->clear();
        leaveFullScreen(false);
    }
    setEnabled(active);
    updateControls();
}
void MvPlayerPage::setVolume(int volume) { m_backend->setVolume(volume); }
void MvPlayerPage::setMuted(bool muted) { m_backend->setMuted(muted); }

void MvPlayerPage::chooseFile()
{
    openFileDialog();
}

bool MvPlayerPage::isFileDialogOpen() const
{
    return m_fileDialog && m_fileDialog->isVisible();
}

bool MvPlayerPage::openFileDialog()
{
    if (!m_active) return false;
    emit controlRequested();
    if (m_fileDialog) {
        m_fileDialog->show();
        m_fileDialog->raise();
        notifyVideoChanged();
        return true;
    }
    auto* dialog = new QFileDialog(this, QStringLiteral("打开本地视频"));
    m_fileDialog = dialog;
    dialog->setObjectName(QStringLiteral("mvFileDialog"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setOption(QFileDialog::DontUseNativeDialog);
    dialog->setFileMode(QFileDialog::ExistingFile);
    dialog->setNameFilters({QStringLiteral("视频 (*.mp4 *.mkv *.avi *.mov *.flv *.webm *.wmv *.ts *.m4v *.mpeg *.mpg *.m3u8)"),
                           QStringLiteral("所有文件 (*)")});
    connect(dialog, &QFileDialog::fileSelected, this, [this](const QString& path) {
        openSource(QUrl::fromLocalFile(path));
    });
    connect(dialog, &QFileDialog::finished, this, &MvPlayerPage::notifyVideoChanged);
    connect(dialog, &QObject::destroyed, this, &MvPlayerPage::notifyVideoChanged);
    dialog->open();
    notifyVideoChanged();
    return isFileDialogOpen();
}

void MvPlayerPage::openAddress()
{
    if (!m_active || m_address->text().trimmed().isEmpty())
        return;
    QString error;
    const QUrl source = MvVideoBackend::normalizedSource(m_address->text(), &error);
    if (source.isEmpty()) { showError(error); return; }
    openSource(source);
}

bool MvPlayerPage::openSource(const QUrl& source, const QString& title)
{
    if (!m_active) return false;
    if (!m_openingBoundSource) m_catalog->cancelResolution(true);
    QString error;
    if (!MvVideoBackend::validateSource(source, &error)) { showError(error); return false; }
    m_tabs->setCurrentIndex(0);
    bool accepted = false;
    {
        QScopedValueRollback<bool> applying(m_applyingControl, true);
        m_playbackSessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_mediaTitle = title.trimmed().isEmpty()
            ? (source.isLocalFile() ? QFileInfo(source.toLocalFile()).fileName() : source.fileName()) : title.trimmed();
        if (m_mediaTitle.isEmpty()) m_mediaTitle = QStringLiteral("网络视频");
        m_title->setText(m_mediaTitle);
        m_title->setToolTip(m_mediaTitle.toHtmlEscaped());
        m_position->cancelDrag();
        emit controlRequested();
        showPosterBeforeSwitch(true);
        bindVideoOutput();
        if (m_backend->open(source)) {
            m_address->setText(source.isLocalFile() ? source.toLocalFile()
                : title.isEmpty() ? source.toString(QUrl::FullyEncoded) : QString());
            m_backend->play();
            accepted = m_backend->state() != MvVideoBackend::State::Error;
        }
    }
    updateControls();
    notifyVideoChanged();
    if (accepted && m_surface->isVisible())
        m_surface->setFocus(Qt::OtherFocusReason);
    return accepted;
}

bool MvPlayerPage::pausePlayback()
{
    if (!m_active || !m_backend->hasMedia()) return false;
    {
        QScopedValueRollback<bool> applying(m_applyingControl, true);
        emit controlRequested();
        m_backend->pause();
    }
    notifyVideoChanged();
    return m_backend->state() != MvVideoBackend::State::Error;
}

bool MvPlayerPage::resumePlayback()
{
    if (!m_active || !m_backend->hasMedia()) return false;
    m_tabs->setCurrentIndex(0);
    {
        QScopedValueRollback<bool> applying(m_applyingControl, true);
        emit controlRequested();
        bindVideoOutput();
        m_backend->play();
    }
    notifyVideoChanged();
    return m_backend->state() != MvVideoBackend::State::Error;
}

bool MvPlayerPage::stopPlayback()
{
    const bool pending = pendingOperationCount() > 0;
    if (pending) emit controlRequested();
    m_catalog->cancelResolution(true);
    if (!m_active || !m_backend->hasMedia()) return pending;
    {
        QScopedValueRollback<bool> applying(m_applyingControl, true);
        emit controlRequested();
        showPosterBeforeSwitch(false);
        m_backend->stop();
    }
    notifyVideoChanged();
    return true;
}

void MvPlayerPage::notifyVideoChanged()
{
    if (!m_applyingControl && !m_changingOutput)
        emit videoChanged();
}

void MvPlayerPage::togglePlayback()
{
    if (!m_active) return;
    if (playingOrOpening(m_backend->state())) pausePlayback();
    else if (m_backend->hasMedia()) resumePlayback();
    else if (m_address->text().trimmed().isEmpty())
        chooseFile();
    else openAddress();
}

void MvPlayerPage::showPosterBeforeSwitch(bool opening)
{
    if (!m_surface->isVisible())
        return;
    // VLC releases its native surface synchronously. Paint the replacement
    // first so the window stays covered while the old decoder shuts down.
    setControlsHidden(false);
    m_poster->present(opening ? MvPoster::Mode::Waiting : MvPoster::Mode::Replay,
                      opening ? tr("正在打开视频…") : tr("已停止"), m_mediaTitle);
    if (m_stage->currentWidget() == m_video) {
        m_poster->setGeometry(m_video->geometry());
        m_poster->show();
        m_poster->repaint();
    }
    m_stage->setCurrentWidget(m_poster);
    m_info->hide();
    m_surface->layout()->activate();
    m_surface->repaint();
}

void MvPlayerPage::updateControls()
{
    using State = MvVideoBackend::State;
    const auto state = m_backend->state();
    const bool pending = pendingOperationCount() > 0;
    const bool playing = playingOrOpening(state);
    // Keep the poster during initial decoding, but retain the last frame on rebuffer or resume.
    const bool starting = (state == State::Opening || state == State::Buffering)
        && m_stage->currentWidget() == m_poster;
    const bool activeVideo = (playing && !starting) || state == State::Paused;
    m_play->setGlyph(playing ? MvTransportButton::Pause : MvTransportButton::Play,
                     playing ? tr("暂停") : tr("播放"));
    m_play->setToolTip(m_play->text() + tr("（空格）"));
    m_play->setEnabled(m_active && !pending);
    m_stop->setEnabled(m_active && (m_backend->hasMedia() || pending));
    m_fullScreenButton->setEnabled(m_active && (m_fullScreen || activeVideo));
    m_stage->setCurrentWidget(activeVideo ? m_video : m_poster);
    m_info->setVisible(!m_controlsHidden && (activeVideo || pending));
    if (pending) {
        m_status->setText(tr("正在准备 MV…"));
        m_poster->present(MvPoster::Mode::Waiting, tr("正在准备 MV"), tr("正在查找可用的视频源"));
    } else
        switch (state) {
        case State::Idle:
            m_title->clear();
            m_title->setToolTip({});
            m_status->setText(tr("就绪"));
            m_poster->present(MvPoster::Mode::Choose, tr("MV 放映厅"), tr("拖入视频，或在上方粘贴播放地址"));
            break;
        case State::Opening:
        case State::Buffering:
            m_status->setText(state == State::Opening ? tr("正在打开视频…") : tr("正在缓冲…"));
            if (starting)
                m_poster->present(MvPoster::Mode::Waiting, m_status->text(), m_mediaTitle);
            break;
        case State::Playing:
            m_status->setText(tr("正在播放"));
            break;
        case State::Paused:
            m_status->setText(tr("已暂停"));
            break;
        case State::Stopped:
        case State::Ended:
            m_status->setText(state == State::Stopped ? tr("已停止") : tr("播放完毕"));
            m_poster->present(MvPoster::Mode::Replay, m_status->text(), m_mediaTitle);
            break;
        case State::Error:
            showError(m_backend->errorString());
            break;
        }
    m_status->setToolTip(m_status->text());
    syncFullScreenControls();
    updateTime();
}

void MvPlayerPage::updateTime()
{
    const qint64 duration = m_backend->duration();
    const bool seekable =
        m_active && m_backend->isSeekable() && duration > 0 && !pendingOperationCount() &&
        (playingOrOpening(m_backend->state()) || m_backend->state() == MvVideoBackend::State::Paused);
    if (!seekable && m_position->isSliderDown())
        m_position->cancelDrag();
    m_position->setEnabled(seekable);
    m_back->setEnabled(seekable);
    m_forward->setEnabled(seekable);
    m_position->setDuration(seekable ? duration : 0);
    if (!m_position->isSliderDown()) {
        const QSignalBlocker blocker(m_position);
        m_position->setValue(duration > 0 ? int(m_backend->position() * m_position->maximum() / duration)
                                          : 0);
    }
    const auto position = m_position->isSliderDown()
                              ? duration * m_position->sliderPosition() / m_position->maximum()
                              : m_backend->position();
    const auto stamp = MvSlider::timeText(position) + QStringLiteral(" / ") +
                       (duration > 0 ? MvSlider::timeText(duration) : QStringLiteral("--:--"));
    m_time->setText(m_position->isSliderDown() ? tr("预览  ") + stamp : stamp);
    m_position->setAccessibleDescription(seekable ? stamp : tr("当前视频暂不支持定位"));
}

int MvPlayerPage::pendingOperationCount() const { return m_catalog->pendingOperationCount(); }
bool MvPlayerPage::seekPlayback(qint64 positionMs) {
    if (!m_active || !m_backend->hasMedia() || positionMs < 0) return false;
    emit controlRequested(); m_backend->seek(positionMs); return true;
}
void MvPlayerPage::showError(const QString& message)
{
    m_status->setText(message);
    m_status->setToolTip(message.toHtmlEscaped());
    m_info->setVisible(m_stage->currentWidget() != m_poster);
    if (m_stage->currentWidget() == m_poster)
        m_poster->present(m_backend->hasMedia() ? MvPoster::Mode::Retry : MvPoster::Mode::Unavailable,
                          tr("无法打开视频"), message);
}
void MvPlayerPage::bindVideoOutput()
{
    const WId output = m_video->winId();
    if (m_stage->currentWidget() == m_poster) {
        // A hidden QWidget defers its native resize until show. VLC measures the
        // window immediately, so size the native surface before the first frame.
        auto videoRect = m_poster->geometry();
        if (m_info->isHidden())
            videoRect.adjust(0, m_info->sizeHint().height() + m_surface->layout()->spacing(), 0, 0);
        m_video->setGeometry(videoRect);
        if (auto* window = m_video->windowHandle())
            window->resize(m_video->size());
    }
    m_backend->setVideoOutput(output);
}
void MvPlayerPage::toggleFullScreen()
{
    if (m_active && m_fullScreenButton->isEnabled())
        moveSurface(!m_fullScreen, true);
}
void MvPlayerPage::leaveFullScreen(bool resume)
{
    if (m_fullScreen) moveSurface(false, resume);
}

void MvPlayerPage::moveSurface(bool fullScreen, bool resume)
{
    if (m_changingOutput || fullScreen == m_fullScreen) return;
    setControlsHidden(false);
    m_idleWatch->stop();
    const QUrl source = m_backend->source();
    const qint64 position = m_backend->position();
    const auto state = m_backend->state();
    const bool restore = resume && (playingOrOpening(state) || state == MvVideoBackend::State::Paused);
    m_changingOutput = true;
    m_backend->setVideoOutput(0);
    if (fullScreen) {
        if (!m_fullScreenWindow) {
            m_fullScreenWindow = new MvFullScreenDialog(this, [this] { leaveFullScreen(true); });
            m_fullScreenWindow->setObjectName(QStringLiteral("mvFullScreenWindow"));
            m_fullScreenWindow->setWindowTitle(QStringLiteral("MV 播放器"));
            auto* layout = new QVBoxLayout(m_fullScreenWindow);
            layout->setContentsMargins(12, 12, 12, 12);
            m_fullScreenWindow->installEventFilter(this);
        }
        m_layout->removeWidget(m_surface);
        m_surface->setParent(m_fullScreenWindow);
        m_fullScreenWindow->layout()->addWidget(m_surface);
        m_fullScreenWindow->showFullScreen();
    } else {
        m_fullScreenWindow->layout()->removeWidget(m_surface);
        m_surface->setParent(this);
        m_layout->addWidget(m_surface, 1);
        m_fullScreenWindow->hide();
    }
    m_surface->show();
    m_fullScreen = fullScreen;
    m_fullScreenButton->setGlyph(fullScreen ? MvTransportButton::Collapse : MvTransportButton::Expand,
                                 fullScreen ? tr("退出全屏") : tr("全屏"));
    m_surface->setFocus(Qt::OtherFocusReason);
    bindVideoOutput();
    if (restore && m_backend->open(source)) {
        m_backend->play();
        if (position > 0) m_backend->seek(position);
        if (state == MvVideoBackend::State::Paused) m_backend->pause();
    }
    m_changingOutput = false;
    updateControls();
    notifyVideoChanged();
}

bool MvPlayerPage::eventFilter(QObject* object, QEvent* event)
{
    if (object == m_fullScreenWindow && event->type() == QEvent::Close) {
        leaveFullScreen(true);
        event->ignore();
        return true;
    }
    if (m_fullScreen && !m_changingOutput &&
        (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::KeyPress ||
         event->type() == QEvent::Wheel)) {
        m_idleElapsed.restart();
        setControlsHidden(false);
    }
    if (event->type() == QEvent::KeyPress && m_active && !m_changingOutput) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->modifiers() == Qt::NoModifier) {
            switch (key->key()) {
            case Qt::Key_F11:
                if (!key->isAutoRepeat())
                    toggleFullScreen();
                return true;
            case Qt::Key_Escape:
                if (m_fullScreen) {
                    leaveFullScreen(true);
                    return true;
                }
                break;
            case Qt::Key_Space:
                if (!key->isAutoRepeat())
                    togglePlayback();
                return true;
            case Qt::Key_Left:
                stepBy(-5000);
                return true;
            case Qt::Key_Right:
                stepBy(5000);
                return true;
            case Qt::Key_Up:
                m_volume->setValue(m_volume->value() + 5);
                return true;
            case Qt::Key_Down:
                m_volume->setValue(m_volume->value() - 5);
                return true;
            case Qt::Key_M:
                if (!key->isAutoRepeat())
                    m_mute->click();
                return true;
            default:
                break;
            }
        }
    }
    if (object == m_video && !m_changingOutput) {
        if (event->type() == QEvent::MouseButtonDblClick) { toggleFullScreen(); return true; }
        if (event->type() == QEvent::PlatformSurface
            && static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType()
                == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
            m_backend->setVideoOutput(0);
        if (event->type() == QEvent::WinIdChange && m_video->internalWinId())
            m_backend->setVideoOutput(m_video->internalWinId());
    }
    return QWidget::eventFilter(object, event);
}

void MvPlayerPage::dragEnterEvent(QDragEnterEvent* event)
{
    if (m_active && event->mimeData()->hasUrls() && event->mimeData()->urls().size() == 1 &&
        MvVideoBackend::validateSource(event->mimeData()->urls().first())) {
        m_poster->setDropReady(true);
        event->acceptProposedAction();
    }
}
void MvPlayerPage::dragLeaveEvent(QDragLeaveEvent* event)
{
    m_poster->setDropReady(false);
    event->accept();
}
void MvPlayerPage::dropEvent(QDropEvent* event)
{
    m_poster->setDropReady(false);
    if (m_active && event->mimeData()->hasUrls() && event->mimeData()->urls().size() == 1
        && openSource(event->mimeData()->urls().first()))
        event->acceptProposedAction();
}
void MvPlayerPage::hideEvent(QHideEvent* event)
{
    if (!m_changingOutput && !m_fullScreen) m_catalog->cancelResolution(true);
    if (!m_changingOutput && !m_fullScreen && playingOrOpening(m_backend->state())) m_backend->pause();
    QWidget::hideEvent(event);
}

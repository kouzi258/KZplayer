#include "widgets/pageinsets.h"
#include "mvplayerpage.h"
#include "mvcatalogwidget.h"

#include <QDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPlatformSurfaceEvent>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QScopedValueRollback>
#include <QSlider>
#include <QTabWidget>
#include <QUuid>
#include <QVBoxLayout>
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

QString timeText(qint64 milliseconds)
{
    const qint64 seconds = qMax(qint64(0), milliseconds) / 1000;
    if (seconds >= 3600)
        return QStringLiteral("%1:%2:%3").arg(seconds / 3600)
            .arg(seconds / 60 % 60, 2, 10, QLatin1Char('0'))
            .arg(seconds % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(seconds / 60, 2, 10, QLatin1Char('0'))
        .arg(seconds % 60, 2, 10, QLatin1Char('0'));
}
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
    m_tabs->setTabBarAutoHide(true);
    rootLayout->addWidget(m_tabs);
    auto* videoPage = new QWidget(m_tabs);
    m_tabs->addTab(videoPage, QStringLiteral("播放视频"));
    m_layout = new QVBoxLayout(videoPage);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(10);

    auto* heading = new QLabel(QStringLiteral("MV 播放器"), this);
    heading->setProperty("textRole", QStringLiteral("title"));
    auto* headingRow = new QHBoxLayout;
    headingRow->addWidget(heading); headingRow->addStretch();
    auto* returnAudio = new QPushButton(QStringLiteral("返回音乐"), this);
    returnAudio->setObjectName(QStringLiteral("mvReturnToAudio"));
    headingRow->addWidget(returnAudio); m_layout->addLayout(headingRow);
    connect(returnAudio, &QPushButton::clicked, this, [this] {
        m_catalog->cancelResolution(true);
        if (m_backend->hasMedia()) pausePlayback();
        emit audioRequested();
    });
    auto* hint = new QLabel(QStringLiteral("打开本地视频，或输入服务器的视频 / 直播地址。也可以将视频文件拖入此处。"), this);
    hint->setWordWrap(true);
    hint->hide();
    heading->setToolTip(hint->text());

    auto* sourceRow = new QHBoxLayout;
    auto* local = new QPushButton(QStringLiteral("打开本地视频"), this);
    local->setObjectName(QStringLiteral("mvOpenLocal"));
    m_address = new QLineEdit(this);
    m_address->setObjectName(QStringLiteral("mvSourceAddress"));
    m_address->setAccessibleName(QStringLiteral("视频地址或本地文件路径"));
    m_address->setPlaceholderText(QStringLiteral("https://服务器/video.mp4 或 rtsp://服务器/live"));
    m_address->setClearButtonEnabled(true);
    auto* open = new QPushButton(QStringLiteral("播放地址"), this);
    open->setObjectName(QStringLiteral("mvOpenStream"));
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

    m_surface = new QWidget(this);
    m_surface->setObjectName(QStringLiteral("mvPlayerSurface"));
    auto* surfaceLayout = new QVBoxLayout(m_surface);
    surfaceLayout->setContentsMargins(0, 0, 0, 0);
    surfaceLayout->setSpacing(8);
    m_title = new QLabel(QStringLiteral("尚未打开视频"), m_surface);
    m_title->setObjectName(QStringLiteral("mvMediaTitle"));
    m_title->setTextFormat(Qt::PlainText);
    m_title->setWordWrap(true);
    surfaceLayout->addWidget(m_title);

    m_video = new QFrame(m_surface);
    m_video->setObjectName(QStringLiteral("mvVideoOutput"));
    m_video->setAttribute(Qt::WA_DontCreateNativeAncestors);
    m_video->setAttribute(Qt::WA_NativeWindow);
    m_video->setMinimumSize(240, 135);
    m_video->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_video->setStyleSheet(QStringLiteral("#mvVideoOutput { background: black; border: none; }"));
    m_video->installEventFilter(this);
    surfaceLayout->addWidget(m_video, 1);
    auto* timeRow = new QHBoxLayout;
    m_position = new QSlider(Qt::Horizontal, m_surface);
    m_position->setObjectName(QStringLiteral("mvPosition"));
    m_position->setAccessibleName(QStringLiteral("视频播放进度"));
    m_position->setRange(0, 10000);
    m_time = new QLabel(QStringLiteral("00:00 / --:--"), m_surface);
    m_time->setObjectName(QStringLiteral("mvTime"));
    m_time->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    timeRow->addWidget(m_position, 1);
    timeRow->addWidget(m_time);
    surfaceLayout->addLayout(timeRow);
    auto* controls = new QHBoxLayout;
    m_play = new QPushButton(QStringLiteral("播放"), m_surface);
    m_play->setObjectName(QStringLiteral("mvPlayPause"));
    m_stop = new QPushButton(QStringLiteral("停止"), m_surface);
    m_stop->setObjectName(QStringLiteral("mvStop"));
    m_mute = new QPushButton(QStringLiteral("静音"), m_surface);
    m_mute->setObjectName(QStringLiteral("mvMute"));
    m_mute->setCheckable(true);
    m_volume = new QSlider(Qt::Horizontal, m_surface);
    m_volume->setObjectName(QStringLiteral("mvVolume"));
    m_volume->setAccessibleName(QStringLiteral("视频音量"));
    m_volume->setRange(0, 100);
    m_volume->setValue(m_backend->volume());
    m_volume->setMaximumWidth(150);
    m_fullScreenButton = new QPushButton(QStringLiteral("全屏"), m_surface);
    m_fullScreenButton->setObjectName(QStringLiteral("mvFullScreen"));
    m_fullScreenButton->setToolTip(QStringLiteral("全屏播放（F11），Esc 退出"));
    controls->addWidget(m_play);
    controls->addWidget(m_stop);
    controls->addStretch();
    controls->addWidget(m_mute);
    controls->addWidget(m_volume);
    controls->addWidget(m_fullScreenButton);
    surfaceLayout->addLayout(controls);
    m_status = new QLabel(QStringLiteral("就绪"), m_surface);
    m_status->setObjectName(QStringLiteral("mvStatus"));
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    surfaceLayout->addWidget(m_status);
    m_layout->addWidget(m_surface, 1);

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
        emit volumeChanged(value);
    });
    connect(m_backend, &MvVideoBackend::mutedChanged, this, [this](bool muted) {
        const QSignalBlocker blocker(m_mute);
        m_mute->setChecked(muted);
        m_mute->setText(muted ? QStringLiteral("取消静音") : QStringLiteral("静音"));
        emit mutedChanged(muted);
    });
    connect(m_position, &QSlider::sliderReleased, this, [this] {
        emit controlRequested();
        m_backend->seek(m_backend->duration() * m_position->value() / 10000);
    });
    connect(m_position, &QSlider::valueChanged, this, [this](int value) {
        if (!m_position->isSliderDown() && m_position->hasFocus()) {
            emit controlRequested();
            m_backend->seek(m_backend->duration() * value / 10000);
        }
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
    auto* fullScreenShortcut = new QShortcut(QKeySequence(Qt::Key_F11), m_surface);
    fullScreenShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(fullScreenShortcut, &QShortcut::activated, this, &MvPlayerPage::toggleFullScreen);
    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), m_surface);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, [this] { leaveFullScreen(true); });
    updateControls();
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
    if (capability) m_tabs->setCurrentIndex(1);
    m_tabs->setCurrentIndex(0);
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
    if (!m_active) return;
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
        emit controlRequested();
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
    else openAddress();
}

void MvPlayerPage::updateControls()
{
    const auto state = m_backend->state();
    m_play->setText(playingOrOpening(state) ? QStringLiteral("暂停") : QStringLiteral("播放"));
    m_stop->setEnabled(m_active && (m_backend->hasMedia() || pendingOperationCount() > 0));
    if (pendingOperationCount() > 0) { m_status->setText(QStringLiteral("正在准备 MV…")); return; }
    m_position->setEnabled(m_active && m_backend->isSeekable() && m_backend->duration() > 0);
    m_position->setToolTip(m_backend->isSeekable() ? QStringLiteral("拖动调整播放位置")
                                               : QStringLiteral("当前视频流不支持定位"));
    switch (state) {
    case MvVideoBackend::State::Idle: m_status->setText(QStringLiteral("就绪")); break;
    case MvVideoBackend::State::Opening: m_status->setText(QStringLiteral("正在打开视频…")); break;
    case MvVideoBackend::State::Buffering: m_status->setText(QStringLiteral("正在缓冲…")); break;
    case MvVideoBackend::State::Playing: m_status->setText(QStringLiteral("正在播放")); break;
    case MvVideoBackend::State::Paused: m_status->setText(QStringLiteral("已暂停")); break;
    case MvVideoBackend::State::Stopped: m_status->setText(QStringLiteral("已停止")); break;
    case MvVideoBackend::State::Ended: m_status->setText(QStringLiteral("播放完毕")); break;
    case MvVideoBackend::State::Error: showError(m_backend->errorString()); break;
    }
    updateTime();
}

void MvPlayerPage::updateTime()
{
    const qint64 duration = m_backend->duration();
    if (!m_position->isSliderDown()) {
        const QSignalBlocker blocker(m_position);
        m_position->setValue(duration > 0 ? int(m_backend->position() * 10000 / duration) : 0);
    }
    m_time->setText(timeText(m_backend->position()) + QStringLiteral(" / ")
        + (duration > 0 ? timeText(duration) : QStringLiteral("--:--")));
    m_position->setEnabled(m_active && m_backend->isSeekable() && duration > 0);
}

int MvPlayerPage::pendingOperationCount() const { return m_catalog->pendingOperationCount(); }
bool MvPlayerPage::seekPlayback(qint64 positionMs) {
    if (!m_active || !m_backend->hasMedia() || positionMs < 0) return false;
    emit controlRequested(); m_backend->seek(positionMs); return true;
}
void MvPlayerPage::showError(const QString& message) { m_status->setText(message); }
void MvPlayerPage::bindVideoOutput() { m_backend->setVideoOutput(m_video->winId()); }
void MvPlayerPage::toggleFullScreen()
{
    if (m_active) moveSurface(!m_fullScreen, true);
}
void MvPlayerPage::leaveFullScreen(bool resume)
{
    if (m_fullScreen) moveSurface(false, resume);
}

void MvPlayerPage::moveSurface(bool fullScreen, bool resume)
{
    if (m_changingOutput || fullScreen == m_fullScreen) return;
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
    m_fullScreenButton->setText(fullScreen ? QStringLiteral("退出全屏") : QStringLiteral("全屏"));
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
    if (m_active && event->mimeData()->hasUrls() && event->mimeData()->urls().size() == 1
        && MvVideoBackend::validateSource(event->mimeData()->urls().first()))
        event->acceptProposedAction();
}
void MvPlayerPage::dropEvent(QDropEvent* event)
{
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

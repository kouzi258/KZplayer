#include "mvplayerplugin.h"
#include "qtmusic_tool_readme.h"
#include "interface/PluginEvents.h"
#include "mvplayerpage.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include <QIcon>
#include <QThread>

namespace {
const QString PluginId = QStringLiteral("qt_music.mv_player");
const QString Prefix = QStringLiteral("MvPlayer/v1/");
}

MvPlayerPlugin::MvPlayerPlugin(QObject* parent) : QObject(parent) {}
QByteArray MvPlayerPlugin::toolReadme() const { return QByteArray(qtMusicToolReadme); }
MvPlayerPlugin::~MvPlayerPlugin() { cleanup(); }
IBaseEventBus* MvPlayerPlugin::eventManager() const { return m_core ? m_core->eventManager() : nullptr; }
IDatabaseManager* MvPlayerPlugin::databaseManager() const { return m_core ? m_core->databaseManager() : nullptr; }
ILogManager* MvPlayerPlugin::logManager() const { return m_core ? m_core->logManager() : nullptr; }
IHttpClientManager* MvPlayerPlugin::httpClientManager() const { return m_core ? m_core->httpClientManager() : nullptr; }
IConfigManager* MvPlayerPlugin::configManager() const { return m_core ? m_core->configManager() : nullptr; }
IThemeManager* MvPlayerPlugin::themeManager() const { return m_core ? m_core->themeManager() : nullptr; }

bool MvPlayerPlugin::initialize()
{
    if (m_page) return true;
    m_page = new MvPlayerPage;
    if (auto* provider = dynamic_cast<IHostCapabilityProvider*>(m_core))
        m_page->setLibrary(provider->hostCapability(PluginCapabilities::MvLibrary));
    if (auto* config = configManager()) {
        m_page->setVolume(config->get(Prefix + QStringLiteral("volume"), 80).toInt());
        m_page->setMuted(config->get(Prefix + QStringLiteral("muted"), false).toBool());
    }
    connect(m_page, &MvPlayerPage::volumeChanged, this, [this](int value) {
        savePreference(QStringLiteral("volume"), value);
    });
    connect(m_page, &MvPlayerPage::mutedChanged, this, [this](bool value) {
        savePreference(QStringLiteral("muted"), value);
    });
    connect(m_page, &MvPlayerPage::controlRequested, this, [this] { ++m_controlRevision; });
    connect(m_page, &MvPlayerPage::videoChanged, this, &MvPlayerPlugin::videoChanged);
    connect(m_page, &MvPlayerPage::audioRequested, this, [this] {
        if (m_running && !m_quiescing && eventManager()) eventManager()->publish(PluginEvents::MvAudioRequested,
            {{"playbackSessionId", m_page->playbackSessionId()}, {"controlRevision", QString::number(m_controlRevision)}});
    });
    connect(m_page, &MvPlayerPage::videoChanged, this, [this] {
        if (!m_running || m_quiescing || !m_page || !eventManager()) { m_announcedActive = false; return; }
        const auto state = m_page->backend()->state();
        const auto session = m_page->playbackSessionId();
        const bool active = state == MvVideoBackend::State::Opening
            || state == MvVideoBackend::State::Buffering || state == MvVideoBackend::State::Playing;
        const bool announce = active && (!m_announcedActive || session != m_announcedSession);
        m_announcedActive = active;
        if (session.isEmpty() || !announce) return;
        m_announcedSession = session;
        eventManager()->publish(PluginEvents::MvPlaybackActivated, {{"playbackSessionId", session}});
    });
    connect(m_page, &QObject::destroyed, this, [this] {
        ++m_controlRevision;
        emit videoChanged();
    });
    if (themeManager()) themeManager()->registerWidget(PluginId, m_page);
    m_page->setActive(false);
    emit videoChanged();
    return true;
}

bool MvPlayerPlugin::startPlugin()
{
    if (!initialize()) return false;
    m_running = true;
    m_quiescing = false;
    m_page->setActive(true);
    emit videoChanged();
    return true;
}

bool MvPlayerPlugin::stopPlugin()
{
    if (m_running || m_quiescing) ++m_controlRevision;
    m_running = false;
    m_quiescing = false;
    if (m_page) m_page->setActive(false);
    emit videoChanged();
    return true;
}

void MvPlayerPlugin::cleanup()
{
    stopPlugin();
    delete m_page.data();
}

QWidget* MvPlayerPlugin::widget() const { return m_page; }
QIcon MvPlayerPlugin::widgetIcon() const { return QIcon(QStringLiteral(":/images/play.png")); }

bool MvPlayerPlugin::beginQuiesce(const QDeadlineTimer&)
{
    if (!m_quiescing) ++m_controlRevision;
    m_quiescing = true;
    if (m_page) m_page->setActive(false);
    emit videoChanged();
    return true;
}

void MvPlayerPlugin::cancelPendingOperations()
{
    if (!m_quiescing) ++m_controlRevision;
    m_quiescing = true;
    if (m_page) m_page->setActive(false);
    emit videoChanged();
}

int MvPlayerPlugin::pendingOperationCount() const { return m_page ? m_page->pendingOperationCount() : 0; }

bool MvPlayerPlugin::resumeAfterRollback()
{
    if (!m_running || !m_page) return false;
    m_quiescing = false;
    m_page->setActive(true);
    emit videoChanged();
    return true;
}

QJsonObject MvPlayerPlugin::videoState() const
{
    const bool available = m_running && !m_quiescing && m_page;
    const auto* backend = m_page ? m_page->backend() : nullptr;
    QString state = QStringLiteral("unavailable");
    if (available) {
        switch (backend->state()) {
        case MvVideoBackend::State::Idle: state = QStringLiteral("idle"); break;
        case MvVideoBackend::State::Opening: state = QStringLiteral("opening"); break;
        case MvVideoBackend::State::Buffering: state = QStringLiteral("buffering"); break;
        case MvVideoBackend::State::Playing: state = QStringLiteral("playing"); break;
        case MvVideoBackend::State::Paused: state = QStringLiteral("paused"); break;
        case MvVideoBackend::State::Stopped: state = QStringLiteral("stopped"); break;
        case MvVideoBackend::State::Ended: state = QStringLiteral("ended"); break;
        case MvVideoBackend::State::Error: state = QStringLiteral("error"); break;
        }
    }
    return {
        {QStringLiteral("state"), state},
        {QStringLiteral("available"), available},
        {QStringLiteral("hasMedia"), backend && backend->hasMedia()},
        {QStringLiteral("title"), m_page ? m_page->mediaTitle() : QString()},
        {QStringLiteral("positionMs"), backend ? backend->position() : qint64(0)},
        {QStringLiteral("durationMs"), backend ? backend->duration() : qint64(0)},
        {QStringLiteral("seekable"), backend && backend->isSeekable()},
        {QStringLiteral("volume"), backend ? backend->volume() : 0},
        {QStringLiteral("muted"), backend && backend->isMuted()},
        {QStringLiteral("controlRevision"), QString::number(m_controlRevision)},
        {QStringLiteral("playbackSessionId"), m_page ? m_page->playbackSessionId() : QString()},
        {QStringLiteral("fileDialogOpen"), m_page && m_page->isFileDialogOpen()},
        {QStringLiteral("errorCode"), state == QStringLiteral("error")
            ? QStringLiteral("VIDEO_PLAYBACK_FAILED") : QString()}
    };
}

bool MvPlayerPlugin::executeVideoCommand(const QString& command,
                                        const QJsonObject& arguments,
                                        QString* error)
{
    if (error) error->clear();
    const auto fail = [error](const char* code) {
        if (error) *error = QString::fromLatin1(code);
        return false;
    };
    if (QThread::currentThread() != thread() || !m_running || m_quiescing || !m_page)
        return fail("VIDEO_UNAVAILABLE");
    if (command == QStringLiteral("video.play")) {
        if (arguments.isEmpty() || arguments.size() > 2
            || (arguments.size() == 2 && (!arguments.value("title").isString() || arguments.value("title").toString().size() > 256))
            || !arguments.value(QStringLiteral("source")).isString()
            || arguments.value(QStringLiteral("source")).toString().size() > 4096)
            return fail("INVALID_VIDEO_SOURCE");
        const QUrl source = MvVideoBackend::normalizedSource(arguments.value(QStringLiteral("source")).toString());
        if (source.isEmpty()) return fail("INVALID_VIDEO_SOURCE");
        return m_page->openSource(source, arguments.value("title").toString()) || fail("VIDEO_PLAYBACK_FAILED");
    }
    if (command == QStringLiteral("video.seek")) {
        const double position = arguments.value(QStringLiteral("positionMs")).toDouble(-1);
        if (arguments.size() != 1 || position < 0 || position > 604800000 || position != qint64(position))
            return fail("INVALID_VIDEO_ARGUMENTS");
        return m_page->seekPlayback(qint64(position)) || fail("VIDEO_PLAYBACK_FAILED");
    }
    if (!arguments.isEmpty()) return fail("INVALID_VIDEO_ARGUMENTS");
    if (command == QStringLiteral("video.open"))
        return m_page->openFileDialog() || fail("VIDEO_UNAVAILABLE");
    if (command != QStringLiteral("video.pause") && command != QStringLiteral("video.resume")
        && command != QStringLiteral("video.stop"))
        return fail("UNKNOWN_VIDEO_COMMAND");
    if (!m_page->backend()->hasMedia()) return fail("NO_CURRENT_VIDEO");
    if (command == QStringLiteral("video.pause")) {
        const auto state = m_page->backend()->state();
        if (state == MvVideoBackend::State::Stopped || state == MvVideoBackend::State::Ended
            || state == MvVideoBackend::State::Error)
            return fail("VIDEO_PLAYBACK_FAILED");
        return m_page->pausePlayback() || fail("VIDEO_PLAYBACK_FAILED");
    }
    if (command == QStringLiteral("video.resume"))
        return m_page->resumePlayback() || fail("VIDEO_PLAYBACK_FAILED");
    return m_page->stopPlayback() || fail("VIDEO_PLAYBACK_FAILED");
}

QMetaObject::Connection MvPlayerPlugin::observeVideo(
    QObject* context, std::function<void()> callback)
{
    if (!context || !callback || context->thread() != thread()
        || QThread::currentThread() != thread())
        return {};
    // Never queue a DLL-compiled functor into the host: queued work could
    // otherwise outlive sender destruction and execute after QPluginLoader::unload.
    return connect(this, &MvPlayerPlugin::videoChanged, context,
                   std::move(callback), Qt::DirectConnection);
}

void MvPlayerPlugin::savePreference(const QString& key, const QVariant& value)
{
    if (m_running && !m_quiescing && configManager()) {
        configManager()->set(Prefix + key, value);
        configManager()->save();
    }
}

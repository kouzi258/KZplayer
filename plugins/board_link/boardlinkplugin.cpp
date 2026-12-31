#include "boardlinkplugin.h"
#include "cardexport.h"
#include <QFile>
#include "interface/IHostCapabilityProvider.h"
#include "interface/IPhonePlayback.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"
#include <QLabel>
#include <QPointer>
#include <QTimer>
#include <QRegularExpression>
#include <algorithm>

BoardLinkPlugin::~BoardLinkPlugin()
{
    cleanup();
}
IPhonePlayback* BoardLinkPlugin::playback() const
{
    return qobject_cast<IPhonePlayback*>(m_host.data());
}
QByteArray BoardLinkPlugin::toolReadme() const
{
    QFile f(QStringLiteral(":/qtmusic/board/README.md"));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
bool BoardLinkPlugin::initialize()
{
    if (m_page)
        return true;
    auto* p = dynamic_cast<IHostCapabilityProvider*>(m_core);
    if (!p)
        return false;
    m_host = p->hostCapability(PluginCapabilities::PhonePlayback);
    m_library = p->hostCapability(PluginCapabilities::PlaylistLibrary);
    if (!playback())
        return false;
    makePage();
    connect(&m_link, &LingxiLink::heartbeat, this, &BoardLinkPlugin::syncDesktop);
    connect(&m_link, &LingxiLink::keyPressed, this, &BoardLinkPlugin::key);
    connect(&m_link, &LingxiLink::linkChanged, this, [this] {
        m_autoRemote = m_link.online();
        m_titles = {};
        m_source.clear();
        m_pollTitles = false;
        if (m_page)
            m_volumeCommit->stop();
        if (!m_autoRemote)
            bindVisualizer(false);
        refresh();
    });
    connect(&m_link, &LingxiLink::itemReady, this, [this](const QJsonObject& item, const QString& src) {
        if (!m_started || m_source != src || item.value("track").toInt() != m_titles.size() + 1)
            return;
        m_titles.append(item);
        refresh();
        readTitles();
    });
    connect(&m_link, &LingxiLink::statusChanged, this, [this] {
        auto& s = m_link.state();
        const bool remote = s.value("mode") == "pc";
        const auto source = s.value("source").toString();
        if (m_source != source || m_titles.size() > s.value("count").toInt())
        {
            m_source = source;
            m_titles = {};
            m_pollTitles = false;
        }
        if (m_autoRemote)
        {
            m_autoRemote = false;
            // An independent song or sleep timer always wins over reconnect.
            if (!remote && !m_link.busy() && !s.value("playing").toInt() && !s.value("sleep").toInt())
                QTimer::singleShot(0, this, [this, seq = s.value("seq")] {
                    const auto& state = m_link.state();
                    if (m_started && m_link.online() && !m_link.busy() && state.value("seq") == seq)
                        act("mode", {{"target", "pc"}}, true);
                });
        }
        bindVisualizer(remote && s.value("playing").toInt() && s.value("led").toInt() == 1);
        refresh();
        readTitles();
    });
    return true;
}
bool BoardLinkPlugin::startPlugin()
{
    if (m_started)
        return true;
    if (!m_page || !playback())
        return false;
    m_started = true;
    m_page->setEnabled(true);
    m_link.start();
    refresh();
    return true;
}
bool BoardLinkPlugin::stopPlugin()
{
    if (!m_started)
        return true;
    m_started = false;
    if (m_page)
    {
        m_volumeCommit->stop();
        if (!m_pageAction.isEmpty())
            m_feedback->setText(tr("已停止等待，请在重新连接后确认音箱状态。"));
    }
    bindVisualizer(false);
    if (m_export)
        m_export->cancel();
    m_link.stop();
    if (m_page)
        m_page->setEnabled(false);
    return true;
}
bool BoardLinkPlugin::beginQuiesce(const QDeadlineTimer&)
{
    if (pendingOperationCount())
        return false;
    return stopPlugin();
}
int BoardLinkPlugin::pendingOperationCount() const
{
    return int(m_link.busy()) + int(m_export && m_export->busy());
}
void BoardLinkPlugin::cleanup()
{
    stopPlugin();
    disconnect(&m_link, nullptr, this, nullptr);
    delete m_export;
    m_export = nullptr;
    delete m_page.data();
    m_host.clear();
    m_library.clear();
}
void BoardLinkPlugin::bindVisualizer(bool on)
{
    if (m_audio == on || !eventManager())
        return;
    if (on)
        eventManager()->subscribe(PluginEvents::MusicAudioFrame,
                                  {this, SLOT(onAudio(QString, QVariantMap))});
    else
        eventManager()->unsubscribe(PluginEvents::MusicAudioFrame, this);
    m_audio = on;
}
void BoardLinkPlugin::onAudio(const QString&, const QVariantMap& frame)
{
    if (!m_started || !m_audio || !m_link.online() || (m_lastMeter.isValid() && m_lastMeter.elapsed() < 42))
        return;
    m_lastMeter.start();
    const double rms = frame.value("rms").toDouble(), peak = frame.value("peak").toDouble();
    const double beat = frame.value("beat").toDouble() * frame.value("confidence").toDouble();
    int level = qRound(qBound(0., qMax(peak * .7, rms * 1.9) + .26 * beat, 1.) * 100);
    m_link.telemetry("VU " + QByteArray::number(level));
}
void BoardLinkPlugin::syncDesktop()
{
    if (!m_started || !m_link.online() || !playback())
        return;
    const auto state = playback()->dispatch({{"op", "state"}});
    auto title = state.value("title").toString().left(35);
    title.replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")), QStringLiteral(" "));
    const auto bytes = QStringLiteral("SYNC %1 %2 %3 %4 %5")
                           .arg(state.value("playing").toBool() ? 1 : 0)
                           .arg(qBound(0, state.value("volume").toInt(), 100))
                           .arg(qMax(0, state.value("position").toInt()))
                           .arg(qMax(0, state.value("duration").toInt()))
                           .arg(title.isEmpty() ? QStringLiteral("等待播放") : title)
                           .toUtf8();
    m_link.telemetry(bytes);
}
void BoardLinkPlugin::key(const QString& key, int v)
{
    if (!m_started || !playback() || !m_link.online())
        return;
    QString op = key;
    if (key == "toggle" || key == "forward" || key == "rewind")
    {
        auto s = playback()->dispatch({{"op", "state"}});
        if (key == "toggle")
            op = s.value("playing").toBool() ? "pause" : "play";
        else
        {
            v = qBound(0, s.value("position").toInt() + (key == "forward" ? 10000 : -10000),
                       qMax(0, s.value("duration").toInt()));
            op = "seek";
        }
    }
    playback()->dispatch({{"op", op}, {"value", v}});
    syncDesktop();
}
void BoardLinkPlugin::readTitles()
{
    if (!m_started || !m_link.online() || m_pollTitles ||
        m_titles.size() >= qBound(0, m_link.state().value("count").toInt(), 512))
        return;
    m_pollTitles = true;
    const auto src = m_source;
    QTimer::singleShot(35, this, [this, src] {
        m_pollTitles = false;
        if (!m_started || !m_link.online() || m_link.busy() || m_source != src)
            return;
        m_link.requestItem(int(m_titles.size()) + 1);
    });
}

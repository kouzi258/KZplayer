#include "qtmusic.h"
#include "qtmusicshell.h"
#include "widgets/appsettingspage.h"
#include "playback_state/playbacksessionruntime.h"
#include "music_commands/musiccommandruntime.h"
#include "music_commands/musictoolservice.h"
#include "audio_output/audiooutputcontroller.h"
#include "plugincore.h"
#include "plugincontrolpage.h"
#include "pluginwidgethost.h"
#include "pluginmanager.h"
#include "interface/PluginCapabilities.h"
#include "interface/ILanLibraryService.h"
#include "user_data/userdataruntimecontext.h"
#include "themeruntime.h"
#include <QJsonArray>
#include <QShortcut>

void QtMusic::initApplicationSettings()
{
    AppSettingsBindings bindings;
    bindings.saveReducedMotion = QtMusicTheme::saveReducedMotion;
    bindings.playbackPreferences = [this] {
        return playbackSessionRuntime ? playbackSessionRuntime->preferences() : PlaybackPreferences{};
    };
    bindings.playbackWritable = [this] {
        return playbackSessionRuntime && playbackSessionRuntime->isWritable();
    };
    bindings.savePlayback = [this](const PlaybackPreferences& value, QString* error) {
        return playbackSessionRuntime && playbackSessionRuntime->setPreferences(value, error);
    };
    bindings.commands = [this] { return musicCommandRuntime ? musicCommandRuntime->commandCatalog() : QJsonArray{}; };
    bindings.toolReadme = [this] { return musicCommandRuntime ? musicCommandRuntime->catalogReadmePath() : QString(); };
    bindings.servers = lanLibraryService;
    bindings.audio = audioOutputController;
    bindings.themes = corePluginAdapter ? corePluginAdapter->themeManager() : nullptr;
    const auto paths = UserDataRuntimeContext::paths();
    bindings.dataDirectory = paths.root;
    bindings.backupDirectory = paths.backupDirectory;
    bindings.exportDirectory = paths.exportDirectory;
    settingsPage = new AppSettingsPage(std::move(bindings), this);
    ui->stackedWidget->addWidget(settingsPage);
    ThemeRuntime::instance().registerWidget(settingsPage);
    connect(settingsPage, &AppSettingsPage::backRequested, this, &QtMusic::returnFromModulePage);
    connect(settingsPage, &AppSettingsPage::navigateRequested, this, [this](const QString& page) {
        if (!openApplicationPage(page)) {
            settingsPage->showNotice(tr("所选功能尚未启用，请在插件管理中启用对应插件。"));
            showModulePage(pluginControlPage);
        }
    });
    auto* shortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+,")), this);
    shortcut->setObjectName("applicationSettingsShortcut");
    connect(shortcut, &QShortcut::activated, this, [this] { openApplicationPage("settings"); });
}

bool QtMusic::openApplicationPage(const QString& page)
{
    if (page == "lyrics") {
        if (!immersivePlaybackPage || !playbackCoordinator) return false;
        showImmersivePlaybackPage();
    } else if (page == "local" || page == "favorites" || page == "recent") {
        onBtFormClick(page == "favorites" ? 3 : page == "local" ? 4 : 5);
    } else if (page == "settings") {
        if (!settingsPage) return false;
        showModulePage(settingsPage);
    } else if (page == "plugins") {
        if (!pluginControlPage) return false;
        showModulePage(pluginControlPage);
    } else if (page == "downloads") {
        if (!downloadPage) return false;
        showDownloadPage();
    } else {
        QString pluginId;
        if (page == "server") pluginId = "qt_music.lan_library";
        else if (page == "assistant") pluginId = "qt_music.music_assistant";
        else if (page == "desktop-pet") pluginId = "qt_music.desktop_pet";
        else if (page == "voice") pluginId = "qt_music.deepseek_voice";
        else if (page == "playlist") pluginId = "qt_music.playlist";
        else if (page == "online") pluginId = "qt_music.online_music";
        else if (page == "phone") pluginId = "qt_music.phone_link";
        else if (page == "board") pluginId = "qt_music.board_link";
        else if (page == "visualizer") pluginId = "qt_music.visualizer";
        else if (page == "speed") pluginId = "qt_music.playback_speed";
        else if (page == "mv") pluginId = "qt_music.mv_player";
        else if (page == "upload") pluginId = "qt_music.upload";
        else if (page == "theme" && pluginSystem) pluginId = pluginSystem->pluginIdForCapability(PluginCapabilities::ThemeSelector);
        if (pluginId.isEmpty() || !pluginWidgetHost || !pluginWidgetHost->isAccessAllowed(pluginId)) return false;
        if (!showPluginWidgetPage(pluginId)) return false;
    }
    if (page != "lyrics") hideImmersivePlaybackPage();
    if (isMinimized()) showNormal();
    else show();
    raise();
    activateWindow();
    return true;
}

void QtMusic::configureApplicationCommands(MusicToolContext& context)
{
    context.configurePlayback = [this](const QString& command, const QJsonObject& arguments) {
        if (command == "volume.set") setPlayerVolume(arguments.value("value").toInt());
        else if (command == "seek") playbackCoordinator->seekTo(arguments.value("positionMs").toInteger());
        else if (command == "mute.set") setPlayerMuted(arguments.value("muted").toBool());
        else if (command == "mode.set") {
            const auto mode = arguments.value("mode").toString();
            playbackCoordinator->setPlaybackMode(mode == "loop" ? PlaybackMode::Loop
                : mode == "repeat-one" ? PlaybackMode::RepeatOne : PlaybackMode::Random);
        }
    };
    context.openPage = [this](const QString& page) { return openApplicationPage(page); };
    context.serverStatus = [this] {
        const auto snapshot = lanLibraryService ? lanLibraryService->lanLibrarySnapshot() : LanLibrarySnapshot{};
        QJsonArray servers;
        for (const auto& server : snapshot.servers) {
            QString state;
            switch (server.state) {
            case LanLibraryServerState::Online: state = "online"; break;
            case LanLibraryServerState::Connecting: state = "connecting"; break;
            case LanLibraryServerState::PairingRequired: state = "pairing-required"; break;
            case LanLibraryServerState::PairingCodeRejected: state = "pairing-rejected"; break;
            case LanLibraryServerState::CertificateMismatch: state = "certificate-mismatch"; break;
            case LanLibraryServerState::ProtocolMismatch: state = "protocol-mismatch"; break;
            case LanLibraryServerState::DeviceRevoked: state = "device-revoked"; break;
            case LanLibraryServerState::Disabled: state = "disabled"; break;
            case LanLibraryServerState::Discovering: state = "discovering"; break;
            case LanLibraryServerState::Discovered: state = "discovered"; break;
            case LanLibraryServerState::Offline: state = "offline"; break;
            case LanLibraryServerState::ServerUnavailable: state = "unavailable"; break;
            }
            servers.append(QJsonObject{{"displayName", server.displayName.left(128)}, {"state", state},
                {"trackCount", server.trackCount}, {"active", snapshot.activeServerId == server.serverId}});
        }
        return QJsonObject{{"enabled", snapshot.enabled}, {"syncing", snapshot.syncing}, {"servers", servers}};
    };
}

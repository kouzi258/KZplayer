#include "appsettingspage.h"
#include "playbackpreferenceswidget.h"
#include "interface/IThemeManager.h"
#include "themehelper.h"
#include "lan_connection/manualdiscoverysource.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {
QLabel* note(const QString& text, QVBoxLayout* layout, bool heading = false)
{
    auto* label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setProperty("textRole", heading ? "sectionTitle" : "secondary");
    layout->addWidget(label);
    return label;
}
QPushButton* button(const QString& text, const char* name, QLayout* layout)
{
    auto* result = new QPushButton(text);
    result->setObjectName(name);
    result->setMinimumHeight(36);
    result->setCursor(Qt::PointingHandCursor);
    layout->addWidget(result);
    return result;
}
}

AppSettingsPage::AppSettingsPage(AppSettingsBindings bindings, QWidget* parent)
    : QWidget(parent), m_bindings(std::move(bindings))
{
    setObjectName("appSettingsPage");
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 20, 28, 20);
    root->setSpacing(16);
    auto* header = new QHBoxLayout;
    auto* back = button(tr("返回"), "settingsBackButton", header);
    connect(back, &QPushButton::clicked, this, &AppSettingsPage::backRequested);
    auto* title = new QLabel(tr("设置"));
    title->setProperty("textRole", "title");
    header->addWidget(title);
    header->addStretch();
    root->addLayout(header);
    m_notice = note({}, root);
    m_notice->hide();
    m_notice->setObjectName("settingsNotice");
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName("settingsTabs");
    root->addWidget(m_tabs, 1);
    const auto tab = [this](const QString& name) {
        auto* body = new QWidget;
        body->setObjectName("settingsTabBody");
        body->setAttribute(Qt::WA_StyledBackground);
        auto* layout = new QVBoxLayout(body);
        layout->setContentsMargins(22, 22, 22, 22);
        layout->setSpacing(16);
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(body);
        m_tabs->addTab(scroll, name);
        return layout;
    };

    auto* playback = tab(tr("播放"));
    note(tr("启动与续播"), playback, true);
    m_playback = new PlaybackPreferencesWidget;
    playback->addWidget(m_playback);
    auto* saveRow = new QHBoxLayout;
    m_save = button(tr("保存播放偏好"), "settingsSavePlayback", saveRow);
    m_save->setProperty("primary", true);
    auto* reset = button(tr("撤销未保存修改"), "settingsRevertPlayback", saveRow);
    saveRow->addStretch();
    playback->addLayout(saveRow);
    m_saveStatus = note({}, playback);
    m_saveStatus->setObjectName("settingsSaveStatus");
    connect(m_playback, &PlaybackPreferencesWidget::edited, this, [this] {
        m_dirty = true;
        m_save->setEnabled(m_bindings.playbackWritable && m_bindings.playbackWritable());
        m_saveStatus->setText(tr("有未保存的播放偏好。"));
    });
    connect(reset, &QPushButton::clicked, this, [this] {
        m_dirty = false;
        refresh();
        m_saveStatus->setText(tr("已恢复为当前保存的偏好。"));
    });
    connect(m_save, &QPushButton::clicked, this, [this] {
        QString error;
        if (!m_bindings.playbackWritable || !m_bindings.playbackWritable() || !m_bindings.savePlayback) {
            m_saveStatus->setText(tr("当前无法保存，请检查数据目录或只读恢复状态。"));
            return;
        }
        if (!m_bindings.savePlayback(m_playback->preferences(), &error)) {
            m_saveStatus->setText(tr("保存失败：%1").arg(error.isEmpty() ? tr("请检查数据目录权限。") : error));
            return;
        }
        m_dirty = false;
        m_save->setEnabled(false);
        m_saveStatus->setText(tr("已保存，下次启动时生效。"));
    });
    note(tr("音频输出"), playback, true);
    auto* audioRow = new QHBoxLayout;
    m_outputs = new QComboBox;
    m_outputs->setObjectName("settingsAudioOutput");
    m_outputs->setAccessibleName(tr("音频输出设备"));
    audioRow->addWidget(m_outputs, 1);
    auto* refreshAudio = button(tr("刷新设备"), "settingsRefreshAudio", audioRow);
    playback->addLayout(audioRow);
    m_audioStatus = note({}, playback);
    connect(refreshAudio, &QPushButton::clicked, this, [this] {
        if (m_bindings.audio) m_bindings.audio->refreshAudioOutputs();
    });
    refreshAudio->setEnabled(m_bindings.audio);
    connect(m_outputs, &QComboBox::activated, this, [this](int index) {
        if (m_bindings.audio && index >= 0)
            m_bindings.audio->selectAudioOutput(m_outputs->itemData(index).value<AudioOutputKey>());
    });
    playback->addStretch();

    auto* server = tab(tr("服务器"));
    note(tr("连接你的音乐服务器"), server, true);
    note(tr("发现或添加服务器，再到音乐馆完成配对与证书确认。本地播放不依赖服务器连接。"), server);
    auto* addressRow = new QHBoxLayout;
    m_address = new QLineEdit;
    m_address->setObjectName("settingsServerAddress");
    m_address->setPlaceholderText(tr("192.168.1.10:9001 或 https://音乐服务器"));
    m_address->setAccessibleName(tr("服务器 HTTPS 地址"));
    addressRow->addWidget(m_address, 1);
    m_addAddress = button(tr("添加地址"), "settingsAddServer", addressRow);
    server->addLayout(addressRow);
    auto* serverRow = new QHBoxLayout;
    m_servers = new QComboBox;
    m_servers->setObjectName("settingsServers");
    m_servers->setAccessibleName(tr("已发现的服务器"));
    serverRow->addWidget(m_servers, 1);
    m_discover = button(tr("查找服务器"), "settingsDiscoverServers", serverRow);
    server->addLayout(serverRow);
    m_serverStatus = note({}, server);
    m_serverStatus->setObjectName("settingsServerStatus");
    auto* serverActions = new QHBoxLayout;
    m_connectServer = button(tr("连接"), "settingsConnectServer", serverActions);
    m_syncServer = button(tr("同步曲库"), "settingsSyncServer", serverActions);
    auto* pairing = button(tr("打开音乐馆 / 配对"), "settingsOpenServer", serverActions);
    serverActions->addStretch();
    server->addLayout(serverActions);
    connect(pairing, &QPushButton::clicked, this, [this] { emit navigateRequested("server"); });
    connect(m_discover, &QPushButton::clicked, this, [this] {
        if (!m_bindings.servers || !m_bindings.servers->acceptingRequests()) return;
        m_bindings.servers->startDiscovery();
        showNotice(tr("已开始查找服务器，发现结果会自动更新。"));
    });
    connect(m_addAddress, &QPushButton::clicked, this, [this] {
        if (!m_bindings.servers || !m_bindings.servers->acceptingRequests()) return;
        QString error;
        const auto url = ManualLanDiscoverySource::normalizeAddress(m_address->text(), &error);
        if (url.isEmpty()) { showNotice(error); m_address->setFocus(); return; }
        m_bindings.servers->addManualAddress(url.toString());
        m_address->setText(url.toString());
        showNotice(tr("地址已提交。请连接服务器，并在音乐馆确认配对信息。"));
    });
    connect(m_address, &QLineEdit::returnPressed, m_addAddress, &QPushButton::click);
    connect(m_servers, &QComboBox::activated, this, [this](int index) {
        if (m_bindings.servers && index >= 0)
            m_bindings.servers->setActiveServer(m_servers->itemData(index).toString());
        renderSelectedServer();
    });
    connect(m_connectServer, &QPushButton::clicked, this, [this] {
        if (m_bindings.servers && m_connectServer->isEnabled())
            m_bindings.servers->connectToServer(m_servers->currentData().toString());
    });
    connect(m_syncServer, &QPushButton::clicked, this, [this] {
        if (m_bindings.servers && m_syncServer->isEnabled())
            m_bindings.servers->synchronize(m_servers->currentData().toString());
    });
    auto* qualityForm = new QFormLayout;
    m_quality = new QComboBox;
    m_quality->setObjectName("settingsServerQuality");
    m_quality->addItem(tr("自动（流畅优先）"), "auto");
    m_quality->addItem(tr("原始音质"), "original");
    m_quality->addItem(tr("高音质"), "high");
    m_quality->addItem(tr("节省流量"), "data-saver");
    qualityForm->addRow(tr("在线播放音质"), m_quality);
    server->addLayout(qualityForm);
    connect(m_quality, &QComboBox::activated, this, [this](int index) {
        if (!m_bindings.servers || !m_bindings.servers->acceptingRequests()) return;
        const auto profile = m_quality->itemData(index).toString();
        m_bindings.servers->setPreferredQualityProfile(profile);
        const auto snapshot = m_bindings.servers->lanLibrarySnapshot();
        showNotice(snapshot.preferredQualityProfile == profile
            ? tr("在线音质偏好已应用，下一次打开音源时使用。")
            : tr("音质偏好未能应用，请检查连接状态或配置文件权限。"));
        renderServers(snapshot);
    });
    server->addStretch();

    auto* assistant = tab(tr("助手与插件"));
    note(tr("助手与扩展功能"), assistant, true);
    note(tr("在桌宠聊天里可以直接说“下一首”或“打开设置”。"), assistant);
    const auto entry = [this](QVBoxLayout* layout, const QString& title, const char* name, const QString& target) {
        auto* action = button(title, name, layout);
        action->setProperty("settingsEntry", true);
        connect(action, &QPushButton::clicked, this, [this, target] { emit navigateRequested(target); });
    };
    entry(assistant, tr("音乐助手与命令终端"), "settingsOpenAssistant", "assistant");
    entry(assistant, tr("桌宠行为与陪伴设置"), "settingsOpenPet", "desktop-pet");
    entry(assistant, tr("语音朗读设置"), "settingsOpenVoice", "voice");
    entry(assistant, tr("插件管理：启用、停用与故障信息"), "settingsOpenPlugins", "plugins");
    note(tr("当前可用命令"), assistant, true);
    m_commands = new QPlainTextEdit;
    m_commands->setObjectName("settingsCommandHelp");
    m_commands->setReadOnly(true);
    m_commands->setMinimumHeight(160);
    assistant->addWidget(m_commands);
    if (m_bindings.toolReadme) {
        auto* openReadme = new QPushButton(tr("查看 AI 工具 README"));
        assistant->addWidget(openReadme);
        connect(openReadme, &QPushButton::clicked, this, [this] {
            const auto path = m_bindings.toolReadme();
            if (path.isEmpty() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
                showNotice(tr("无法打开当前工具说明。"));
        });
    }
    note(tr("插件未启用时，入口会引导到插件管理。助手服务和模型的专用配置仍由对应插件管理。"), assistant);

    auto* appearance = tab(tr("外观"));
    note(tr("主题与背景"), appearance, true);
    auto* themeForm = new QFormLayout;
    m_theme = new QComboBox;
    m_theme->setObjectName("settingsTheme");
    themeForm->addRow(tr("界面主题"), m_theme);
    appearance->addLayout(themeForm);
    connect(m_theme, &QComboBox::activated, this, [this](int index) {
        if (!m_bindings.themes) return;
        const auto selected = m_theme->itemData(index).toString();
        m_bindings.themes->setTheme(selected);
        showNotice(m_bindings.themes->currentTheme() == selected ? tr("主题已应用。") : tr("主题应用失败。"));
        refresh();
    });
    entry(appearance, tr("主题预览与自定义背景"), "settingsOpenTheme", "theme");
    note(tr("界面动效"), appearance, true);
    m_reducedMotion = new QCheckBox(tr("减少界面动效"));
    m_reducedMotion->setObjectName("settingsReducedMotion");
    appearance->addWidget(m_reducedMotion);
    note(tr("关闭插件入口的弹跳和涟漪，减少切页和滚动动画。"), appearance);
    connect(m_reducedMotion, &QCheckBox::clicked, this, [this](bool reduced) {
        QCoreApplication::instance()->setProperty("qtMusicReducedMotion", reduced);
        if (!m_bindings.saveReducedMotion || !m_bindings.saveReducedMotion(reduced))
            showNotice(tr("动效设置已生效，但未能保存到下次启动。"));
        else
            showNotice(reduced ? tr("已减少界面动效。") : tr("已恢复界面动效。"));
    });
    appearance->addStretch();

    auto* data = tab(tr("数据与关于"));
    note(tr("本机数据"), data, true);
    const auto directory = [this, data](const QString& label, const char* name, const QString& path) {
        auto* info = note(label + tr("\n%1").arg(path.isEmpty() ? tr("尚未初始化") : QDir::toNativeSeparators(path)), data);
        info->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto* open = button(tr("打开%1").arg(label), name, data);
        open->setEnabled(!path.isEmpty());
        connect(open, &QPushButton::clicked, this, [this, path] {
            if (!QDir(path).exists() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
                showNotice(tr("目录尚不存在或系统无法打开，请检查路径。"));
        });
    };
    directory(tr("数据目录"), "settingsOpenData", m_bindings.dataDirectory);
    directory(tr("备份目录"), "settingsOpenBackups", m_bindings.backupDirectory);
    directory(tr("导出目录"), "settingsOpenExports", m_bindings.exportDirectory);
    entry(data, tr("下载管理"), "settingsOpenDownloads", "downloads");
    note(tr("Kzplayer / QtMusic\n版本：%1\nQt：%2\n设置快捷键：Ctrl+,　搜索：Ctrl+K")
        .arg(QCoreApplication::applicationVersion().isEmpty() ? tr("开发版本") : QCoreApplication::applicationVersion(), QString::fromLatin1(qVersion())), data);
    data->addStretch();

    if (m_bindings.servers) m_bindings.servers->observeLanLibrary(this, [this](const auto& snapshot) { renderServers(snapshot); });
    if (m_bindings.audio) m_bindings.audio->observeAudioOutput(this, [this](const auto& snapshot) { renderAudio(snapshot); });
    refresh();
}

void AppSettingsPage::showNotice(const QString& message)
{
    m_notice->setText(message);
    m_notice->setVisible(!message.isEmpty());
}
void AppSettingsPage::showEvent(QShowEvent* event) { QWidget::showEvent(event); refresh(); }
void AppSettingsPage::selectSection(const QString& section)
{
    const QStringList sections{"playback", "server", "assistant", "appearance", "data"};
    const int index = sections.indexOf(section);
    if (index >= 0) m_tabs->setCurrentIndex(index);
}
void AppSettingsPage::refresh()
{
    m_reducedMotion->setChecked(QCoreApplication::instance()->property("qtMusicReducedMotion").toBool());
    const bool writable = m_bindings.playbackWritable && m_bindings.playbackWritable();
    m_playback->setEnabled(writable);
    m_save->setEnabled(writable && m_dirty);
    if (!m_dirty && m_bindings.playbackPreferences) m_playback->setPreferences(m_bindings.playbackPreferences());
    if (!writable) m_saveStatus->setText(tr("当前为只读状态或播放偏好存储不可用，无法保存。"));
    renderServers(m_bindings.servers ? m_bindings.servers->lanLibrarySnapshot() : LanLibrarySnapshot{});
    renderAudio(m_bindings.audio ? m_bindings.audio->audioOutputSnapshot() : AudioOutputSnapshot{});
    const QSignalBlocker blocker(m_theme);
    m_theme->clear();
    m_theme->setEnabled(m_bindings.themes);
    if (m_bindings.themes) {
        for (const auto& id : m_bindings.themes->availableThemes()) {
            const auto theme = QtMusicTheme::themeById(id);
            m_theme->addItem(theme.id == id && !theme.displayName.isEmpty() ? theme.displayName : id, id);
        }
        m_theme->setCurrentIndex(m_theme->findData(m_bindings.themes->currentTheme()));
    }
    QStringList help;
    if (m_bindings.commands) for (const auto& item : m_bindings.commands()) {
        const auto command = item.toObject();
        help.append("/" + command.value("name").toString() + "  " + command.value("description").toString());
    }
    m_commands->setPlainText(help.isEmpty() ? tr("命令通道尚未就绪。") : help.join("\n\n"));
}
void AppSettingsPage::renderServers(const LanLibrarySnapshot& snapshot)
{
    m_serverSnapshot = snapshot;
    const QSignalBlocker blocker(m_servers), qualityBlocker(m_quality);
    const auto previous = m_servers->currentData().toString();
    m_servers->clear();
    for (const auto& server : snapshot.servers)
        m_servers->addItem(server.displayName.isEmpty() ? tr("音乐服务器") : server.displayName, server.serverId);
    int index = m_servers->findData(snapshot.activeServerId.isEmpty() ? previous : snapshot.activeServerId);
    m_servers->setCurrentIndex(index >= 0 ? index : (m_servers->count() ? 0 : -1));
    const bool enabled = m_bindings.servers && snapshot.enabled && m_bindings.servers->acceptingRequests();
    for (auto* action : {m_discover, m_addAddress}) action->setEnabled(enabled);
    m_address->setEnabled(enabled);
    m_servers->setEnabled(enabled && m_servers->count());
    m_quality->setEnabled(enabled);
    m_quality->setCurrentIndex(m_quality->findData(snapshot.preferredQualityProfile));
    renderSelectedServer();
}
void AppSettingsPage::renderSelectedServer()
{
    m_connectServer->setEnabled(false);
    m_syncServer->setEnabled(false);
    if (!m_bindings.servers || !m_serverSnapshot.enabled) {
        m_serverStatus->setText(tr("服务器功能未启用；本地音乐仍可正常使用。"));
        return;
    }
    const QString id = m_servers->currentData().toString();
    for (const auto& server : m_serverSnapshot.servers) if (server.serverId == id) {
        const bool accepting = m_bindings.servers->acceptingRequests();
        m_connectServer->setEnabled(accepting && server.state != LanLibraryServerState::Connecting);
        m_syncServer->setEnabled(accepting && !m_serverSnapshot.syncing && server.state == LanLibraryServerState::Online);
        m_connectServer->setText(server.state == LanLibraryServerState::Online ? tr("重新连接") : tr("连接"));
        m_syncServer->setText(m_serverSnapshot.syncing ? tr("同步中…") : tr("同步曲库"));
        QString status = server.statusMessage;
        if (status.isEmpty()) status = server.state == LanLibraryServerState::Online ? tr("已连接") : tr("等待连接或配对");
        m_serverStatus->setText(tr("%1\n曲库歌曲：%2").arg(status).arg(server.trackCount));
        return;
    }
    m_serverStatus->setText(m_serverSnapshot.statusMessage.isEmpty() ? tr("尚未发现服务器，可输入地址或点击查找。") : m_serverSnapshot.statusMessage);
}
void AppSettingsPage::renderAudio(const AudioOutputSnapshot& snapshot)
{
    const QSignalBlocker blocker(m_outputs);
    m_outputs->clear();
    m_outputs->addItem(tr("系统默认设备"), QVariant::fromValue(AudioOutputKey::systemDefaultKey()));
    int selected = 0;
    for (const auto& device : snapshot.devices) {
        if (device.key.systemDefault || !device.available) continue;
        m_outputs->addItem(device.displayName, QVariant::fromValue(device.key));
        if (device.key == snapshot.desired) selected = m_outputs->count() - 1;
    }
    const bool missing = snapshot.desired.isValid() && !snapshot.desired.systemDefault && selected == 0;
    if (missing) {
        QString name = tr("先前选择的设备");
        for (const auto& device : snapshot.devices)
            if (device.key == snapshot.desired && !device.displayName.isEmpty()) name = device.displayName;
        m_outputs->addItem(tr("%1（当前不可用）").arg(name), QVariant::fromValue(snapshot.desired));
        selected = m_outputs->count() - 1;
    }
    m_outputs->setCurrentIndex(selected);
    m_outputs->setEnabled(m_bindings.audio && snapshot.state != AudioOutputState::Applying && snapshot.state != AudioOutputState::Refreshing);
    m_audioStatus->setText(!m_bindings.audio ? tr("音频输出服务不可用。")
        : snapshot.state == AudioOutputState::Applying ? tr("正在切换设备，等待播放器确认…")
        : !snapshot.errorText.isEmpty() ? snapshot.errorText
        : missing ? tr("所选设备当前不可用，请连接设备或选择其他输出。")
        : snapshot.state == AudioOutputState::Refreshing ? tr("正在刷新音频设备…")
        : snapshot.state == AudioOutputState::NoDevice ? tr("未发现可用音频设备。")
        : tr("设备修改会立即应用，播放状态由播放器确认。"));
}

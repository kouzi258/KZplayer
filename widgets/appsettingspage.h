#pragma once
#include "playback_state/playbackstatestore.h"
#include "interface/ILanLibraryService.h"
#include "interface/IAudioOutputService.h"
#include <QWidget>
#include <QJsonArray>
#include <functional>

class IThemeManager;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QLabel;
class QPushButton;
class QTabWidget;
class QPlainTextEdit;
class PlaybackPreferencesWidget;

struct AppSettingsBindings
{
    std::function<PlaybackPreferences()> playbackPreferences;
    std::function<bool()> playbackWritable;
    std::function<bool(const PlaybackPreferences&, QString*)> savePlayback;
    std::function<bool(bool)> saveReducedMotion;
    std::function<QJsonArray()> commands;
    std::function<QString()> toolReadme;
    ILanLibraryService* servers = nullptr;
    IAudioOutputService* audio = nullptr;
    IThemeManager* themes = nullptr;
    QString dataDirectory;
    QString backupDirectory;
    QString exportDirectory;
};

class AppSettingsPage final : public QWidget
{
    Q_OBJECT
public:
    explicit AppSettingsPage(AppSettingsBindings bindings, QWidget* parent = nullptr);
    void refresh();
    void selectSection(const QString& section);
    void showNotice(const QString& message);
signals:
    void backRequested();
    void navigateRequested(const QString& page);
protected:
    void showEvent(QShowEvent* event) override;
private:
    void renderServers(const LanLibrarySnapshot& snapshot);
    void renderSelectedServer();
    void renderAudio(const AudioOutputSnapshot& snapshot);
    AppSettingsBindings m_bindings;
    PlaybackPreferencesWidget* m_playback;
    QTabWidget* m_tabs;
    QLabel *m_notice, *m_saveStatus, *m_serverStatus, *m_audioStatus;
    QPushButton *m_save, *m_discover, *m_addAddress, *m_connectServer, *m_syncServer;
    QComboBox *m_servers, *m_quality, *m_theme, *m_outputs;
    QCheckBox* m_reducedMotion;
    QLineEdit* m_address;
    QPlainTextEdit* m_commands;
    LanLibrarySnapshot m_serverSnapshot;
    bool m_dirty = false;
};

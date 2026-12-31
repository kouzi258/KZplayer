#pragma once
#include "interface/IBasePlugin.h"
#include "interface/IPluginWidget.h"
#include <QPointer>
#include <QTimer>

class DesktopPetWindow;
class PetPreview;
class QCheckBox;
class QLabel;
class QSlider;

class DesktopPetPlugin final : public QObject, public IBasePlugin, public IPluginWidget
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "desktoppetplugin.json")
    Q_INTERFACES(IBasePlugin IPluginWidget)
public:
    explicit DesktopPetPlugin(QObject* parent = nullptr);
    ~DesktopPetPlugin() override;
    QString name() const override;
    QString version() const override;
    QString description() const override;
    QString author() const override;
    void setCore(IBasePlugin* core) override { m_core = core; }
    IBasePlugin* core() const override { return m_core; }
    QStringList dependencies() const override { return {}; }
    IBaseEventBus* eventManager() const override;
    IDatabaseManager* databaseManager() const override;
    ILogManager* logManager() const override;
    IHttpClientManager* httpClientManager() const override;
    IConfigManager* configManager() const override;
    IThemeManager* themeManager() const override;
    bool initialize() override;
    bool startPlugin() override;
    bool stopPlugin() override;
    void cleanup() override;
    QWidget* widget() const override;
    QString widgetTitle() const override { return QStringLiteral("桌宠"); }
    QIcon widgetIcon() const override;

private slots:
    void onPlayback(const QString&, const QVariantMap& payload);
    void onAudio(const QString&, const QVariantMap& payload);
    void onVoiceSettingsQuery(const QString&, const QVariantMap& payload);

private:
    void buildPage();
    void updateAudioSubscription();
    void saveSettings();
    void refreshStatus();
    void selectDance(const QString& path);
    void publishVoiceSettings();
    IBasePlugin* m_core = nullptr;
    QPointer<QWidget> m_page;
    QPointer<DesktopPetWindow> m_pet;
    QPointer<PetPreview> m_preview;
    QPointer<QCheckBox> m_visibleBox;
    QPointer<QCheckBox> m_danceBox;
    QPointer<QCheckBox> m_voiceBox;
    QPointer<QCheckBox> m_autoWalkBox;
    QPointer<QCheckBox> m_pointerBox;
    QPointer<QSlider> m_sizeSlider;
    QPointer<QLabel> m_status;
    QPointer<QLabel> m_stageTag;
    QPointer<QLabel> m_gifLabel;
    QTimer m_saveTimer;
    bool m_running = false;
    bool m_showPet = true;
    bool m_dance = true;
    bool m_voiceEnabled = true;
    bool m_onTop = true;
    bool m_playing = false;
    QString m_gifPath;
    QString m_title;
};

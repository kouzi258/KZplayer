#ifndef THEMESWITCHERPLUGIN_H
#define THEMESWITCHERPLUGIN_H

#include "interface/IBasePlugin.h"
#include "interface/IPluginMusicTools.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QLabel;
class QPushButton;
class QVBoxLayout;
class QGridLayout;
class QWidget;

class ThemeSwitcherPlugin : public QObject,
                            public IBasePlugin,
                            public IPluginMusicTools,
                            public IPluginWidget,
                            public IPluginWidgetPresentation
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "themeswitcherplugin.json")
    Q_INTERFACES(IBasePlugin
                 IPluginMusicTools
                 IPluginWidget
                 IPluginWidgetPresentation)

public:
    explicit ThemeSwitcherPlugin(QObject* parent = nullptr);
    ~ThemeSwitcherPlugin() override;

    QString name() const override;
    QString version() const override;
    QString description() const override;
    QString author() const override;
    void setCore(IBasePlugin* core) override;
    IBasePlugin* core() const override;
    QStringList dependencies() const override;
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
    QByteArray toolReadme() const override;
    QJsonObject invokeTool(const QString&, const QJsonObject&, QString*) override;

    QWidget* widget() const override;
    QString widgetTitle() const override;
    QIcon widgetIcon() const override;
    QString widgetIconStem() const override;

private:
    void buildPage();
    void rebuildThemeChoices();
    void applyTheme(const QString& themeId);
    void chooseBackgroundImage();
    void refreshState();
    void setChoiceState(const QString& themeId);
    QString displayNameForTheme(const QString& themeId) const;
    void reflowChoices();
    void loadNextPreview();
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    IBasePlugin* m_core;
    bool m_running = false;
    QPointer<QWidget> m_page;
    QPointer<QLabel> m_currentLabel;
    QGridLayout* m_choicesLayout = nullptr;
    QHash<QString, QPointer<QPushButton>> m_themeButtons;
    QStringList m_themeOrder;
    QTimer m_previewTimer;
    QList<QPair<QString, QStringList>> m_pendingScenes;
};

#endif // THEMESWITCHERPLUGIN_H

#pragma once
#include "interface/IBasePlugin.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/IPlaybackRate.h"
#include "interface/PluginCapabilities.h"
#include "music_commands/musiccommandruntime.h"

class CommandCapabilityHost : public QObject, public IBasePlugin, public IHostCapabilityProvider, public IPlaybackRate {
    Q_OBJECT
    Q_INTERFACES(IBasePlugin IHostCapabilityProvider IPlaybackRate)
public:
    MusicCommandRuntime runtime{[] {return QJsonObject{{"state", "paused"}};}};
    bool expose = true;
    QHash<QString,QObject*> extraCapabilities;
    double rate = 1.0;
    double playbackRate() const override { return rate; }
    bool setPlaybackRate(double value) override { rate = value; return true; }
    QObject* hostCapability(const QString& name) const override {
        if (extraCapabilities.contains(name)) return extraCapabilities.value(name);
        if (name == PluginCapabilities::PlaybackRate) return const_cast<CommandCapabilityHost*>(this);
        return expose && name == PluginCapabilities::MusicCommands ? const_cast<MusicCommandRuntime*>(&runtime) : nullptr;
    }
    QString name() const override {return {};}
    QString version() const override {return {};}
    QString description() const override {return {};}
    QString author() const override {return {};}
    QStringList dependencies() const override {return {};}
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override {return nullptr;}
    IBaseEventBus* eventManager() const override {return nullptr;}
    IConfigManager* configManager() const override {return nullptr;}
    IDatabaseManager* databaseManager() const override {return nullptr;}
    ILogManager* logManager() const override {return nullptr;}
    IHttpClientManager* httpClientManager() const override {return nullptr;}
    IThemeManager* themeManager() const override {return nullptr;}
    bool initialize() override {return true;}
    bool startPlugin() override {return true;}
    bool stopPlugin() override {return true;}
    void cleanup() override {}
};

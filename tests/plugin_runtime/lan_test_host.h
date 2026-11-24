#ifndef LAN_TEST_HOST_H
#define LAN_TEST_HOST_H

#include "interface/IBasePlugin.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"

class LanTestHost final : public IBasePlugin, public IHostCapabilityProvider,
                          public IHostMediaActions
{
public:
    IBaseEventBus* events = nullptr;
    QObject* service = nullptr;
    QObject* accountService = nullptr;
    QObject* syncService = nullptr;
    int plays = 0;
    int downloads = 0;
    int favoriteChanges = 0;
    HostMediaTrack lastTrack;
    QObject* hostCapability(const QString& id) const override
    {
        if (id == PluginCapabilities::LanLibrary) return service;
        if (id == PluginCapabilities::AccountSession) return accountService;
        if (id == PluginCapabilities::UserDataSync) return syncService;
        return nullptr;
    }
    QString name() const override { return {}; }
    QString version() const override { return {}; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override { return nullptr; }
    IBaseEventBus* eventManager() const override { return events; }
    IDatabaseManager* databaseManager() const override { return nullptr; }
    ILogManager* logManager() const override { return nullptr; }
    IHttpClientManager* httpClientManager() const override { return nullptr; }
    IConfigManager* configManager() const override { return nullptr; }
    IThemeManager* themeManager() const override { return nullptr; }
    IHostMediaActions* hostMediaActions() const override { return const_cast<LanTestHost*>(this); }
    bool initialize() override { return true; }
    bool startPlugin() override { return true; }
    bool stopPlugin() override { return true; }
    void cleanup() override {}
    bool playQueue(const QList<HostMediaTrack>&, int, QString*) override { ++plays; return true; }
    bool download(const HostMediaTrack& track, QString*) override { ++downloads; lastTrack = track; return true; }
    bool setFavoriteProjection(const HostMediaTrack&, bool, QString*) override
    { ++favoriteChanges; return true; }
};

#endif

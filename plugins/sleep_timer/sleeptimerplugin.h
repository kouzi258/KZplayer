#pragma once

#include "interface/IAsyncPluginMusicTools.h"
#include "interface/IBasePlugin.h"
#include "interface/IHostMusicCommands.h"
#include "interface/IPlaybackBoundary.h"
#include "interface/IPluginLifecycleParticipant.h"
#include "interface/IPluginMusicTools.h"
#include <QPointer>
#include <QTimer>

class SleepTimerPlugin final : public QObject,
                               public IBasePlugin,
                               public IPluginMusicTools,
                               public IAsyncPluginMusicTools,
                               public IPluginLifecycleParticipant {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "sleeptimerplugin.json")
    Q_INTERFACES(IBasePlugin IPluginMusicTools IAsyncPluginMusicTools IPluginLifecycleParticipant)

public:
    SleepTimerPlugin();
    ~SleepTimerPlugin() override { cleanup(); }
    QString name() const override { return QStringLiteral("播放定时"); }
    QString version() const override { return QStringLiteral("1.0.0"); }
    QString author() const override { return "QtMusic"; }
    QString description() const override {
        return QStringLiteral("通过音乐助手定时暂停、继续或播放歌单。");
    }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin *core) override { m_core = core; }
    IBasePlugin *core() const override { return m_core; }
    IBaseEventBus *eventManager() const override { return m_core ? m_core->eventManager() : nullptr; }
    IDatabaseManager *databaseManager() const override { return nullptr; }
    ILogManager *logManager() const override { return nullptr; }
    IHttpClientManager *httpClientManager() const override { return nullptr; }
    IConfigManager *configManager() const override { return nullptr; }
    IThemeManager *themeManager() const override { return nullptr; }
    bool initialize() override;
    bool startPlugin() override;
    bool stopPlugin() override;
    void cleanup() override { stopPlugin(); }
    bool canHotReload() const override { return true; }
    bool beginQuiesce(const QDeadlineTimer &) override;
    bool resumeAfterRollback() override;
    int pendingOperationCount() const override;
    void cancelPendingOperations() override;
    QByteArray toolReadme() const override;
    QJsonObject invokeTool(const QString &, const QJsonObject &, QString *) override;
    void invokeToolAsync(QObject *, const QString &, const QJsonObject &, Completion) override;

private:
    IHostMusicCommands *service() const;
    IPlaybackBoundary *boundary() const;
    bool submit(const QString &, const QJsonObject &, QString &id);
    void drain();
    void fire();
    void clearAlarm();
    QJsonObject status() const;
    QJsonObject arm(const QJsonObject &, const QString &, QString *);
    IBasePlugin *m_core = nullptr;
    QPointer<QObject> m_host, m_player;
    QObject *m_owner = nullptr;
    quint64 m_cursor = 0;
    bool m_quiescing = false;
    QTimer m_alarm;
    QString m_action, m_display, m_playlistRef, m_last, m_fireId;
    struct Lookup {
        QString id;
        QPointer<QObject> operation;
        QJsonObject args;
        Completion done;
    } m_lookup;
};

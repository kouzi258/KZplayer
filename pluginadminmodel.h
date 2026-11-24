#ifndef PLUGINADMINMODEL_H
#define PLUGINADMINMODEL_H

#include "pluginmanager.h"

#include <QList>
#include <QString>
#include <QStringList>

class PluginAdminModel
{
public:
    enum class Action
    {
        LoadFromFile,
        Start,
        Stop,
        Reload,
        Enable,
        Disable,
        Unload
    };

    struct Row
    {
        QString id;
        QString name;
        QString version;
        QString state;
        QString dependencies;
        QString filePath;
        QString author;
        QString error;
        QString generation;
        QString lifecycle;
        QString details;
        bool transactionPending = false;
    };

    struct Snapshot
    {
        QList<Row> rows;
        QString summaryText;
    };

    struct ActionResult
    {
        bool ok = false;
        QString errorMessage;
    };

    explicit PluginAdminModel(PluginManager* manager = nullptr);

    void setPluginManager(PluginManager* manager);
    PluginManager* pluginManager() const;
    void setAdministrator(bool administrator);

    Snapshot snapshot() const;
    ActionResult run(Action action, const QString& pluginIdOrFilePath) const;

    static QString stateText(PluginManager::PluginState state);
    static QString lifecycleText(PluginLifecycleState state);

private:
    PluginManager* m_manager;
    bool m_administrator = false;
};

#endif // PLUGINADMINMODEL_H

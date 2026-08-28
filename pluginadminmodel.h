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

    Snapshot snapshot() const;
    ActionResult run(Action action, const QString& pluginIdOrFilePath) const;

    static QString stateText(PluginManager::PluginState state);

private:
    PluginManager* m_manager;
};

#endif // PLUGINADMINMODEL_H

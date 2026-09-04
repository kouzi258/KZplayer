#include "pluginadminmodel.h"

PluginAdminModel::PluginAdminModel(PluginManager* manager)
    : m_manager(manager)
{
}

void PluginAdminModel::setPluginManager(PluginManager* manager)
{
    m_manager = manager;
}

PluginManager* PluginAdminModel::pluginManager() const
{
    return m_manager;
}

PluginAdminModel::Snapshot PluginAdminModel::snapshot() const
{
    Snapshot snapshot;
    if (!m_manager)
    {
        snapshot.summaryText = QStringLiteral("插件管理器未初始化");
        return snapshot;
    }

    const QList<PluginManager::PluginInfo> plugins = m_manager->knownPlugins();
    int started = 0;
    int failed = 0;
    for (const PluginManager::PluginInfo& plugin : plugins)
    {
        if (plugin.state == PluginManager::PluginState::Started) ++started;
        if (plugin.state == PluginManager::PluginState::Failed) ++failed;

        Row row;
        row.id = plugin.id;
        row.name = plugin.name;
        row.version = plugin.version;
        row.state = stateText(plugin.state);
        if (plugin.transactionPending) row.state = QStringLiteral("升级处理中");
        row.dependencies = plugin.dependencies.join(QStringLiteral(", "));
        row.filePath = plugin.filePath;
        row.author = plugin.author;
        row.error = plugin.errorString;
        if (!plugin.rollbackDiagnostic.isEmpty()) {
            if (!row.error.isEmpty()) row.error.append(QStringLiteral("\n"));
            row.error.append(plugin.rollbackDiagnostic);
        }
        if (!plugin.metadataWarnings.isEmpty())
        {
            if (!row.error.isEmpty())
            {
                row.error.append(QStringLiteral("\n"));
            }
            row.error.append(plugin.metadataWarnings.join(QStringLiteral("\n")));
        }
        snapshot.rows.append(row);
    }

    snapshot.summaryText = QStringLiteral("已发现 %1 个插件，运行中 %2 个，失败 %3 个")
        .arg(plugins.size())
        .arg(started)
        .arg(failed);
    return snapshot;
}

PluginAdminModel::ActionResult PluginAdminModel::run(Action action, const QString& pluginIdOrFilePath) const
{
    ActionResult result;
    if (!m_manager)
    {
        result.errorMessage = QStringLiteral("插件管理器未初始化");
        return result;
    }

    const QString target = pluginIdOrFilePath.trimmed();
    if (target.isEmpty())
    {
        result.errorMessage = action == Action::LoadFromFile
            ? QStringLiteral("请选择插件库")
            : QStringLiteral("请选择插件");
        return result;
    }

    QString error;
    switch (action)
    {
    case Action::LoadFromFile:
        result.ok = m_manager->loadPlugin(target, &error);
        break;
    case Action::Start:
        result.ok = m_manager->startPlugin(target, &error);
        break;
    case Action::Stop:
        result.ok = m_manager->stopPlugin(target, &error);
        break;
    case Action::Reload:
        result.ok = m_manager->reloadPlugin(target, &error);
        break;
    case Action::Enable:
        result.ok = m_manager->enablePlugin(target, &error);
        break;
    case Action::Disable:
        result.ok = m_manager->disablePlugin(target, &error);
        break;
    case Action::Unload:
        result.ok = m_manager->unloadPlugin(target, &error);
        break;
    }

    result.errorMessage = error;
    return result;
}

QString PluginAdminModel::stateText(PluginManager::PluginState state)
{
    switch (state)
    {
    case PluginManager::PluginState::Discovered: return QStringLiteral("已发现");
    case PluginManager::PluginState::Loaded: return QStringLiteral("已加载");
    case PluginManager::PluginState::Initialized: return QStringLiteral("已初始化");
    case PluginManager::PluginState::Started: return QStringLiteral("运行中");
    case PluginManager::PluginState::Stopped: return QStringLiteral("已停止");
    case PluginManager::PluginState::Failed: return QStringLiteral("失败");
    case PluginManager::PluginState::Disabled: return QStringLiteral("已禁用");
    }
    return QStringLiteral("未知");
}

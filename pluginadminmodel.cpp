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

void PluginAdminModel::setAdministrator(bool administrator)
{
    m_administrator = administrator;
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
    int visible = 0;
    for (const PluginManager::PluginInfo& plugin : plugins)
    {
        if (!m_administrator && plugin.id == QStringLiteral("qt_music.admin")) continue;
        ++visible;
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
        row.generation = QString::number(plugin.activeGeneration);
        row.lifecycle = lifecycleText(plugin.lifecycleState);
        row.transactionPending = plugin.transactionPending;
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
        row.details = QStringLiteral("ID: %1\n来源: %2\n作者: %3\n依赖: %4\n代次: %5 | 生命周期: %6 | 事务: %7\n提供能力:\n%8\n当前能力解析:\n%9\n当前摘要: %10\n自动重试抑制摘要: %11\n最近回滚/清理诊断: %12")
            .arg(row.id, row.filePath, row.author, row.dependencies, row.generation,
                 row.lifecycle, row.transactionPending ? QStringLiteral("进行中") : QStringLiteral("空闲"),
                 plugin.providedCapabilities.join('\n'), plugin.resolvedCapabilities.join('\n'))
            .arg(QString::fromLatin1(plugin.sourceDigest.toHex()),
                 plugin.failedSourceDigest.isEmpty() ? QStringLiteral("无")
                    : QString::fromLatin1(plugin.failedSourceDigest.toHex()), plugin.rollbackDiagnostic);
        snapshot.rows.append(row);
    }

    snapshot.summaryText = QStringLiteral("已发现 %1 个插件，运行中 %2 个，失败 %3 个")
        .arg(visible)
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
    if (!m_administrator && target == QStringLiteral("qt_music.admin"))
    {
        result.errorMessage = QStringLiteral("当前账户无服务器管理权限");
        return result;
    }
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

QString PluginAdminModel::lifecycleText(PluginLifecycleState state)
{
    switch (state) {
    case PluginLifecycleState::Discovered: return QStringLiteral("已发现");
    case PluginLifecycleState::Loaded: return QStringLiteral("已加载");
    case PluginLifecycleState::Initialized: return QStringLiteral("已初始化");
    case PluginLifecycleState::Starting: return QStringLiteral("启动中");
    case PluginLifecycleState::Started: return QStringLiteral("运行中");
    case PluginLifecycleState::Staging: return QStringLiteral("候选准备中");
    case PluginLifecycleState::Quiescing: return QStringLiteral("排空中");
    case PluginLifecycleState::Stopping: return QStringLiteral("停止中");
    case PluginLifecycleState::Stopped: return QStringLiteral("已停止");
    case PluginLifecycleState::Unloading: return QStringLiteral("卸载中");
    case PluginLifecycleState::RollingBack: return QStringLiteral("回滚中");
    case PluginLifecycleState::Failed: return QStringLiteral("失败");
    case PluginLifecycleState::Disabled: return QStringLiteral("已禁用");
    }
    return QStringLiteral("未知");
}

#include "plugincontrolpage.h"

#include <QFileDialog>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include "widgets/musicfeedback.h"
#include <QPushButton>
#include <QAbstractItemView>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

PluginControlPage::PluginControlPage(QWidget* parent)
    : QWidget(parent)
    , m_manager(nullptr)
    , m_model(nullptr)
    , m_summaryLabel(nullptr)
    , m_table(nullptr)
    , m_loadButton(nullptr)
    , m_refreshButton(nullptr)
    , m_startButton(nullptr)
    , m_stopButton(nullptr)
    , m_reloadButton(nullptr)
    , m_openButton(nullptr)
    , m_enableButton(nullptr)
    , m_disableButton(nullptr)
    , m_unloadButton(nullptr)
    , m_backButton(nullptr)
{
    setObjectName(QStringLiteral("pluginControlPage"));
    setProperty("pluginPage", true);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(24, 24, 24, 24);
    rootLayout->setSpacing(14);

    auto* titleLabel = new QLabel(QStringLiteral("插件管理"), this);
    titleLabel->setObjectName(QStringLiteral("pluginTitle"));
    titleLabel->setProperty("textRole", "title");
    m_summaryLabel = new QLabel(QStringLiteral("插件系统尚未刷新"), this);
    m_summaryLabel->setObjectName(QStringLiteral("pluginSummary"));
    m_summaryLabel->setProperty("textRole", "secondary");

    auto* topRow = new QHBoxLayout;
    topRow->addWidget(titleLabel);
    topRow->addStretch();
    m_backButton = new QPushButton(QStringLiteral("返回"), this);
    topRow->addWidget(m_backButton);

    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("pluginTable"));
    m_table->setColumnCount(8);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("ID"),
        QStringLiteral("名称"),
        QStringLiteral("版本"),
        QStringLiteral("状态"),
        QStringLiteral("代次"),
        QStringLiteral("生命周期"),
        QStringLiteral("事务"),
        QStringLiteral("错误")
    });
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setMaximumSectionSize(260);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_details = new QPlainTextEdit(this);
    m_details->setObjectName(QStringLiteral("pluginDiagnostics"));
    m_details->setReadOnly(true);
    m_details->setMaximumHeight(180);
    m_details->setMinimumHeight(100);

    auto* actionRow = new QHBoxLayout;
    m_loadButton = new QPushButton(QStringLiteral("手动加载"), this);
    m_loadButton->setObjectName(QStringLiteral("primaryButton"));
    m_refreshButton = new QPushButton(QStringLiteral("刷新"), this);
    m_startButton = new QPushButton(QStringLiteral("启动"), this);
    m_stopButton = new QPushButton(QStringLiteral("停止"), this);
    m_reloadButton = new QPushButton(QStringLiteral("重载"), this);
    m_openButton = new QPushButton(QStringLiteral("打开界面"), this);
    m_enableButton = new QPushButton(QStringLiteral("启用"), this);
    m_disableButton = new QPushButton(QStringLiteral("禁用"), this);
    m_unloadButton = new QPushButton(QStringLiteral("卸载"), this);
    m_unloadButton->setObjectName(QStringLiteral("dangerButton"));

    actionRow->addWidget(m_loadButton);
    actionRow->addWidget(m_refreshButton);
    actionRow->addStretch();
    actionRow->addWidget(m_startButton);
    actionRow->addWidget(m_stopButton);
    actionRow->addWidget(m_reloadButton);
    actionRow->addWidget(m_openButton);
    actionRow->addWidget(m_enableButton);
    actionRow->addWidget(m_disableButton);
    actionRow->addWidget(m_unloadButton);

    rootLayout->addLayout(topRow);
    rootLayout->addWidget(m_summaryLabel);
    rootLayout->addWidget(m_table, 1);
    rootLayout->addWidget(m_details);
    rootLayout->addLayout(actionRow);

    connect(m_backButton, &QPushButton::clicked, this, &PluginControlPage::backRequested);
    connect(m_loadButton, &QPushButton::clicked, this, &PluginControlPage::loadPluginFromFile);
    connect(m_refreshButton, &QPushButton::clicked, this, &PluginControlPage::refresh);
    connect(m_startButton, &QPushButton::clicked, this, &PluginControlPage::startSelectedPlugin);
    connect(m_stopButton, &QPushButton::clicked, this, &PluginControlPage::stopSelectedPlugin);
    connect(m_reloadButton, &QPushButton::clicked, this, &PluginControlPage::reloadSelectedPlugin);
    connect(m_openButton, &QPushButton::clicked, this, &PluginControlPage::openSelectedPlugin);
    connect(m_enableButton, &QPushButton::clicked, this, &PluginControlPage::enableSelectedPlugin);
    connect(m_disableButton, &QPushButton::clicked, this, &PluginControlPage::disableSelectedPlugin);
    connect(m_unloadButton, &QPushButton::clicked, this, &PluginControlPage::unloadSelectedPlugin);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int, int) {
        openSelectedPlugin();
    });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &PluginControlPage::updateSelection);
    updateSelection();
}

void PluginControlPage::setPluginManager(PluginManager* manager)
{
    if (m_manager == manager)
    {
        refresh();
        return;
    }

    if (m_manager)
    {
        disconnect(m_manager, nullptr, this, nullptr);
    }

    m_manager = manager;
    m_model.setPluginManager(manager);
    if (!m_manager)
    {
        refresh();
        return;
    }

    connect(m_manager, &PluginManager::pluginDiscovered, this, &PluginControlPage::refresh);
    connect(m_manager, &PluginManager::pluginLoaded, this, &PluginControlPage::refresh);
    connect(m_manager, &PluginManager::pluginStarted, this, &PluginControlPage::refresh);
    connect(m_manager, &PluginManager::pluginStopped, this, &PluginControlPage::refresh);
    connect(m_manager, &PluginManager::pluginUnloaded, this, &PluginControlPage::refresh);
    connect(m_manager, &PluginManager::pluginReloaded, this, &PluginControlPage::refresh);
    connect(m_manager, &PluginManager::reloadFinished, this, &PluginControlPage::refresh);
    connect(m_manager, &PluginManager::pluginDiagnosticsChanged, this,
            &PluginControlPage::refresh, Qt::QueuedConnection);
    connect(m_manager, &PluginManager::pluginDisabled, this, &PluginControlPage::refresh);
    connect(m_manager, &PluginManager::pluginEnabled, this, &PluginControlPage::refresh);
    connect(m_manager, &PluginManager::pluginLoadFailed, this, [this](const QString&, const QString&) {
        refresh();
    });
    refresh();
}

void PluginControlPage::setAdministrator(bool administrator)
{
    m_model.setAdministrator(administrator);
    refresh();
}

void PluginControlPage::refresh()
{
    const QString selectedId = selectedPluginId();
    const QSignalBlocker blocker(m_table);
    const PluginAdminModel::Snapshot snapshot = m_model.snapshot();
    m_table->clearSelection();
    m_table->setRowCount(snapshot.rows.size());

    int row = 0;
    for (const PluginAdminModel::Row& plugin : snapshot.rows)
    {
        const QStringList values = {
            plugin.id,
            plugin.name,
            plugin.version,
            plugin.state,
            plugin.generation,
            plugin.lifecycle,
            plugin.transactionPending ? QStringLiteral("进行中") : QStringLiteral("空闲"),
            plugin.error
        };

        for (int col = 0; col < values.size(); ++col)
        {
            auto* item = new QTableWidgetItem(values.at(col));
            if (col == 0)
            {
                item->setData(Qt::UserRole, plugin.id);
                item->setData(Qt::UserRole + 1, plugin.details);
                item->setData(Qt::UserRole + 2, plugin.transactionPending);
            }
            item->setToolTip(values.at(col));
            m_table->setItem(row, col, item);
        }
        if (plugin.id == selectedId) m_table->selectRow(row);
        ++row;
    }

    m_summaryLabel->setText(snapshot.summaryText);
    updateSelection();
}

void PluginControlPage::updateSelection()
{
    const auto selected = m_table->selectedItems();
    const auto* item = selected.isEmpty() ? nullptr : m_table->item(selected.first()->row(), 0);
    const bool available = item && !item->data(Qt::UserRole + 2).toBool();
    m_details->setPlainText(item ? item->data(Qt::UserRole + 1).toString() : QString());
    for (auto* button : {m_startButton, m_stopButton, m_reloadButton, m_openButton,
                         m_enableButton, m_disableButton, m_unloadButton})
        button->setEnabled(available);
}

void PluginControlPage::loadPluginFromFile()
{
    if (!m_manager)
    {
        return;
    }

    QString filter;
#if defined(Q_OS_WIN)
    filter = QStringLiteral("插件库 (*.dll)");
#elif defined(Q_OS_MACOS)
    filter = QStringLiteral("插件库 (*.dylib *.so)");
#else
    filter = QStringLiteral("插件库 (*.so)");
#endif
    const QString filePath = QFileDialog::getOpenFileName(this,
                                                          QStringLiteral("选择插件库"),
                                                          QString(),
                                                          filter);
    if (filePath.isEmpty())
    {
        return;
    }

    runPluginAction(m_model.run(PluginAdminModel::Action::LoadFromFile, filePath));
}

void PluginControlPage::startSelectedPlugin()
{
    runPluginAction(m_model.run(PluginAdminModel::Action::Start, selectedPluginId()));
}

void PluginControlPage::stopSelectedPlugin()
{
    runPluginAction(m_model.run(PluginAdminModel::Action::Stop, selectedPluginId()));
}

void PluginControlPage::reloadSelectedPlugin()
{
    runPluginAction(m_model.run(PluginAdminModel::Action::Reload, selectedPluginId()));
}

void PluginControlPage::openSelectedPlugin()
{
    if (!m_openButton->isEnabled()) return;
    const QString pluginId = selectedPluginId();
    if (!pluginId.isEmpty())
    {
        emit openPluginRequested(pluginId);
    }
}

void PluginControlPage::enableSelectedPlugin()
{
    runPluginAction(m_model.run(PluginAdminModel::Action::Enable, selectedPluginId()));
}

void PluginControlPage::disableSelectedPlugin()
{
    runPluginAction(m_model.run(PluginAdminModel::Action::Disable, selectedPluginId()));
}

void PluginControlPage::unloadSelectedPlugin()
{
    runPluginAction(m_model.run(PluginAdminModel::Action::Unload, selectedPluginId()));
}

QString PluginControlPage::selectedPluginId() const
{
    const QList<QTableWidgetItem*> selected = m_table->selectedItems();
    if (selected.isEmpty())
    {
        return {};
    }
    return m_table->item(selected.first()->row(), 0)->data(Qt::UserRole).toString();
}

void PluginControlPage::runPluginAction(const PluginAdminModel::ActionResult& result)
{
    refresh();
    if (!result.ok)
    {
        MusicFeedback::warning(this,
                             QStringLiteral("插件管理"),
                             result.errorMessage.isEmpty() ? QStringLiteral("操作失败") : result.errorMessage);
    }
}

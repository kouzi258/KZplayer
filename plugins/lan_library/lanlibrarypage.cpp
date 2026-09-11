#include "lanlibrarypage.h"

#include "ui_lanlibrarypage.h"

#include <QHeaderView>
#include <QIcon>
#include <QListWidgetItem>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <QTableWidgetItem>
#include <QToolButton>

#include <algorithm>

LanLibraryPage::LanLibraryPage(
    ILanLibraryService* service,
    QWidget* parent)
    : QWidget(parent)
    , ui(new Ui::LanLibraryPage)
    , m_service(service)
{
    ui->setupUi(this);
    setObjectName(QStringLiteral("lanLibraryPage"));
    ui->qualityCombo->setItemData(0, QStringLiteral("original"));
    ui->qualityCombo->setItemData(1, QStringLiteral("high"));
    ui->qualityCombo->setItemData(2, QStringLiteral("data-saver"));

    ui->pairingCodeEdit->setValidator(
        new QRegularExpressionValidator(
            QRegularExpression(QStringLiteral("[0-9]{0,6}")),
            ui->pairingCodeEdit));
    ui->trackTable->verticalHeader()->setVisible(false);
    ui->trackTable->horizontalHeader()->setMinimumHeight(38);
    ui->trackTable->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::Stretch);
    for (int column = 1; column <= 3; ++column)
    {
        ui->trackTable->horizontalHeader()->setSectionResizeMode(
            column, QHeaderView::ResizeToContents);
    }
    for (int column = 4; column <= 6; ++column)
    {
        ui->trackTable->horizontalHeader()->setSectionResizeMode(
            column, QHeaderView::Fixed);
        ui->trackTable->setColumnWidth(column, 46);
    }
    ui->contentSplitter->setStretchFactor(0, 0);
    ui->contentSplitter->setStretchFactor(1, 1);
    ui->contentSplitter->setSizes({280, 920});

    connect(ui->discoverButton, &QPushButton::clicked,
            this, [this]() {
        if (!acceptsCommands()) return;
        if (m_service)
        {
            m_service->startDiscovery();
        }
    });
    connect(ui->addAddressButton, &QPushButton::clicked,
            this, [this]() {
        if (!acceptsCommands()) return;
        if (!m_service)
        {
            return;
        }
        const QString address = ui->manualAddressEdit->text().trimmed();
        if (!address.isEmpty())
        {
            m_service->addManualAddress(address);
            ui->manualAddressEdit->clear();
        }
    });
    connect(ui->manualAddressEdit, &QLineEdit::returnPressed,
            ui->addAddressButton, &QPushButton::click);
    connect(ui->serverList, &QListWidget::currentRowChanged,
            this, &LanLibraryPage::selectServerRow);
    connect(ui->connectButton, &QPushButton::clicked,
            this, [this]() {
        if (!acceptsCommands()) return;
        if (m_service && !m_model.activeServer().isEmpty())
        {
            m_service->connectToServer(m_model.activeServer());
        }
    });
    connect(ui->forgetButton, &QPushButton::clicked,
            this, [this]() {
        if (!acceptsCommands()) return;
        if (m_service && !m_model.activeServer().isEmpty())
        {
            m_service->forget(m_model.activeServer());
        }
    });
    connect(ui->pairButton, &QPushButton::clicked,
            this, [this]() {
        if (!acceptsCommands()) return;
        if (!m_service || m_model.activeServer().isEmpty())
        {
            return;
        }
        m_service->pair(m_model.activeServer(),
                        ui->pairingCodeEdit->text(),
                        ui->fingerprintCheck->isChecked());
    });
    connect(ui->syncButton, &QPushButton::clicked,
            this, [this]() {
        if (!acceptsCommands()) return;
        if (m_service && !m_model.activeServer().isEmpty())
        {
            m_service->synchronize(m_model.activeServer());
        }
    });
    connect(ui->searchEdit, &QLineEdit::textChanged,
            this, [this](const QString& text) {
        if (!acceptsCommands()) return;
        m_model.setSearchText(text);
        rebuildTracks();
    });
    connect(ui->qualityCombo,
            qOverload<int>(&QComboBox::currentIndexChanged),
            this,
            [this](int index) {
        if (!acceptsCommands()) return;
        if (m_service && index >= 0)
        {
            m_service->setPreferredQualityProfile(
                ui->qualityCombo->itemData(index).toString());
        }
    });
    connect(ui->playAllButton, &QPushButton::clicked,
            this, [this]() {
        if (!acceptsCommands()) return;
        const QList<HostMediaTrack> tracks = visibleMedia();
        if (!tracks.isEmpty())
        {
            emit playRequested(tracks, 0);
        }
    });
    connect(ui->trackTable, &QTableWidget::cellDoubleClicked,
            this, [this](int row, int) {
        if (!acceptsCommands()) return;
        const QList<HostMediaTrack> tracks = visibleMedia();
        if (row >= 0 && row < tracks.size())
        {
            emit playRequested(tracks, row);
        }
    });

    if (m_service)
    {
        m_observation = m_service->observeLanLibrary(
            this,
            [this](const LanLibrarySnapshot& snapshot) {
            render(snapshot);
        });
        render(m_service->lanLibrarySnapshot());
    }
    else
    {
        LanLibrarySnapshot disabled;
        render(disabled);
    }
}

LanLibraryPage::~LanLibraryPage()
{
    disconnect(m_observation);
    delete ui;
}

void LanLibraryPage::setAcceptingRequests(bool accepting)
{
    if (m_acceptingRequests == accepting) return;
    m_acceptingRequests = accepting;
    setEnabled(accepting);
    disconnect(m_observation);
    m_observation = {};
    if (accepting && m_service) {
        m_observation = m_service->observeLanLibrary(this,
            [this](const LanLibrarySnapshot& snapshot) { render(snapshot); });
        render(m_service->lanLibrarySnapshot());
    }
}

void LanLibraryPage::render(
    const LanLibrarySnapshot& snapshot)
{
    if (!m_acceptingRequests) return;
    const QString previous = m_model.activeServer();
    m_model.setSnapshot(snapshot);
    if (!previous.isEmpty())
    {
        m_model.setActiveServer(previous);
    }
    rebuildServers();
    renderActiveServer();
    rebuildTracks();
    const int qualityIndex = ui->qualityCombo->findData(
        snapshot.preferredQualityProfile);
    if (qualityIndex >= 0 && qualityIndex != ui->qualityCombo->currentIndex())
    {
        const QSignalBlocker blocker(ui->qualityCombo);
        ui->qualityCombo->setCurrentIndex(qualityIndex);
    }

    const bool enabled = snapshot.enabled;
    ui->manualAddressEdit->setEnabled(enabled);
    ui->addAddressButton->setEnabled(enabled);
    ui->discoverButton->setEnabled(enabled);
    ui->syncButton->setEnabled(enabled && !snapshot.syncing);
    if (!enabled)
    {
        ui->statusLabel->setText(
            tr("局域网功能不可用，宿主资料库可能处于只读恢复模式"));
    }
}

void LanLibraryPage::rebuildServers()
{
    const QString active = m_model.activeServer();
    const QList<LanLibraryServer> servers = m_model.serverRows();
    ui->serverCountLabel->setText(tr("%1 台").arg(servers.size()));
    ui->serverList->blockSignals(true);
    ui->serverList->clear();
    int selectedRow = -1;
    for (int row = 0; row < servers.size(); ++row)
    {
        const LanLibraryServer& server = servers.at(row);
        auto* item = new QListWidgetItem(
            QStringLiteral("%1\n%2 · %3 首")
                .arg(server.displayName,
                     LanLibraryModel::stateText(server.state))
                .arg(server.trackCount),
            ui->serverList);
        item->setData(Qt::UserRole, server.serverId);
        item->setToolTip(server.addresses.join(QLatin1Char('\n')));
        if (server.serverId == active)
        {
            selectedRow = row;
        }
    }
    if (selectedRow >= 0)
    {
        ui->serverList->setCurrentRow(selectedRow);
    }
    ui->serverList->blockSignals(false);
}

void LanLibraryPage::rebuildTracks()
{
    const QList<LanLibraryTrack> tracks = m_model.visibleTracks();
    ui->trackTable->setRowCount(0);
    for (int row = 0; row < tracks.size(); ++row)
    {
        const LanLibraryTrack track = tracks.at(row);
        ui->trackTable->insertRow(row);
        ui->trackTable->setRowHeight(row, 48);
        ui->trackTable->setItem(row, 0,
            new QTableWidgetItem(track.media.title));
        ui->trackTable->setItem(row, 1,
            new QTableWidgetItem(track.media.artist));
        ui->trackTable->setItem(row, 2,
            new QTableWidgetItem(track.media.album));
        ui->trackTable->setItem(row, 3,
            new QTableWidgetItem(track.available
                ? tr("在线")
                : tr("离线缓存可用时可播放")));

        auto* favorite = new QToolButton(ui->trackTable);
        favorite->setText(track.favorite
            ? QStringLiteral("♥")
            : QStringLiteral("♡"));
        favorite->setToolTip(track.favorite
            ? tr("取消收藏")
            : tr("收藏"));
        favorite->setProperty("iconOnlyAction", true);
        connect(favorite, &QToolButton::clicked,
                this, [this, track]() {
            if (!acceptsCommands()) return;
            m_model.setFavorite(track.media.mediaId,
                                !track.favorite);
            emit favoriteRequested(track.media,
                                   !track.favorite);
            rebuildTracks();
        });
        ui->trackTable->setCellWidget(row, 4, favorite);

        auto* download = new QToolButton(ui->trackTable);
        download->setText(QStringLiteral("↓"));
        download->setToolTip(tr("下载到本地"));
        download->setProperty("iconOnlyAction", true);
        connect(download, &QToolButton::clicked,
                this, [this, track]() {
            if (!acceptsCommands()) return;
            emit downloadRequested(track.media);
        });
        ui->trackTable->setCellWidget(row, 5, download);

        auto* play = new QToolButton(ui->trackTable);
        play->setText(QStringLiteral("▶"));
        play->setToolTip(tr("播放"));
        play->setProperty("iconOnlyAction", true);
        connect(play, &QToolButton::clicked,
                this, [this, row]() {
            if (!acceptsCommands()) return;
            const QList<HostMediaTrack> tracks = visibleMedia();
            if (row >= 0 && row < tracks.size())
            {
                emit playRequested(tracks, row);
            }
        });
        ui->trackTable->setCellWidget(row, 6, play);
    }
    ui->playAllButton->setEnabled(!tracks.isEmpty());
    if (!tracks.isEmpty())
    {
        ui->libraryStack->setCurrentWidget(ui->tracksPage);
        return;
    }

    ui->libraryStack->setCurrentWidget(ui->emptyStatePage);
    if (m_model.serverRows().isEmpty())
    {
        ui->lanEmptyState->setText(tr("尚未发现音乐服务器"));
        ui->lanEmptyStateHint->setText(
            tr("确认服务器已启动，或在上方输入 HTTPS 地址"));
    }
    else if (m_model.activeServer().isEmpty())
    {
        ui->lanEmptyState->setText(tr("选择一台服务器"));
        ui->lanEmptyStateHint->setText(
            tr("连接后即可浏览、播放和下载共享曲库"));
    }
    else
    {
        ui->lanEmptyState->setText(tr("这台服务器还没有歌曲"));
        ui->lanEmptyStateHint->setText(
            tr("同步目录后，新内容会自动出现在这里"));
    }
}

void LanLibraryPage::renderActiveServer()
{
    const QList<LanLibraryServer> servers = m_model.serverRows();
    const QString active = m_model.activeServer();
    const auto found = std::find_if(
        servers.cbegin(), servers.cend(),
        [&active](const LanLibraryServer& server) {
        return server.serverId == active;
    });
    if (found == servers.cend())
    {
        ui->serverTitleLabel->setText(tr("选择一台服务器"));
        ui->statusLabel->setText(tr("正在查找局域网中的 QtMusic 服务"));
        ui->fingerprintLabel->clear();
        ui->pairingPanel->setVisible(false);
        ui->connectButton->setEnabled(false);
        ui->forgetButton->setEnabled(false);
        return;
    }

    ui->serverTitleLabel->setText(found->displayName);
    ui->statusLabel->setText(found->statusMessage.isEmpty()
        ? LanLibraryModel::stateText(found->state)
        : found->statusMessage);
    ui->fingerprintLabel->setText(found->fingerprint.isEmpty()
        ? QString()
        : tr("SHA-256：%1").arg(found->fingerprint));
    ui->pairingPanel->setVisible(
        found->state == LanLibraryServerState::PairingRequired
        || found->state == LanLibraryServerState::PairingCodeRejected);
    ui->connectButton->setEnabled(
        found->state != LanLibraryServerState::Connecting);
    ui->connectButton->setText(
        found->state == LanLibraryServerState::Online
            ? tr("重新连接")
            : tr("连接"));
    ui->forgetButton->setEnabled(true);
}

void LanLibraryPage::selectServerRow(int row)
{
    if (!acceptsCommands()) return;
    QListWidgetItem* item = ui->serverList->item(row);
    if (!item)
    {
        return;
    }
    const QString serverId = item->data(Qt::UserRole).toString();
    m_model.setActiveServer(serverId);
    if (m_service)
    {
        m_service->setActiveServer(serverId);
    }
    renderActiveServer();
    rebuildTracks();
}

QList<HostMediaTrack> LanLibraryPage::visibleMedia() const
{
    QList<HostMediaTrack> media;
    const QList<LanLibraryTrack> tracks = m_model.visibleTracks();
    media.reserve(tracks.size());
    for (const LanLibraryTrack& track : tracks)
    {
        media.append(track.media);
    }
    return media;
}

bool LanLibraryPage::acceptsCommands() const
{
    return m_acceptingRequests && m_service && m_service->acceptingRequests();
}

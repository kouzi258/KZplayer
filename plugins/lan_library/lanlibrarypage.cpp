#include "widgets/pageinsets.h"
#include "lanlibrarypage.h"
#include "widgets/pagetransitioncontroller.h"
#include <QResizeEvent>
#include "themediconbutton.h"

#include "ui_lanlibrarypage.h"

#include <QHeaderView>
#include <QIcon>
#include <QListWidgetItem>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QTimer>
#include <QScrollBar>

#include <algorithm>

LanLibraryPage::LanLibraryPage(
    ILanLibraryService* service,
    QWidget* parent)
    : QWidget(parent)
    , ui(new Ui::LanLibraryPage)
    , m_service(service)
{
    ui->setupUi(this);
    PageInsets::apply(this);
    ui->trackTable->setColumnCount(8);
    ui->trackTable->setHorizontalHeaderItem(7, new QTableWidgetItem(QStringLiteral("MV")));
    ui->trackTable->horizontalHeader()->setSectionResizeMode(7, QHeaderView::Fixed);
    ui->trackTable->setColumnWidth(7, 48); ui->trackTable->setColumnHidden(7, true);
    setObjectName(QStringLiteral("lanLibraryPage"));
    ui->serverPanel->setMinimumWidth(180);
    ui->serverPanel->setMaximumWidth(260);
    ui->pageSubtitleLabel->setWordWrap(true);
    ui->headerLayout->setStretch(0, 1);
    ui->serverList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    ui->trackTable->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    PageTransitionController::watch(this);
    ui->trackActions->removeWidget(ui->searchEdit);
    auto* actionRow = new QWidget(ui->lanToolBar);
    actionRow->setLayout(ui->trackActions);
    auto* toolRows = new QVBoxLayout;
    toolRows->setContentsMargins(0, 0, 0, 0);
    toolRows->setSpacing(8);
    toolRows->addWidget(ui->searchEdit);
    toolRows->addWidget(actionRow);
    ui->lanToolBar->setLayout(toolRows);
    ui->pairingLayout->removeWidget(ui->pairingLabel);
    auto* pairingFields = new QWidget(ui->pairingPanel);
    pairingFields->setLayout(ui->pairingLayout);
    ui->pairingLayout->setContentsMargins(0, 0, 0, 0);
    auto* pairingRows = new QVBoxLayout;
    pairingRows->setContentsMargins(12, 9, 12, 9);
    pairingRows->setSpacing(8);
    pairingRows->addWidget(ui->pairingLabel);
    pairingRows->addWidget(pairingFields);
    ui->pairingPanel->setLayout(pairingRows);
    ui->pairingLabel->setWordWrap(true);
    ui->serverTitleLabel->setWordWrap(true);
    m_accountPanel = new QFrame(ui->lanStatusPanel);
    m_accountPanel->setObjectName(QStringLiteral("lanAccountRegistrationPanel"));
    auto* accountLayout = new QVBoxLayout(m_accountPanel);
    accountLayout->setContentsMargins(0, 10, 0, 0);
    accountLayout->setSpacing(8);
    auto* accountHint = new QLabel(tr("服务器已绑定。注册普通账户后，可同步收藏、歌单和站内信。"), m_accountPanel);
    accountHint->setWordWrap(true);
    accountHint->setProperty("textRole", QStringLiteral("secondary"));
    accountLayout->addWidget(accountHint);
    auto* accountActions = new QHBoxLayout;
    auto* registerButton = new QPushButton(tr("注册普通账户"), m_accountPanel);
    registerButton->setObjectName(QStringLiteral("lanRegisterButton"));
    registerButton->setProperty("primary", true);
    auto* loginButton = new QPushButton(tr("已有账户，去登录"), m_accountPanel);
    loginButton->setObjectName(QStringLiteral("lanAccountLoginButton"));
    accountActions->addWidget(registerButton);
    accountActions->addWidget(loginButton);
    accountActions->addStretch();
    accountLayout->addLayout(accountActions);
    ui->statusLayout->addWidget(m_accountPanel);
    m_accountPanel->hide();
    connect(registerButton, &QPushButton::clicked, this, [this]() {
        if (acceptsCommands() && m_accountPanel->isVisible())
            emit accountRegistrationRequested(m_model.activeServer());
    });
    connect(loginButton, &QPushButton::clicked, this, [this]() {
        if (acceptsCommands() && m_accountPanel->isVisible())
            emit accountLoginRequested(m_model.activeServer());
    });
    auto fingerprintPolicy = ui->fingerprintLabel->sizePolicy();
    fingerprintPolicy.setHorizontalPolicy(QSizePolicy::Ignored);
    ui->fingerprintLabel->setSizePolicy(fingerprintPolicy);
    auto* libraryScroll = new QScrollArea;
    libraryScroll->setObjectName(QStringLiteral("lanLibraryScroll"));
    libraryScroll->setWidgetResizable(true);
    libraryScroll->setFrameShape(QFrame::NoFrame);
    ui->contentSplitter->replaceWidget(1, libraryScroll);
    libraryScroll->setWidget(ui->libraryPanel);
    ui->qualityCombo->insertItem(0, tr("自动（流畅优先）"));
    ui->qualityCombo->setItemData(0, QStringLiteral("auto"));
    ui->qualityCombo->setItemData(1, QStringLiteral("original"));
    ui->qualityCombo->setItemData(2, QStringLiteral("high"));
    ui->qualityCombo->setItemData(3, QStringLiteral("data-saver"));
    ui->qualityCombo->setToolTip(tr("自动模式优先保证流畅，弱网时降低码率；下载仍保留原文件。"));

    ui->pairingCodeEdit->setValidator(
        new QRegularExpressionValidator(
            QRegularExpression(QStringLiteral("[0-9]{0,6}")),
            ui->pairingCodeEdit));
    ui->trackTable->verticalHeader()->setVisible(false);
    ui->trackTable->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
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

void LanLibraryPage::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    const int rail = width() < 900 ? 190 : 240;
    ui->serverPanel->setMaximumWidth(rail);
    if (rail != m_railTarget) {
        m_railTarget = rail;
        QTimer::singleShot(0,this,[this,rail] {
            ui->contentSplitter->setSizes({rail,qMax(200,ui->contentSplitter->width()-rail)});
        });
    }
    auto* header = ui->trackTable->horizontalHeader();
    header->setSectionResizeMode(1, QHeaderView::Fixed);
    ui->trackTable->setColumnWidth(1, width() < 1000 ? 120 : 170);
    ui->trackTable->setColumnHidden(2, width() < 1100);
    ui->trackTable->setColumnHidden(3, width() < 900);
}

LanLibraryPage::~LanLibraryPage()
{
    disconnect(m_observation);
    delete ui;
}

QString LanLibraryPage::activeServerId() const
{
    return m_model.activeServer();
}

void LanLibraryPage::setRegistrationAvailable(bool available)
{
    m_registrationAvailable = available;
    renderActiveServer();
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
    emit accountServerChanged();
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
    const QString viewKey=m_model.activeServer()+QLatin1Char('\n')+ui->searchEdit->text();
    const bool sameView=ui->trackTable->property("libraryViewKey").toString()==viewKey;
    ui->trackTable->setProperty("libraryViewKey",viewKey);
    const auto* selected=ui->trackTable->item(ui->trackTable->currentRow(),0);
    const QString selectedId=selected ? selected->data(Qt::UserRole).toString() : QString();
    const int scrollPosition=ui->trackTable->verticalScrollBar()->value();
    ui->trackTable->setUpdatesEnabled(false);
    const QList<LanLibraryTrack> tracks = m_model.visibleTracks();
    ui->trackTable->setColumnHidden(7, std::none_of(tracks.cbegin(), tracks.cend(),
        [this](const auto& track) { return m_mvAssets.contains(track.media.mediaId); }));
    ui->trackTable->setRowCount(0);
    for (int row = 0; row < tracks.size(); ++row)
    {
        const LanLibraryTrack track = tracks.at(row);
        ui->trackTable->insertRow(row);
        ui->trackTable->setRowHeight(row, 48);
        ui->trackTable->setItem(row, 0,
            new QTableWidgetItem(track.media.title));
        ui->trackTable->item(row,0)->setToolTip(tr("%1\n歌手：%2\n专辑：%3")
            .arg(track.media.title,track.media.artist,track.media.album));
        ui->trackTable->item(row,0)->setData(Qt::UserRole,track.media.mediaId);
        if (track.media.mediaId==selectedId) ui->trackTable->selectRow(row);
        ui->trackTable->setItem(row, 1,
            new QTableWidgetItem(track.media.artist));
        ui->trackTable->setItem(row, 2,
            new QTableWidgetItem(track.media.album));
        ui->trackTable->setItem(row, 3,
            new QTableWidgetItem(track.available
                ? tr("在线")
                : tr("离线缓存可用时可播放")));

        auto* favorite = new ThemedIconButton(ui->trackTable);
        favorite->setIconStem(track.favorite
            ? QStringLiteral("like_2")
            : QStringLiteral("like_3"));
        favorite->setToolTip(track.favorite
            ? tr("取消收藏")
            : tr("收藏"));
        favorite->setProperty("iconOnlyAction", true);
        connect(favorite, &QPushButton::clicked,
                this, [this, track]() {
            if (!acceptsCommands()) return;
            m_model.setFavorite(track.media.mediaId,
                                !track.favorite);
            emit favoriteRequested(track.media,
                                   !track.favorite);
            rebuildTracks();
        });
        ui->trackTable->setCellWidget(row, 4, favorite);

        auto* download = new ThemedIconButton(ui->trackTable);
        download->setIconStem(QStringLiteral("download"));
        download->setToolTip(tr("下载到本地"));
        download->setProperty("iconOnlyAction", true);
        connect(download, &QPushButton::clicked,
                this, [this, track]() {
            if (!acceptsCommands()) return;
            emit downloadRequested(track.media);
        });
        ui->trackTable->setCellWidget(row, 5, download);

        auto* play = new ThemedIconButton(ui->trackTable);
        play->setIconStem(QStringLiteral("play_2"));
        play->setToolTip(tr("播放"));
        play->setProperty("iconOnlyAction", true);
        connect(play, &QPushButton::clicked,
                this, [this, row]() {
            if (!acceptsCommands()) return;
            const QList<HostMediaTrack> tracks = visibleMedia();
            if (row >= 0 && row < tracks.size())
            {
                emit playRequested(tracks, row);
            }
        });
        ui->trackTable->setCellWidget(row, 6, play);
        if (m_mvAssets.contains(track.media.mediaId)) {
            auto* mv = new ThemedIconButton(ui->trackTable);
            mv->setObjectName(QStringLiteral("lanMvButton")); mv->setIconStem(QStringLiteral("mv"));
            mv->setToolTip(tr("播放 MV（本地优先）")); mv->setAccessibleName(tr("播放 MV"));
            connect(mv, &QPushButton::clicked, this, [this, track] {
                if (acceptsCommands()) emit mvRequested(track.media.mediaId);
            });
            ui->trackTable->setCellWidget(row, 7, mv);
        }
    }
    ui->trackTable->doItemsLayout();
    ui->trackTable->verticalScrollBar()->setValue(sameView ? scrollPosition : 0);
    ui->trackTable->setUpdatesEnabled(true);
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

void LanLibraryPage::setMvAssets(const QSet<QString>& assets) { if (m_mvAssets == assets) return; m_mvAssets = assets; rebuildTracks(); }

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
        m_accountPanel->hide();
        return;
    }

    ui->serverTitleLabel->setText(found->displayName);
    ui->statusLabel->setText(found->statusMessage.isEmpty()
        ? LanLibraryModel::stateText(found->state)
        : found->statusMessage);
    QStringList fingerprintGroups;
    for (qsizetype i = 0; i < found->fingerprint.size(); i += 8)
        fingerprintGroups.append(found->fingerprint.mid(i, 8));
    ui->fingerprintLabel->setText(found->fingerprint.isEmpty()
        ? QString()
        : tr("SHA-256：%1").arg(fingerprintGroups.join(' ')));
    ui->fingerprintLabel->setToolTip(found->fingerprint);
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
    m_accountPanel->setVisible(m_registrationAvailable
        && found->state == LanLibraryServerState::Online);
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
    emit accountServerChanged();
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

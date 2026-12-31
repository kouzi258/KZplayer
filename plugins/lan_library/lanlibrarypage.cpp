#include "widgets/pageinsets.h"
#include "lanlibrarypage.h"
#include "interface/LanServerAddress.h"
#include "widgets/pagetransitioncontroller.h"
#include <QResizeEvent>
#include "widgets/remotecatalog.h"
#include "widgets/catalogscene.h"
#include <QPainter>

#include "ui_lanlibrarypage.h"

#include <QHeaderView>
#include <QIcon>
#include <QListWidgetItem>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QSignalBlocker>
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
    m_scene = new CatalogScene(CatalogScene::Kind::Network, ui->lanPageHeader);
    ui->lanPageHeader->setProperty("pageHeader",false);
    ui->headerLayout->setContentsMargins(22, 8, 22, 8);
    ui->titleLayout->setSpacing(5);
    ui->titleLayout->setAlignment(Qt::AlignVCenter);
    ui->pageSubtitleLabel->setText(tr("发现服务器，畅听共享曲库"));
    ui->pageSubtitleLabel->setTextFormat(Qt::PlainText);
    ui->manualAddressEdit->setMinimumWidth(160);
    ui->manualAddressEdit->setAccessibleName(tr("服务器地址"));
    ui->manualAddressEdit->setPlaceholderText(tr("输入服务器地址，例如 https://192.168.1.20:9001"));
    ui->lanConnectionBar->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    ui->connectionLayout->setStretch(1,1);
    ui->addressLabel->hide();
    ui->discoverButton->setText(tr("发现服务器"));
    ui->serverLayout->setContentsMargins(12,14,12,12);
    ui->serverList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ui->serverList->setTextElideMode(Qt::ElideRight);
    ui->serverList->setSpacing(2);
    ui->serverList->setIconSize(QSize(12,12));
    ui->libraryLayout->setContentsMargins(10,0,0,0);
    ui->libraryLayout->setSpacing(10);
    ui->libraryLayout->setStretchFactor(ui->libraryStack,1);
    ui->serverTitleLabel->setTextFormat(Qt::PlainText);
    ui->statusLabel->setTextFormat(Qt::PlainText);
    ui->fingerprintLabel->setTextFormat(Qt::PlainText);
    ui->fingerprintLabel->setTextInteractionFlags(Qt::TextSelectableByMouse|Qt::TextSelectableByKeyboard);
    m_certificate = new QPushButton(tr("查看证书指纹"),ui->lanStatusPanel);
    m_certificate->setObjectName(QStringLiteral("serverCertificateButton"));
    m_certificate->setProperty("quietAction",true);
    m_certificate->setCheckable(true);
    connect(m_certificate, &QPushButton::toggled, this, [this](bool expanded) {
        m_certificate->setText(expanded ? tr("收起证书指纹") : tr("查看证书指纹"));
        ui->fingerprintLabel->setVisible(expanded);
    });
    ui->statusLayout->removeWidget(ui->serverTitleLabel);
    ui->statusLayout->removeWidget(ui->statusLabel);
    auto* state = new QHBoxLayout;
    state->setSpacing(10);
    state->addWidget(ui->serverTitleLabel);
    state->addWidget(ui->statusLabel,1);
    state->addWidget(m_certificate);
    ui->statusLayout->insertLayout(0,state);
    ui->statusLayout->setContentsMargins(14,8,12,8);
    ui->statusLayout->setSpacing(10);
    ui->lanStatusPanel->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Maximum);
    ui->libraryLayout->addStretch(0);
    ui->searchEdit->setMinimumWidth(180);
    ui->searchEdit->setAccessibleName(tr("搜索共享曲库"));
    m_catalog = new RemoteCatalog(ui->trackTable,RemoteCatalog::Source::Server);
    m_catalog->onAction = [this](RemoteCatalog::Action action,int row) {
        if (!acceptsCommands()) return;
        const auto media = m_catalog->songs().at(row);
        switch (action) {
        case RemoteCatalog::Action::Favorite: {
            const bool liked=!m_catalog->liked(row);
            m_model.setFavorite(media.mediaId,liked);
            rebuildTracks();
            emit favoriteRequested(media,liked);
            break;
        }
        case RemoteCatalog::Action::Play: {
            const auto queue=visibleMedia();
            emit playRequested(queue,row);
            break;
        }
        case RemoteCatalog::Action::Download: emit downloadRequested(media); break;
        case RemoteCatalog::Action::Video: emit mvRequested(media.mediaId); break;
        default: break;
        }
    };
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
    m_tools = new QBoxLayout(QBoxLayout::LeftToRight,ui->lanToolBar);
    m_tools->setContentsMargins(0, 0, 0, 0);
    m_tools->setSpacing(8);
    m_tools->addWidget(ui->searchEdit,1);
    m_tools->addWidget(actionRow);
    ui->lanToolBar->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    ui->trackActions->setStretch(1,1);
    ui->pairingPanel->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    ui->pairingLayout->removeWidget(ui->pairingLabel);
    auto* pairingFields = new QWidget(ui->pairingPanel);
    pairingFields->setLayout(ui->pairingLayout);
    ui->pairingLayout->setContentsMargins(0, 0, 0, 0);
    auto* pairingRows = new QVBoxLayout;
    pairingRows->setContentsMargins(16, 14, 16, 14);
    pairingRows->setSpacing(8);
    pairingRows->addWidget(ui->pairingLabel);
    pairingRows->addWidget(pairingFields);
    ui->pairingPanel->setLayout(pairingRows);
    ui->pairingLabel->setWordWrap(true);
    ui->pairingLabel->setText(tr("核对指纹后，输入服务器显示的 6 位配对码"));
    ui->pairingLabel->setProperty("textRole",QStringLiteral("sectionTitle"));
    ui->pairingLabel->setBuddy(ui->pairingCodeEdit);
    ui->pairingCodeEdit->setAlignment(Qt::AlignCenter);
    ui->serverTitleLabel->setWordWrap(false);
    ui->serverTitleLabel->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
    m_accountPanel = new QFrame(ui->lanStatusPanel);
    m_accountPanel->setObjectName(QStringLiteral("lanAccountRegistrationPanel"));
    auto* accountLayout = new QHBoxLayout(m_accountPanel);
    accountLayout->setContentsMargins(0, 0, 0, 0);
    accountLayout->setSpacing(8);
    auto* accountHint = new QLabel(tr("登录后可同步收藏和歌单"), m_accountPanel);
    accountHint->setWordWrap(true);
    accountHint->setProperty("textRole", QStringLiteral("secondary"));
    accountHint->setObjectName(QStringLiteral("lanAccountHint"));
    accountLayout->addWidget(accountHint,1);
    auto* accountActions = new QHBoxLayout;
    auto* registerButton = new QPushButton(tr("注册普通账户"), m_accountPanel);
    registerButton->setObjectName(QStringLiteral("lanRegisterButton"));
    registerButton->setProperty("primary", true);
    auto* loginButton = new QPushButton(tr("已有账户，去登录"), m_accountPanel);
    loginButton->setObjectName(QStringLiteral("lanAccountLoginButton"));
    accountActions->addWidget(registerButton);
    accountActions->addWidget(loginButton);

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
    ui->qualityCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    ui->qualityCombo->setMinimumContentsLength(5);
    ui->qualityCombo->setMinimumWidth(95);
    ui->qualityCombo->setAccessibleName(tr("音质"));
    ui->qualityCombo->insertItem(0, tr("自动音质"));
    ui->playAllButton->setMinimumWidth(80);
    ui->libraryStack->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Ignored);
    ui->libraryStack->setMinimumHeight(118);
    ui->qualityCombo->setItemData(0, QStringLiteral("auto"));
    ui->qualityCombo->setItemData(1, QStringLiteral("original"));
    ui->qualityCombo->setItemData(2, QStringLiteral("high"));
    ui->qualityCombo->setItemData(3, QStringLiteral("data-saver"));
    ui->qualityCombo->setToolTip(tr("自动模式优先保证流畅，弱网时降低码率；下载仍保留原文件。"));

    ui->pairingCodeEdit->setValidator(
        new QRegularExpressionValidator(
            QRegularExpression(QStringLiteral("[0-9]{0,6}")),
            ui->pairingCodeEdit));
    connect(ui->pairingCodeEdit,&QLineEdit::textChanged,this,&LanLibraryPage::updatePairButton);
    connect(ui->fingerprintCheck,&QCheckBox::toggled,this,&LanLibraryPage::updatePairButton);
    connect(ui->pairingCodeEdit,&QLineEdit::returnPressed,ui->pairButton,&QPushButton::click);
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
        const QUrl url = normalizedLanServerAddress(address);
        if (url.isEmpty())
        {
            ui->pageSubtitleLabel->setText(tr("请填写主机名或 HTTPS 地址，不含路径、账号或查询参数"));
            ui->manualAddressEdit->setFocus();
            ui->manualAddressEdit->selectAll();
            return;
        }
        m_service->addManualAddress(address);
        ui->manualAddressEdit->clear();
        for (const auto& server : m_model.serverRows())
        {
            if (!server.addresses.isEmpty()
                && matchesLanServerAddress(QUrl(server.addresses.first()), url))
            {
                m_service->setActiveServer(server.serverId);
                break;
            }
        }
        renderActiveServer();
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
    m_tools->setDirection(width()<715 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    ui->qualityLabel->setVisible(width()>=945 || width()<715);
    ui->qualityCombo->setItemText(0,width()<930 ? tr("自动") : tr("自动（流畅优先）"));
    ui->qualityCombo->setMinimumWidth(width()<930 ? 95 : 156);
    ui->qualityCombo->setMaximumWidth(width()<930 ? 120 : 180);
    m_accountPanel->findChild<QLabel*>("lanAccountHint")->setVisible(width()>=835);
    ui->serverTitleLabel->setMaximumWidth(qMax(142,(width()-rail)/2-32));
    const auto title=ui->serverTitleLabel->property("fullTitle").toString();
    if (!title.isEmpty())
        ui->serverTitleLabel->setText(ui->serverTitleLabel->fontMetrics().elidedText(
            title,Qt::ElideRight,ui->serverTitleLabel->maximumWidth()));
    ui->serverPanel->setMaximumWidth(rail);
    if (rail != m_railTarget) {
        m_railTarget = rail;
        QTimer::singleShot(0,this,[this,rail] {
            ui->contentSplitter->setSizes({rail,qMax(200,ui->contentSplitter->width()-rail)});
        });
    }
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
    m_model.setSnapshot(snapshot);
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
    ui->syncButton->setText(snapshot.syncing ? tr("同步中…") : tr("同步"));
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
    const QSignalBlocker blocker(ui->serverList);
    const int scroll = ui->serverList->verticalScrollBar()->value();
    while (ui->serverList->count() > servers.size())
        delete ui->serverList->takeItem(ui->serverList->count()-1);
    int selectedRow = -1;
    for (int row = 0; row < servers.size(); ++row)
    {
        const LanLibraryServer& server = servers.at(row);
        auto* item = ui->serverList->item(row);
        if (!item) item = new QListWidgetItem(ui->serverList);
        item->setText(QStringLiteral("%1\n%2 · %3 首")
                .arg(server.displayName, LanLibraryModel::stateText(server.state))
                .arg(server.trackCount));
        const QColor status=server.state==LanLibraryServerState::Online ? QColor("#32a384")
            : server.state==LanLibraryServerState::Offline ? QColor("#96979a") : QColor("#d69248");
        QPixmap indicator(36,36);
        indicator.setDevicePixelRatio(3);
        indicator.fill(Qt::transparent);
        QPainter dot(&indicator);
        dot.setRenderHint(QPainter::Antialiasing);
        dot.setPen(Qt::NoPen);
        dot.setBrush(QColor(status.red(),status.green(),status.blue(),45));
        dot.drawEllipse(QRectF(0,0,12,12));
        dot.setBrush(status);
        dot.drawEllipse(QRectF(2.5,2.5,7,7));
        dot.end();
        item->setIcon(QIcon(indicator));
        item->setData(Qt::UserRole, server.serverId);
        item->setToolTip(server.addresses.join(QLatin1Char('\n')));
        if (server.serverId == active)
        {
            selectedRow = row;
        }
    }
    if (ui->serverList->currentRow()!=selectedRow) ui->serverList->setCurrentRow(selectedRow);
    else ui->serverList->verticalScrollBar()->setValue(scroll);
    ui->connectButton->setVisible(!servers.isEmpty());
    ui->forgetButton->setVisible(!servers.isEmpty());
}

void LanLibraryPage::rebuildTracks()
{
    const QString viewKey=m_model.activeServer()+QLatin1Char('\n')+ui->searchEdit->text();
    const bool sameView=ui->trackTable->property("libraryViewKey").toString()==viewKey;
    ui->trackTable->setProperty("libraryViewKey",viewKey);
    const auto tracks=m_model.visibleTracks();
    QList<HostMediaTrack> queue;
    QSet<QString> likes,offline;
    queue.reserve(tracks.size());
    for (const auto& track:tracks) {
        queue.append(track.media);
        if (track.favorite) likes.insert(track.media.mediaId);
        if (!track.available) offline.insert(track.media.mediaId);
    }
    m_catalog->setSongs(queue,!sameView);
    m_catalog->setFavorites(likes);
    m_catalog->setOffline(offline);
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
    else if (!m_model.searchText().isEmpty())
    {
        ui->lanEmptyState->setText(tr("没有匹配的歌曲"));
        ui->lanEmptyStateHint->setText(tr("试试其他歌名、歌手或专辑"));
    }
    else
    {
        ui->lanEmptyState->setText(tr("这台服务器还没有歌曲"));
        ui->lanEmptyStateHint->setText(
            tr("同步目录后，新内容会自动出现在这里"));
    }
}

void LanLibraryPage::setMvAssets(const QSet<QString>& assets)
{
    m_catalog->setVideos(assets);
}

void LanLibraryPage::updatePairButton()
{
    ui->pairButton->setEnabled(!m_pairingServer.isEmpty() && !m_pairingFingerprint.isEmpty()
        && ui->fingerprintCheck->isChecked() && ui->pairingCodeEdit->text().size()==6
        && ui->pairingCodeEdit->hasAcceptableInput() && m_model.snapshot().enabled);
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
    const bool pairing = found!=servers.cend() && (found->state==LanLibraryServerState::PairingRequired
        || found->state==LanLibraryServerState::PairingCodeRejected);
    const auto server = pairing ? active : QString();
    const auto fingerprint = pairing ? found->fingerprint : QString();
    if (m_pairingServer!=server || m_pairingFingerprint!=fingerprint) {
        m_pairingServer=server;
        m_pairingFingerprint=fingerprint;
        ui->pairingCodeEdit->clear();
        ui->fingerprintCheck->setChecked(false);
    }
    updatePairButton();
    const bool selected = found!=servers.cend();
    const bool online = selected && found->state==LanLibraryServerState::Online;
    const bool connecting = selected && found->state==LanLibraryServerState::Connecting;
    const auto snapshot=m_model.snapshot();
    ui->syncButton->setEnabled(snapshot.enabled && online && !snapshot.syncing);
    m_scene->setConnected(online);
    m_scene->setBusy(snapshot.syncing || connecting);
    ui->pageSubtitleLabel->setText(snapshot.syncing ? tr("正在同步共享曲库…")
        : connecting ? tr("正在连接服务器…")
        : online ? tr("已连接  ·  共享曲库中有 %1 首歌曲").arg(found->trackCount)
        : pairing ? tr("配对后即可播放和下载共享音乐")
        : tr("发现服务器，畅听共享曲库"));
    ui->lanStatusPanel->setVisible(selected || !snapshot.enabled);
    ui->pairingPanel->setVisible(pairing);
    ui->lanToolBar->setVisible(selected && !pairing);
    ui->libraryStack->setVisible(!pairing);
    ui->libraryLayout->setStretch(ui->libraryLayout->count()-1,pairing ? 1 : 0);
    if (m_certificate->property("server").toString()!=active) {
        m_certificate->setProperty("server",active);
        m_certificate->setChecked(false);
    }
    const bool forceFingerprint=pairing || (selected && found->state==LanLibraryServerState::CertificateMismatch);
    const bool hasFingerprint=selected && !found->fingerprint.isEmpty();
    m_certificate->setVisible(!forceFingerprint && hasFingerprint);
    ui->fingerprintLabel->setVisible(hasFingerprint && (forceFingerprint || m_certificate->isChecked()));
    if (found == servers.cend())
    {
        ui->serverTitleLabel->setProperty("fullTitle",QString());
        ui->serverTitleLabel->setText(snapshot.enabled ? tr("选择一台服务器") : tr("服务不可用"));
        ui->statusLabel->setText(tr("正在查找局域网中的 QtMusic 服务"));
        ui->fingerprintLabel->clear();
        ui->pairingPanel->setVisible(false);
        ui->connectButton->setEnabled(false);
        ui->forgetButton->setEnabled(false);
        m_accountPanel->hide();
        return;
    }

    ui->serverTitleLabel->setProperty("fullTitle",found->displayName);
    ui->serverTitleLabel->setText(ui->serverTitleLabel->fontMetrics().elidedText(found->displayName,Qt::ElideRight,ui->serverTitleLabel->maximumWidth()));
    ui->serverTitleLabel->setToolTip(found->displayName + QStringLiteral("\n") + found->addresses.join(QLatin1Char('\n')));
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
    return m_catalog->songs();
}

bool LanLibraryPage::acceptsCommands() const
{
    return m_acceptingRequests && m_service && m_service->acceptingRequests();
}

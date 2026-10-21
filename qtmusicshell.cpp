#include "qtmusicshell.h"

#include "ui_qtmusic.h"

#include <QtGlobal>

QtMusicShell::QtMusicShell(QObject* parent)
    : QObject(parent)
    , m_generatedUi(std::make_unique<Ui::QtMusic>())
{
}

QtMusicShell::~QtMusicShell() = default;

void QtMusicShell::setupUi(QWidget* host)
{
    Q_ASSERT(host);
    m_host = host;
    m_generatedUi->setupUi(host);

    like = m_generatedUi->like;
    likePage = m_generatedUi->likePage;
    lineEdit = m_generatedUi->lineEdit;
    mailbox = m_generatedUi->mailbox;
    accountButton = new QPushButton(tr("登录 / 注册"), host);
    accountButton->setObjectName(QStringLiteral("accountEntryButton"));
    accountButton->setMinimumHeight(36);
    accountButton->setMaximumWidth(150);
    accountButton->setCursor(Qt::PointingHandCursor);
    m_generatedUi->headerLayout->insertWidget(
        m_generatedUi->headerLayout->indexOf(mailbox), accountButton);
    local = m_generatedUi->local;
    localPage = m_generatedUi->localPage;
    lrcWord = m_generatedUi->lrcWord;
    myMusicPluginHost = m_generatedUi->myMusicPluginHost;
    myMusicPluginLayout = m_generatedUi->myMusicPluginLayout;
    onlineMusicPluginHost =
        m_generatedUi->onlineMusicPluginHost;
    onlineMusicPluginLayout =
        m_generatedUi->onlineMusicPluginLayout;
    max = m_generatedUi->max;
    music = m_generatedUi->music;
    musicCover = m_generatedUi->musicCover;
    musicName = m_generatedUi->musicName;
    musicSinger = m_generatedUi->musicSinger;
    play = m_generatedUi->play;
    pluginSettings = m_generatedUi->pluginSettings;
    playMode = m_generatedUi->playMode;
    playDown = m_generatedUi->playDown;
    playUp = m_generatedUi->playUp;
    progressBar = m_generatedUi->progressBar;
    radio = m_generatedUi->radio;
    radioPage = m_generatedUi->radioPage;
    rec = m_generatedUi->rec;
    recPage = m_generatedUi->recPage;
    recent = m_generatedUi->recent;
    recentPage = m_generatedUi->recentPage;
    recMusicBox = m_generatedUi->recMusicBox;
    settingBox = m_generatedUi->settingBox;
    skin = m_generatedUi->skin;
    stackedWidget = m_generatedUi->stackedWidget;
    supplyMuscBox = m_generatedUi->supplyMuscBox;
    currentTime = m_generatedUi->currentTime;
    totalTime = m_generatedUi->totalTime;
    volume = m_generatedUi->volume;

    pluginSettings->setIconStem(QStringLiteral("settings"));
    mailbox->setIconStem(QStringLiteral("Email"));
    mailbox->setProperty("chromeIconButton", true);
    mailboxUnreadBadge = new QLabel(mailbox);
    mailboxUnreadBadge->setObjectName(QStringLiteral("mailboxUnreadBadge"));
    mailboxUnreadBadge->setAttribute(Qt::WA_TransparentForMouseEvents);
    mailboxUnreadBadge->setFixedSize(10, 10);
    mailboxUnreadBadge->move(mailbox->width() - 10, 1);
    mailboxUnreadBadge->hide();
    skin->setIconStem(QStringLiteral("skin"));
    m_generatedUi->addLocal->setIconStem(QStringLiteral("add"));
    playMode->setIconStem(QStringLiteral("shuffle_2"));
    playUp->setIconStem(QStringLiteral("up"));
    play->setIconStem(QStringLiteral("play_2"));
    play->setProperty("primaryTransport", true);
    playDown->setIconStem(QStringLiteral("down"));
    volume->setIconStem(QStringLiteral("volumn"));
    m_generatedUi->lrcWord->setProperty("chromeIconButton", true);
}

QWidget* QtMusicShell::rootWidget() const
{
    return m_host;
}

void QtMusicShell::setUnreadInboxCount(int count)
{
    m_unreadInboxCount = qMax(0, count);
    if (!mailbox || !mailboxUnreadBadge) return;
    mailboxUnreadBadge->setVisible(m_unreadInboxCount > 0);
    mailbox->setToolTip(m_unreadInboxCount > 0
        ? tr("站内信（%1 封未读）").arg(m_unreadInboxCount)
        : tr("站内信"));
    mailboxUnreadBadge->raise();
}

int QtMusicShell::unreadInboxCount() const
{
    return m_unreadInboxCount;
}

void QtMusicShell::setAccountSnapshot(const AccountSessionSnapshot& account)
{
    if (!accountButton) return;
    const bool hasAccount = account.state == AccountSessionState::SignedIn
        || account.state == AccountSessionState::Refreshing
        || (account.state == AccountSessionState::Failed && !account.userId.isEmpty());
    const QString name = account.displayName.isEmpty() ? account.userId : account.displayName;
    accountButton->setText(hasAccount
        ? accountButton->fontMetrics().elidedText(name.isEmpty() ? tr("我的账户") : name, Qt::ElideRight, 120)
        : account.state == AccountSessionState::Authenticating ? tr("正在登录…") : tr("登录 / 注册"));
    accountButton->setToolTip(hasAccount ? tr("我的账户：%1\n服务器：%2").arg(name, account.serverId)
        : tr("登录或注册普通账户，同步收藏、歌单和站内信；注册前请先绑定服务器"));
}

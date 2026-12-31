#include "qtmusicshell.h"
#include "widgets/navigationindicator.h"

#include "ui_qtmusic.h"

#include <QtGlobal>
#include <QAction>
#include <QFrame>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QShortcut>
#include <QStyle>
#include "widgets/elidedlabel.h"
#include "widgets/pagetransitioncontroller.h"

namespace {
// A record marks the player in the sidebar and stands in for missing album art.
class RecordLabel final : public QLabel
{
public:
    using QLabel::QLabel;
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QPixmap art = pixmap();
        if (!art.isNull()) {
            QPainterPath shape;
            shape.addRoundedRect(QRectF(rect()), 9, 9);
            painter.setClipPath(shape);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            const int edge = qMin(art.width(), art.height());
            painter.drawPixmap(rect(), art, QRect((art.width() - edge) / 2,
                                                    (art.height() - edge) / 2, edge, edge));
            return;
        }
        const qreal radius = qMin(width(), height()) * 0.44;
        const QPointF center = QRectF(rect()).center();
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().brush(QPalette::WindowText));
        painter.drawEllipse(center, radius, radius);
        QColor groove = palette().color(QPalette::Window);
        groove.setAlpha(75);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(groove, 0.8));
        for (qreal fraction : {0.64, 0.79, 0.92})
            painter.drawEllipse(center, radius * fraction, radius * fraction);
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().brush(QPalette::Highlight));
        painter.drawEllipse(center, radius * 0.44, radius * 0.44);
        painter.setBrush(palette().brush(QPalette::Window));
        painter.drawEllipse(center, radius * 0.09, radius * 0.09);
    }
};

class SearchGlyph final : public QWidget
{
public:
    explicit SearchGlyph(QLineEdit* edit) : QWidget(edit) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(12, 9, 20, 20);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(palette().color(QPalette::PlaceholderText), 1.6,
                            Qt::SolidLine, Qt::RoundCap));
        painter.drawEllipse(QPointF(8.5, 8.5), 5.8, 5.8);
        painter.drawLine(QPointF(13, 13), QPointF(17, 17));
    }
};
}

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

    // Keep navigation reachable when more plugins are installed or font scaling
    // leaves less vertical room. Only the rail scrolls; the player stays fixed.
    auto* railLayout = m_generatedUi->navigationLayout;
    auto* navigationContent = new QWidget;
    navigationContent->setObjectName(QStringLiteral("navigationContent"));
    auto* navigationLayout = new QVBoxLayout(navigationContent);
    navigationLayout->setContentsMargins(10, 0, 10, 8);
    navigationLayout->setSpacing(2);
    railLayout->removeWidget(m_generatedUi->settingBox);
    while (auto* item = railLayout->takeAt(0)) {
        if (item->widget()) item->widget()->setParent(navigationContent);
        navigationLayout->addItem(item);
    }
    railLayout->setContentsMargins(0, 0, 0, 0);
    auto* navigationScroll = new QScrollArea(m_generatedUi->navigationRail);
    navigationScroll->setObjectName(QStringLiteral("navigationScroll"));
    navigationScroll->setFrameShape(QFrame::NoFrame);
    navigationScroll->setWidgetResizable(true);
    navigationScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    navigationScroll->setWidget(navigationContent);
    new NavigationIndicator(navigationContent);
    railLayout->addWidget(navigationScroll);
    railLayout->addWidget(m_generatedUi->settingBox);
    m_generatedUi->settingLayout->setContentsMargins(16, 10, 16, 14);
    m_generatedUi->settingLayout->setSpacing(8);
    m_generatedUi->addLocal->setText(tr("导入音乐"));
    m_generatedUi->addLocal->setCursor(Qt::PointingHandCursor);

    // Keep the sidebar as one continuous surface, with the search and window
    // controls over the content. The player remains anchored across the bottom.
    m_generatedUi->rootLayout->removeWidget(m_generatedUi->headerBar);
    m_generatedUi->contentLayout->insertWidget(0, m_generatedUi->headerBar);
    m_generatedUi->headerLayout->removeWidget(m_generatedUi->logo);
    auto* brand = new QWidget(m_generatedUi->navigationRail);
    auto* brandLayout = new QHBoxLayout(brand);
    brandLayout->setContentsMargins(22, 15, 12, 15);
    brandLayout->setSpacing(8);
    auto* mark = new RecordLabel(brand);
    mark->setFixedSize(33, 33);
    brandLayout->addWidget(mark);
    brandLayout->addWidget(m_generatedUi->logo);
    brandLayout->addStretch();
    railLayout->insertWidget(0, brand);

    m_generatedUi->logo->setPixmap(QPixmap());
    m_generatedUi->logo->setText(QStringLiteral("Kzplayer"));
    m_generatedUi->logo->setAccessibleName(tr("Kzplayer 音乐播放器"));
    m_generatedUi->logo->setFixedSize(116, 40);
    m_generatedUi->logo->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    m_generatedUi->navigationRail->setFixedWidth(216);
    m_generatedUi->headerLayout->setContentsMargins(32, 12, 16, 10);
    m_generatedUi->headerLayout->setSpacing(6);
    m_generatedUi->playbackLayout->setContentsMargins(26, 9, 26, 11);
    m_generatedUi->transportLayout->setSpacing(14);
    m_generatedUi->trackInfoLayout->setStretch(1, 1);
    m_generatedUi->trackTextLayout->setSpacing(3);
    m_generatedUi->trackTextLayout->setAlignment(Qt::AlignVCenter);

    like = m_generatedUi->like;
    likePage = m_generatedUi->likePage;
    lineEdit = m_generatedUi->lineEdit;
    lineEdit->setMinimumWidth(200);
    lineEdit->setMaximumWidth(390);
    lineEdit->setTextMargins(26, 0, 0, 0);
    new SearchGlyph(lineEdit);
    lineEdit->setPlaceholderText(tr("搜索歌曲、歌手或专辑"));
    lineEdit->setAccessibleName(tr("搜索在线音乐"));
    lineEdit->setToolTip(tr("搜索在线音乐 · Ctrl+K"));
    auto* searchShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+K")), host);
    connect(searchShortcut, &QShortcut::activated, lineEdit, [this]() {
        if (lineEdit->isVisible()) { lineEdit->setFocus(); lineEdit->selectAll(); }
    });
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
    auto* oldCover = m_generatedUi->musicCover;
    musicCover = new RecordLabel(oldCover->parentWidget());
    musicCover->setObjectName(oldCover->objectName());
    musicCover->setFixedSize(oldCover->minimumSize());
    musicCover->setAccessibleName(tr("正在播放的唱片封面"));
    delete oldCover->parentWidget()->layout()->replaceWidget(oldCover, musicCover);
    delete oldCover;
    m_generatedUi->musicCover = musicCover;
    const auto replaceTrackLabel = [](QLabel* original) {
        auto* label = new ElidedLabel(original->parentWidget());
        label->setObjectName(original->objectName());
        label->setText(original->text());
        label->setProperty("textRole", original->property("textRole"));
        label->setMinimumWidth(140);
        label->setMaximumWidth(300);
        auto* item = original->parentWidget()->layout()->replaceWidget(original, label, Qt::FindChildrenRecursively);
        delete item;
        delete original;
        return label;
    };
    musicName = replaceTrackLabel(m_generatedUi->musicName);
    musicSinger = replaceTrackLabel(m_generatedUi->musicSinger);
    musicName->setFixedHeight(24);
    musicSinger->setFixedHeight(21);
    m_generatedUi->musicName = musicName;
    m_generatedUi->musicSinger = musicSinger;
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
    PageTransitionController::install(stackedWidget);
    supplyMuscBox = m_generatedUi->supplyMuscBox;
    currentTime = m_generatedUi->currentTime;
    totalTime = m_generatedUi->totalTime;
    volume = m_generatedUi->volume;

    pluginSettings->setIconStem(QStringLiteral("settings"));
    for (auto* entry : {pluginSettings, mailbox, skin}) entry->enableHomeMotion();
    pluginSettings->setToolTip(tr("设置 · Ctrl+,"));
    pluginSettings->setAccessibleName(tr("软件设置"));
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
    play->setFixedSize(50, 50);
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

#include "immersiveplaybackpage.h"

#include "ambientbackgroundwidget.h"
#include "audiohorizonwidget.h"
#include "musicslider.h"
#include "themediconbutton.h"
#include "vinylrecordwidget.h"
#include "widgets/elidedlabel.h"

#include <QAbstractItemView>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QShortcut>
#include <QShowEvent>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QStyle>
#include "widgets/pagetransitioncontroller.h"
#include <QVBoxLayout>
#include <QWindow>

namespace
{
class PlayerAction final : public QPushButton
{
public:
    PlayerAction(QString text, QWidget* parent, bool back)
        : QPushButton(std::move(text),parent), m_back(back)
    {
        setCursor(Qt::PointingHandCursor);
        setFixedSize(back?121:134,38);
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor accent=palette().color(QPalette::Highlight);
        QColor text=palette().color(QPalette::WindowText);
        QColor line=text;
        line.setAlpha(underMouse()?88:36);
        QColor paper=palette().color(QPalette::Base);
        paper.setAlpha(underMouse()?226:136);
        if (hasFocus() || isDown()) line=accent;
        p.setPen(QPen(line,hasFocus()?1.7:1.));
        p.setBrush(paper);
        p.drawRoundedRect(QRectF(rect()).adjusted(1,1,-1,-1),18,18);
        if (underMouse() || isChecked()) text=accent;
        p.setPen(QPen(text,1.9,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        if (m_back)
            p.drawPolyline(QPolygonF{{16,17},{22,23},{28,17}});
        else {
            for (int j=-2; j<=2; ++j) {
                constexpr int heights[]={3,7,4,8,3};
                const int h=heights[j+2];
                p.drawLine(23+j*4,19-h,23+j*4,19+h);
            }
        }
        QFont f=font();
        f.setPixelSize(14);
        p.setFont(f);
        p.drawText(rect().adjusted(38,0,-12,0),Qt::AlignCenter,QPushButton::text());
    }
private:
    bool m_back;
};

class VolumeButton final : public QPushButton
{
public:
    VolumeButton(QSlider* slider, QWidget* parent) : QPushButton(parent), m_slider(slider)
    {
        setFixedSize(36,36);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(tr("静音或恢复音量"));
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto color=palette().color(underMouse()||hasFocus()?QPalette::Highlight:QPalette::WindowText);
        if (isDown() || underMouse() || hasFocus()) {
            QColor wash=color;
            wash.setAlpha(23);
            p.setPen(Qt::NoPen);
            p.setBrush(wash);
            p.drawEllipse(1,1,34,34);
        }
        p.setPen(QPen(color,1.75,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(QPolygonF{{7,15},{11,15},{16,10.5},{16,25.5},{11,21},{7,21}});
        if (m_slider->value()==0) {
            p.drawLine(21,15,27,21);
            p.drawLine(21,21,27,15);
        } else {
            p.drawArc(QRectF(12,12,12,12),-43*16,86*16);
            if (m_slider->value()>42) p.drawArc(QRectF(7.5,7.5,21,21),-43*16,86*16);
        }
    }
private:
    QSlider* m_slider;
};

class QueueDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter,const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        QPainter& p=*painter;
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        const bool selected=index.row()==parent()->property("nowPlayingRow").toInt();
        const bool hovered=option.state & QStyle::State_MouseOver || option.state & QStyle::State_Selected;
        const QRect r=option.rect.adjusted(0,1,0,-1);
        const auto base=option.palette.color(QPalette::Text);
        const auto accent=option.palette.color(QPalette::Highlight);
        auto muted=base;
        muted.setAlpha(166);
        if (selected || hovered) {
            auto fill=accent;
            fill.setAlpha(selected?32:16);
            p.setBrush(fill);
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(r,11,11);
        }
        if (option.state & QStyle::State_HasFocus) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(accent,1,Qt::DashLine));
            p.drawRoundedRect(r.adjusted(1,1,-1,-1),11,11);
        }
        const int y=r.center().y();
        QFont font("Consolas");
        font.setPixelSize(12);
        p.setFont(font);
        p.setPen(muted);
        if (selected) {
            p.setPen(QPen(accent,2.5,Qt::SolidLine,Qt::RoundCap));
            for (int j=-1;j<=1;++j) {
                int h=j==0?7:3;
                p.drawLine(r.x()+19+j*5,y-h,r.x()+19+j*5,y+h);
            }
        } else p.drawText(r.adjusted(1,0,37-r.width(),0),Qt::AlignCenter,
                          QStringLiteral("%1").arg(index.row()+1,2,10,QChar('0')));
        const QString duration=index.data(Qt::UserRole+2).toString();
        p.setPen(muted);
        p.drawText(r.adjusted(0,0,-10,0),Qt::AlignRight|Qt::AlignVCenter,duration);
        const int span=qMax(0,r.width()-51-(duration.isEmpty()?0:46));
        font=option.font;
        font.setPixelSize(14);
        font.setWeight(selected?QFont::DemiBold:QFont::Normal);
        p.setFont(font);
        p.setPen(selected?accent:base);
        p.drawText(QRect(r.x()+37,y-20,span,21),Qt::AlignVCenter|Qt::AlignLeft,
            p.fontMetrics().elidedText(index.data().toString(),Qt::ElideRight,span));
        font.setPixelSize(12);
        font.setWeight(QFont::Normal);
        p.setFont(font);
        p.setPen(muted);
        p.drawText(QRect(r.x()+37,y+2,span,18),Qt::AlignLeft|Qt::AlignVCenter,
            p.fontMetrics().elidedText(index.data(Qt::UserRole+1).toString(),Qt::ElideRight,span));
        p.restore();
    }
};

QString playbackTimeText(qint64 milliseconds)
{
    const qint64 normalized = qMax<qint64>(0, milliseconds);
    return QStringLiteral("%1:%2")
        .arg(normalized / 60000, 2, 10, QChar('0'))
        .arg(normalized / 1000 % 60, 2, 10, QChar('0'));
}

ThemedIconButton* transportButton(QWidget* parent,
                                  const QString& iconStem,
                                  int extent,
                                  const QString& toolTip)
{
    auto* button = new ThemedIconButton(parent);
    button->setIconStem(iconStem);
    button->setIconSize(QSize(qMax(20, extent / 2),
                              qMax(20, extent / 2)));
    button->setFixedSize(extent, extent);
    button->setFlat(true);
    button->setToolTip(toolTip);
    button->setAccessibleName(toolTip);
    return button;
}
}

ImmersivePlaybackPage::ImmersivePlaybackPage(QWidget* parent)
    : ThemeAwareWidget(parent), m_background(new AmbientBackgroundWidget(this)), m_content(new QWidget(this)),
      m_rootLayout(new QVBoxLayout(m_content)), m_bodyLayout(new QHBoxLayout),
      m_lyricsColumn(new QWidget(m_content)), m_centerColumn(new QWidget(m_content)),
      m_queueColumn(new QFrame(m_content)), m_trackMeta(new QFrame(m_centerColumn)),
      m_transportBar(new QFrame(m_centerColumn)), m_playbackDock(new QFrame(m_centerColumn)),
      m_progressRow(new QWidget(m_playbackDock)), m_dockLayout(new QGridLayout(m_playbackDock)),
      m_lyricsView(new ImmersiveLyricsView(m_lyricsColumn)), m_vinyl(new VinylRecordWidget(m_content)),
      m_audioHorizon(new AudioHorizonWidget(m_content)),
      m_trackStateLabel(new QLabel(QStringLiteral("等待播放"), m_content)),
      m_titleLabel(new ElidedLabel(m_content)), m_artistLabel(new ElidedLabel(m_content)),
      m_errorLabel(new QLabel(m_content)), m_currentTimeLabel(new QLabel(QStringLiteral("00:00"), m_content)),
      m_durationLabel(new QLabel(QStringLiteral("00:00"), m_content)),
      m_compactLyricLabel(m_lyricsView->createCompactLabel(m_content)),
      m_queueCountLabel(new QLabel(m_queueColumn)), m_progressSlider(new MusicSlider(m_content)),
      m_modeButton(
          transportButton(m_content, QStringLiteral("shuffle_2"), 42, QStringLiteral("切换播放模式"))),
      m_previousButton(transportButton(m_content, QStringLiteral("up"), 50, QStringLiteral("上一首"))),
      m_playButton(transportButton(m_content, QStringLiteral("play_2"), 72, QStringLiteral("播放"))),
      m_nextButton(transportButton(m_content, QStringLiteral("down"), 50, QStringLiteral("下一首"))),
      m_queueButton(transportButton(m_content, QStringLiteral("playlist"), 42, tr("播放队列"))),
      m_closeButton(new PlayerAction(tr("返回曲库"), m_content, true)),
      m_lyricMode(new QPushButton(m_content)),
      m_visualizerButton(new PlayerAction(tr("音乐可视化"), m_content, false)),
      m_visualizationStack(new QStackedWidget(m_centerColumn)), m_queueList(new QListWidget(m_queueColumn)),
      m_volumeSlider(new QSlider(Qt::Horizontal, m_content))
{
    setObjectName(QStringLiteral("immersivePlaybackPage"));
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_StyledBackground, false);
    setAttribute(Qt::WA_NoMousePropagation);
    setMinimumSize(0, 0);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);

    m_background->setObjectName(QStringLiteral("immersiveBackground"));
    m_content->setObjectName(QStringLiteral("immersiveContent"));
    m_lyricsColumn->setObjectName(QStringLiteral("immersiveLyricsColumn"));
    m_centerColumn->setObjectName(QStringLiteral("immersiveCenterColumn"));
    m_queueColumn->setObjectName(QStringLiteral("immersiveQueuePanel"));
    m_queueColumn->setProperty("queuePanel", true);
    m_trackMeta->setObjectName(QStringLiteral("immersiveTrackMeta"));
    m_transportBar->setObjectName(QStringLiteral("immersiveTransportBar"));
    m_playbackDock->setObjectName(QStringLiteral("immersivePlaybackDock"));
    m_progressRow->setObjectName(QStringLiteral("immersiveProgressRow"));
    m_queueList->setObjectName(QStringLiteral("immersiveQueueList"));
    m_closeButton->setObjectName(QStringLiteral("immersiveBackButton"));
    m_titleLabel->setObjectName(QStringLiteral("immersiveTrackTitle"));
    m_titleLabel->setText(QStringLiteral("未在播放"));
    m_artistLabel->setText(QStringLiteral("从曲库选择一首音乐"));
    m_trackStateLabel->setObjectName(QStringLiteral("immersiveTrackState"));
    m_errorLabel->setObjectName(QStringLiteral("immersivePlaybackError"));
    m_compactLyricLabel->setObjectName(QStringLiteral("immersiveCompactLyric"));

    m_queueButton->setObjectName("immersiveQueueToggle");
    m_queueButton->setCheckable(true);
    m_queueButton->enableHomeMotion();
    connect(m_queueButton,&QPushButton::toggled,this,[this](bool show){
        m_queuePreference=show ? 1 : 0;
        updateResponsiveLayout();
        if (show) {
            if (auto* item=m_queueList->item(m_nowPlayingRow))
                m_queueList->scrollToItem(item,QAbstractItemView::PositionAtCenter);
            PageTransitionController::install(m_queueColumn)->reveal();
        } else if (m_lyricsColumn->isVisible()) {
            PageTransitionController::install(m_lyricsColumn)->reveal();
        }
    });
    m_volumeSlider->setObjectName("immersiveVolume");
    m_volumeSlider->setRange(0,100);
    m_volumeSlider->setValue(20);
    m_volumeSlider->setFixedWidth(104);
    m_volumeSlider->setAccessibleName(tr("音量"));
    m_volumeSlider->setCursor(Qt::PointingHandCursor);
    m_volumeButton=new VolumeButton(m_volumeSlider,m_content);
    auto* volumeIcon=m_volumeButton;
    volumeIcon->setObjectName("immersiveVolumeButton");
    volumeIcon->setToolTip(volumeIcon->accessibleName());
    connect(m_volumeSlider,&QSlider::valueChanged,volumeIcon,[volumeIcon]{volumeIcon->update();});
    connect(volumeIcon,&QPushButton::clicked,this,[this]{
        if (m_volumeSlider->value()>0) {
            m_savedVolume=m_volumeSlider->value();
            m_volumeSlider->setValue(0);
        } else m_volumeSlider->setValue(m_savedVolume);
    });
    auto* headerLayout = new QHBoxLayout;
    headerLayout->setContentsMargins(0,0,0,0);
    headerLayout->setSpacing(10);
    headerLayout->addWidget(m_closeButton);
    m_lyricMode->setObjectName(QStringLiteral("immersiveLyricMode"));
    m_lyricMode->setCheckable(true);
    m_lyricMode->setChecked(true);
    m_lyricMode->setCursor(Qt::PointingHandCursor);
    m_lyricMode->setAccessibleName(tr("逐字高亮"));
    m_lyricMode->setText(tr("逐字"));
    m_lyricMode->setToolTip(tr("切换为逐行显示"));
    m_lyricMode->hide();
    headerLayout->addWidget(m_lyricMode);
    connect(m_lyricMode, &QPushButton::toggled, this, [this](bool timed) {
        m_lyricMode->setText(timed ? tr("逐字") : tr("逐行"));
        m_lyricMode->setToolTip(timed ? tr("切换为逐行显示") : tr("开启逐字高亮"));
        updateLyricMode();
    });
    headerLayout->addWidget(m_trackStateLabel);
    headerLayout->addStretch(1);
    headerLayout->addWidget(volumeIcon);
    headerLayout->addWidget(m_volumeSlider);
    headerLayout->addSpacing(14);
    m_visualizerButton->setObjectName(QStringLiteral("immersiveVisualizerToggle"));
    m_visualizerButton->setCheckable(true);
    m_visualizerButton->setVisible(false);
    headerLayout->addWidget(m_visualizerButton);
    connect(m_visualizerButton, &QPushButton::toggled, this, [this](bool enabled) {
        if (enabled) emit visualizationRequested();
        else m_visualizationStack->setCurrentIndex(0);
        m_visualizerButton->setText(enabled ? QStringLiteral("切换到歌词") : QStringLiteral("音乐可视化"));
        updateResponsiveLayout();
        PageTransitionController::install(m_centerColumn)->reveal();
    });

    auto* lyricsLayout = new QVBoxLayout(m_lyricsColumn);
    lyricsLayout->setContentsMargins(0, 0, 0, 0);
    lyricsLayout->addWidget(m_lyricsView, 1);
    connect(m_lyricsView, &ImmersiveLyricsView::lineSeekRequested,
            this, &ImmersivePlaybackPage::lyricSeekRequested);
    connect(m_lyricsView, &ImmersiveLyricsView::timedLineReached, this,
            &ImmersivePlaybackPage::timedLineReached);

    auto* centerLayout = new QVBoxLayout(m_centerColumn);
    centerLayout->setContentsMargins(0, 0, 0, 0);
    centerLayout->setSpacing(4);
    m_visualizationStack->setObjectName(QStringLiteral("immersiveVisualizationStack"));
    m_visualizationStack->setProperty("immersiveVisualizationHost", true);
    m_visualizationStack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    auto* recordPage = new QWidget(m_visualizationStack);
    auto* recordLayout = new QVBoxLayout(recordPage);
    recordLayout->setContentsMargins(0, 0, 0, 0);
    recordLayout->setSpacing(0);
    m_visualizationStack->addWidget(recordPage);
    centerLayout->addWidget(m_visualizationStack, 1);
    recordLayout->addWidget(m_vinyl,1);
    m_audioHorizon->setObjectName(
        QStringLiteral("immersiveAudioHorizon"));
    recordLayout->addWidget(m_audioHorizon,0,Qt::AlignHCenter);

    m_titleLabel->setTextFormat(Qt::PlainText);
    m_artistLabel->setTextFormat(Qt::PlainText);
    m_errorLabel->setTextFormat(Qt::PlainText);
    m_compactLyricLabel->setTextFormat(Qt::PlainText);
    m_compactLyricLabel->setText(tr("当前歌曲暂无歌词"));
    m_artistLabel->setObjectName("immersiveTrackArtist");
    m_trackStateLabel->setAlignment(Qt::AlignCenter);
    m_trackStateLabel->setProperty("textRole", QStringLiteral("utility"));
    m_titleLabel->setAlignment(Qt::AlignCenter);
    m_titleLabel->setProperty("textRole", QStringLiteral("title"));
    m_titleLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_artistLabel->setAlignment(Qt::AlignCenter);
    m_artistLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_errorLabel->setAlignment(Qt::AlignCenter);
    m_errorLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_errorLabel->setWordWrap(true);
    m_errorLabel->hide();

    m_compactLyricLabel->setAlignment(Qt::AlignCenter);
    m_compactLyricLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_compactLyricLabel->setMinimumHeight(32);
    m_compactLyricLabel->hide();
    auto* trackMetaLayout = new QVBoxLayout(m_trackMeta);
    trackMetaLayout->setContentsMargins(10, 8, 10, 8);
    trackMetaLayout->setSpacing(4);
    trackMetaLayout->addWidget(m_titleLabel);
    trackMetaLayout->addWidget(m_artistLabel);
    trackMetaLayout->addWidget(m_errorLabel);
    trackMetaLayout->addWidget(m_compactLyricLabel);
    auto* progressLayout = new QHBoxLayout(m_progressRow);
    progressLayout->setContentsMargins(0, 0, 0, 0);
    progressLayout->setSpacing(10);
    m_currentTimeLabel->setProperty("textRole", QStringLiteral("utility"));
    m_durationLabel->setProperty("textRole", QStringLiteral("utility"));
    progressLayout->addWidget(m_currentTimeLabel);
    progressLayout->addWidget(m_progressSlider, 1);
    progressLayout->addWidget(m_durationLabel);

    m_playButton->setProperty("primaryTransport", true);
    auto* transportLayout = new QHBoxLayout(m_transportBar);
    transportLayout->setContentsMargins(6, 3, 6, 3);
    transportLayout->setSpacing(14);
    transportLayout->addStretch(1);
    transportLayout->addWidget(m_modeButton);
    transportLayout->addWidget(m_previousButton);
    transportLayout->addWidget(m_playButton);
    transportLayout->addWidget(m_nextButton);
    transportLayout->addWidget(m_queueButton);
    transportLayout->addStretch(1);
    m_dockLayout->setContentsMargins(0, 0, 0, 0);
    m_dockLayout->setSpacing(9);
    m_dockLayout->addWidget(m_trackMeta, 0, 0, 1, 2);
    m_dockLayout->addWidget(m_progressRow, 1, 0, 1, 2);
    m_dockLayout->addWidget(m_transportBar, 2, 0, 1, 2);
    centerLayout->addWidget(m_playbackDock);

    auto* queueTitle = new QLabel(QStringLiteral("播放队列"), m_queueColumn);
    queueTitle->setProperty("textRole", QStringLiteral("subtitle"));
    m_queueCountLabel->setProperty("textRole", QStringLiteral("secondary"));
    auto* queueHeader = new QHBoxLayout;
    queueHeader->addWidget(queueTitle);
    queueHeader->addStretch(1);
    queueHeader->addWidget(m_queueCountLabel);
    auto* dismiss = new QPushButton(QStringLiteral("×"),m_queueColumn);
    dismiss->setObjectName("collapseQueue");
    dismiss->setAccessibleName(tr("收起播放队列"));
    dismiss->setCursor(Qt::PointingHandCursor);
    dismiss->setFixedSize(30,30);
    connect(dismiss,&QPushButton::clicked,m_queueButton,&QPushButton::click);
    queueHeader->addWidget(dismiss);

    m_queueList->setFrameShape(QFrame::NoFrame);
    m_queueList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_queueList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_queueList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_queueList->setSpacing(1);
    m_queueList->setUniformItemSizes(true);
    m_queueList->setProperty("nowPlayingRow",-1);
    m_queueList->setAccessibleName(tr("播放队列"));
    m_queueList->setMouseTracking(true);
    m_queueList->setItemDelegate(new QueueDelegate(m_queueList));
    auto* queueLayout = new QVBoxLayout(m_queueColumn);
    queueLayout->setContentsMargins(14,14,12,14);
    queueLayout->setSpacing(12);
    queueLayout->addLayout(queueHeader);
    queueLayout->addWidget(m_queueList, 1);


    m_bodyLayout->setContentsMargins(0, 0, 0, 0);
    m_bodyLayout->setSpacing(26);
    m_bodyLayout->addWidget(m_centerColumn, 39);
    m_bodyLayout->addWidget(m_lyricsColumn, 43);
    m_bodyLayout->addWidget(m_queueColumn, 26);

    m_rootLayout->setContentsMargins(38, 24, 38, 28);
    m_rootLayout->setSpacing(9);
    m_rootLayout->addLayout(headerLayout);
    m_rootLayout->addLayout(m_bodyLayout, 1);

    connect(m_closeButton,
            &QPushButton::clicked,
            this,
            &ImmersivePlaybackPage::closeRequested);
    auto* closeShortcut = new QShortcut(
        QKeySequence(Qt::Key_Escape),
        this);
    closeShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(closeShortcut,
            &QShortcut::activated,
            this,
            &ImmersivePlaybackPage::closeRequested);
    connect(m_playButton,
            &QPushButton::clicked,
            this,
            &ImmersivePlaybackPage::togglePlaybackRequested);
    connect(m_previousButton,
            &QPushButton::clicked,
            this,
            &ImmersivePlaybackPage::previousRequested);
    connect(m_nextButton,
            &QPushButton::clicked,
            this,
            &ImmersivePlaybackPage::nextRequested);
    connect(m_modeButton,
            &QPushButton::clicked,
            this,
            &ImmersivePlaybackPage::playbackModeRequested);
    connect(m_progressSlider,
            &MusicSlider::setMusicSliderPositon,
            this,
            [this](float ratio) {
        emit seekRequested(ratio);
    });
    connect(m_progressSlider,
            &MusicSlider::seekPreviewed,
            this,
            [this](float ratio) {
        emit seekPreviewRequested(ratio);
    });
    connect(m_volumeSlider,
            &QSlider::valueChanged,
            this,
            [this](int volume) {
        emit volumeRequested(volume);
    });
    connect(m_queueList,
            &QListWidget::itemActivated,
            this,
            [this](QListWidgetItem* item) {
        if (item)
        {
            emit queueIndexRequested(
                item->data(Qt::UserRole).toInt());
        }
    });

    hide();
}

void ImmersivePlaybackPage::setVisualizerAvailable(bool available)
{
    if (!available) m_visualizerButton->setChecked(false);
    m_visualizerButton->setVisible(available);
}

void ImmersivePlaybackPage::showVisualization()
{
    if (!m_visualizerButton->isHidden()) m_visualizerButton->setChecked(true);
}

void ImmersivePlaybackPage::showPage()
{
    const bool wasVisible = isVisible();
    if (parentWidget())
    {
        move(0, 0);
        resize(parentWidget()->size());
    }
    show();
    raise();
    setFocus(Qt::OtherFocusReason);
    m_vinyl->setPlaying(
        m_playbackSnapshot.status == PlaybackStatus::Playing);
    if (!wasVisible) PageTransitionController::install(this)->reveal();
}

void ImmersivePlaybackPage::hidePage()
{
    hide();
}

bool ImmersivePlaybackPage::isPageVisible() const
{
    return isVisible();
}

void ImmersivePlaybackPage::renderPlayback(const PlaybackSnapshot& snapshot, double rate)
{
    m_playbackSnapshot = snapshot;
    m_lyricsView->setPlayback(snapshot.positionMs, snapshot.durationMs,
                              snapshot.status == PlaybackStatus::Playing && !snapshot.seeking, rate);
    const bool hasCurrent = snapshot.hasCurrent;
    m_titleLabel->setText(
        hasCurrent && !snapshot.currentItem.title.isEmpty()
            ? snapshot.currentItem.title
            : QStringLiteral("未在播放"));
    m_artistLabel->setText(
        hasCurrent
            ? trackSubtitle(snapshot.currentItem)
            : QStringLiteral("从曲库选择一首音乐"));
    m_titleLabel->setToolTip(m_titleLabel->text());
    m_artistLabel->setToolTip(m_artistLabel->text());

    switch (snapshot.status)
    {
    case PlaybackStatus::Resolving:
        m_trackStateLabel->setText(QStringLiteral("正在解析媒体"));
        break;
    case PlaybackStatus::Recovering:
        m_trackStateLabel->setText(
            QStringLiteral("正在恢复 %1/%2")
                .arg(snapshot.recoveryAttempt)
                .arg(snapshot.recoveryMaxAttempts));
        break;
    case PlaybackStatus::Opening:
        m_trackStateLabel->setText(QStringLiteral("正在打开"));
        break;
    case PlaybackStatus::Buffering:
        m_trackStateLabel->setText(QStringLiteral("正在缓冲"));
        break;
    case PlaybackStatus::Playing:
        m_trackStateLabel->setText(QStringLiteral("正在播放"));
        break;
    case PlaybackStatus::Paused:
        m_trackStateLabel->setText(QStringLiteral("已暂停"));
        break;
    case PlaybackStatus::Failed:
        m_trackStateLabel->setText(QStringLiteral("播放遇到问题"));
        break;
    case PlaybackStatus::Stopped:
        m_trackStateLabel->setText(QStringLiteral("准备播放"));
        break;
    case PlaybackStatus::Ended:
        m_trackStateLabel->setText(QStringLiteral("播放结束"));
        break;
    case PlaybackStatus::Empty:
    default:
        m_trackStateLabel->setText(QStringLiteral("等待播放"));
        break;
    }

    m_trackStateLabel->setVisible(snapshot.status!=PlaybackStatus::Playing);
    m_errorLabel->setText(snapshot.errorText);
    m_errorLabel->setVisible(!snapshot.errorText.isEmpty());
    m_currentTimeLabel->setText(playbackTimeText(snapshot.positionMs));
    m_durationLabel->setText(playbackTimeText(snapshot.durationMs));
    m_progressSlider->setStep(
        snapshot.durationMs > 0
            ? static_cast<float>(snapshot.positionMs)
                / static_cast<float>(snapshot.durationMs)
            : 0.0F);
    {
        const QSignalBlocker blocker(m_volumeSlider);
        const int lastVolume=m_volumeSlider->value();
        m_volumeSlider->setValue(snapshot.muted ? 0 : snapshot.volume);
        if (lastVolume!=m_volumeSlider->value()) m_volumeButton->update();
        if (snapshot.volume>0) m_savedVolume=snapshot.volume;
        m_volumeSlider->setToolTip(tr("音量 %1%").arg(m_volumeSlider->value()));
    }

    m_playButton->setIconStem(
        snapshot.status == PlaybackStatus::Playing
                || snapshot.status == PlaybackStatus::Recovering
            ? QStringLiteral("play_on")
            : QStringLiteral("play_2"));
    m_playButton->setToolTip(
        snapshot.status == PlaybackStatus::Playing
                || snapshot.status == PlaybackStatus::Recovering
            ? QStringLiteral("暂停")
            : QStringLiteral("播放"));
    m_playButton->setAccessibleName(m_playButton->toolTip());
    switch (snapshot.mode)
    {
    case PlaybackMode::Loop:
        m_modeButton->setIconStem(QStringLiteral("list_play"));
        m_modeButton->setToolTip(QStringLiteral("列表循环"));
        break;
    case PlaybackMode::RepeatOne:
        m_modeButton->setIconStem(QStringLiteral("single_play"));
        m_modeButton->setToolTip(QStringLiteral("单曲循环"));
        break;
    case PlaybackMode::Random:
    default:
        m_modeButton->setIconStem(QStringLiteral("shuffle_2"));
        m_modeButton->setToolTip(QStringLiteral("随机播放"));
        break;
    }

    m_modeButton->setAccessibleName(m_modeButton->toolTip());
    m_playButton->setEnabled(hasCurrent);
    m_previousButton->setEnabled(hasCurrent);
    m_nextButton->setEnabled(hasCurrent);
    m_modeButton->setEnabled(hasCurrent);
    m_progressSlider->setEnabled(hasCurrent && snapshot.durationMs > 0);
    m_vinyl->setPlaying(
        snapshot.status == PlaybackStatus::Playing);
    if (snapshot.status == PlaybackStatus::Empty
        || snapshot.status == PlaybackStatus::Stopped
        || snapshot.status == PlaybackStatus::Recovering
        || snapshot.status == PlaybackStatus::Ended
        || snapshot.status == PlaybackStatus::Failed)
    {
        resetAudioAnalysis();
    }
    updateQueueSelection(snapshot.currentIndex);
}

void ImmersivePlaybackPage::renderQueue(
    const PlaybackQueueSnapshot& snapshot)
{
    if (snapshot.revision == m_queueRevision
        && !m_queueCountLabel->text().isEmpty())
    {
        updateQueueSelection(snapshot.currentIndex);
        return;
    }
    m_queueRevision = snapshot.revision;
    m_queueCountLabel->setText(
        QStringLiteral("%1 首").arg(snapshot.items.size()));

    // A matching URL does not imply unchanged metadata. Update in place so
    // a late tag read doesn't replace the rows or reset the user's scroll.
    while (m_queueList->count()>snapshot.items.size())
        delete m_queueList->takeItem(m_queueList->count()-1);
    for (int index=0; index<snapshot.items.size(); ++index) {
        const auto& track=snapshot.items.at(index);
        const QString title=track.title.isEmpty()?tr("未知歌曲"):track.title;
        const QString artist=track.artist.isEmpty()?tr("未知歌手"):track.artist;
        auto* item=m_queueList->item(index);
        if (!item) {
            item=new QListWidgetItem(m_queueList);
            item->setData(Qt::UserRole,index);
            item->setSizeHint(QSize(140,56));
        }
        if (item->text()!=title || item->data(Qt::UserRole+1).toString()!=artist) {
            item->setText(title);
            item->setData(Qt::UserRole+1,artist);
            item->setData(Qt::AccessibleTextRole,title+QStringLiteral("  ")+artist);
            item->setToolTip(title+QStringLiteral(" · ")+artist);
        }
        if (!item->data(Qt::UserRole+3).isValid()
            || item->data(Qt::UserRole+3).toLongLong()!=track.durationMs) {
            item->setData(Qt::UserRole+3,track.durationMs);
            item->setData(Qt::UserRole+2,track.durationMs>0?playbackTimeText(track.durationMs):QString());
        }
    }
    updateQueueSelection(snapshot.currentIndex);
}

void ImmersivePlaybackPage::renderLyrics(
    const ImmersiveLyricsSnapshot& snapshot)
{
    m_lyricSnapshot = snapshot;
    updateLyricMode();
    m_compactLyricLabel->setText(!snapshot.hasLyrics
        ? QStringLiteral("当前歌曲暂无歌词")
        : snapshot.currentTimeMs < 0 ? QStringLiteral("歌词即将开始")
        : snapshot.currentLine.isEmpty() ? QStringLiteral("♪")
        : QString(snapshot.currentLine).replace(QLatin1Char('\n'), QStringLiteral(" / ")));
}

void ImmersivePlaybackPage::updateLyricMode()
{
    const auto& source = m_lyricSnapshot;
    const bool supported = source.hasLyrics && (source.hasWordTiming || !source.words.isEmpty());
    m_lyricMode->setVisible(supported && !m_visualizerButton->isChecked() && width() >= 590);
    if (m_lyricMode->isChecked()) {
        m_lyricsView->renderLyrics(source);
    } else {
        auto plain = source;
        plain.words.clear();
        plain.nextTimed = false;
        m_lyricsView->renderLyrics(plain);
    }
}

void ImmersivePlaybackPage::setCoverPixmap(const QPixmap& cover)
{
    m_background->setCoverPixmap(cover);
    m_vinyl->setCoverPixmap(cover);
}

void ImmersivePlaybackPage::setVisualActivity(bool active)
{
    m_lyricsView->setAnimationEnabled(active);
    m_background->setAnimationEnabled(active);
    m_vinyl->setAnimationEnabled(active);
}

void ImmersivePlaybackPage::renderAudioAnalysis(
    const AudioAnalysis::Frame& frame)
{
    if (!isVisible()
        || frame.sessionId == 0
        || frame.sessionId != m_playbackSnapshot.sessionId)
    {
        return;
    }

    constexpr float Response = 0.28F;
    m_smoothedRms +=
        (frame.rms - m_smoothedRms) * Response;
    m_smoothedPeak +=
        (frame.peak - m_smoothedPeak) * Response;
    m_smoothedBeat +=
        (frame.beatStrength - m_smoothedBeat) * 0.36F;
    for (int band = 0;
         band < AudioAnalysis::SpectrumBandCount;
         ++band)
    {
        float& smoothed =
            m_smoothedBands[static_cast<std::size_t>(band)];
        smoothed +=
            (frame.bands[static_cast<std::size_t>(band)]
             - smoothed)
            * Response;
    }

    m_vinyl->setAudioEnergy(m_smoothedRms, m_smoothedPeak);
    m_background->setAudioEnergy(m_smoothedRms, m_smoothedBeat);
    m_audioHorizon->setLevels(
        m_smoothedBands,
        m_smoothedRms,
        m_smoothedBeat);
}

void ImmersivePlaybackPage::resetAudioAnalysis()
{
    m_smoothedRms = 0.0F;
    m_smoothedPeak = 0.0F;
    m_smoothedBeat = 0.0F;
    m_smoothedBands.fill(0.0F);
    m_vinyl->setAudioEnergy(0.0, 0.0);
    m_background->setAudioEnergy(0.0, 0.0);
    m_audioHorizon->reset();
}

void ImmersivePlaybackPage::keyPressEvent(QKeyEvent* event)
{
    if (event && event->key() == Qt::Key_Escape)
    {
        emit closeRequested();
        event->accept();
        return;
    }
    ThemeAwareWidget::keyPressEvent(event);
}

void ImmersivePlaybackPage::mousePressEvent(QMouseEvent* event)
{
    constexpr int DragRegionHeight = 96;
    QWidget* hostWindow = window();
    QWindow* nativeWindow = hostWindow
        ? hostWindow->windowHandle()
        : nullptr;
    if (event
        && event->button() == Qt::LeftButton
        && event->position().y() <= DragRegionHeight
        && nativeWindow
        && nativeWindow->startSystemMove())
    {
        event->accept();
        return;
    }

    ThemeAwareWidget::mousePressEvent(event);
}

void ImmersivePlaybackPage::resizeEvent(QResizeEvent* event)
{
    ThemeAwareWidget::resizeEvent(event);
    m_background->setGeometry(rect());
    m_content->setGeometry(rect());
    m_content->raise();
    updateResponsiveLayout();
}

void ImmersivePlaybackPage::showEvent(QShowEvent* event)
{
    ThemeAwareWidget::showEvent(event);
    m_background->setGeometry(rect());
    m_content->setGeometry(rect());
    m_content->raise();
    updateResponsiveLayout();
}

void ImmersivePlaybackPage::updateResponsiveLayout()
{
    updateLyricMode();
    const bool visualization = m_visualizerButton->isChecked();
    const bool showQueue = !visualization && width()>=685
        && (m_queuePreference<0 ? width()>=1480 : m_queuePreference==1);
    const bool showLyrics = !visualization && width() >= (showQueue?1120:685);
    m_queueButton->setVisible(!visualization && width()>=685);
    {
        const QSignalBlocker blocker(m_queueButton);
        m_queueButton->setChecked(showQueue);
        m_queueButton->setToolTip(showQueue ? tr("收起播放队列") : tr("展开播放队列"));
        m_queueButton->setAccessibleName(m_queueButton->toolTip());
    }
    m_queueColumn->setVisible(showQueue);
    m_lyricsColumn->setVisible(showLyrics);
    m_compactLyricLabel->setVisible(!visualization && !showLyrics);
    if (m_playbackDock->property("visualization").toBool() != visualization) {
        m_playbackDock->setProperty("visualization", visualization);
        m_titleLabel->setProperty("compact", visualization);
        for (QWidget* widget : {static_cast<QWidget*>(m_playbackDock), static_cast<QWidget*>(m_titleLabel)}) {
            widget->style()->unpolish(widget);
            widget->style()->polish(widget);
        }
        m_dockLayout->removeWidget(m_trackMeta);
        m_dockLayout->removeWidget(m_transportBar);
        m_dockLayout->removeWidget(m_progressRow);
        m_dockLayout->setContentsMargins(visualization ? 20 : 0, visualization ? 12 : 0,
                                       visualization ? 20 : 0, visualization ? 12 : 0);
        m_dockLayout->setColumnStretch(0, 1);
        m_dockLayout->setColumnStretch(1, visualization ? 0 : 1);
        m_dockLayout->addWidget(m_trackMeta, 0, 0, 1, visualization ? 1 : 2);
        m_dockLayout->addWidget(m_transportBar, visualization ? 0 : 2, visualization ? 1 : 0, 1, visualization ? 1 : 2);
        m_dockLayout->addWidget(m_progressRow, 1, 0, 1, 2);
        m_trackMeta->layout()->setContentsMargins(visualization ? 0 : 10, visualization ? 0 : 8,
                                                visualization ? 12 : 10, visualization ? 0 : 8);
        const auto alignment = visualization ? Qt::AlignLeft | Qt::AlignVCenter : Qt::AlignCenter;
        for (auto* label : {m_trackStateLabel, m_titleLabel, m_artistLabel, m_errorLabel}) label->setAlignment(alignment);
        m_playButton->setFixedSize(visualization ? 56 : 72, visualization ? 56 : 72);
        m_playButton->setIconSize(visualization ? QSize(28,28) : QSize(36,36));
        for (auto* button : {m_previousButton, m_nextButton}) button->setFixedSize(visualization ? 42 : 50, visualization ? 42 : 50);
    }
    const bool narrow=width()<930 || (showQueue && width()<1320);
    m_bodyLayout->setSpacing(narrow?20:qBound(30,width()/25,76));
    m_bodyLayout->setStretch(0,showQueue?36:46);
    m_bodyLayout->setStretch(1,showQueue?40:54);
    m_bodyLayout->setStretch(2,showQueue?24:0);
    const int margin=width()<930?21:qBound(32,width()/27,78);
    const int vertical=height()<700?13:23;
    m_rootLayout->setContentsMargins(margin,vertical,margin,vertical);
    m_transportBar->layout()->setSpacing(narrow?6:15);
    m_dockLayout->setVerticalSpacing(height()<700?3:8);
    const int inset=visualization || narrow ? 0 : qBound(12,width()/36,60);
    m_progressRow->layout()->setContentsMargins(inset,0,inset,0);
    m_audioHorizon->setFixedHeight(height()<680?19:31);
    if (!visualization) {
        const int extent=height()<680?58:72;
        m_playButton->setFixedSize(extent,extent);
        m_playButton->setIconSize(QSize(extent/2,extent/2));
        for(auto* b : {m_previousButton,m_nextButton}) b->setFixedSize(narrow?42:50,narrow?42:50);
    }
}

void ImmersivePlaybackPage::updateQueueSelection(int index)
{
    if (index<0 || index>=m_queueList->count()) index=-1;
    if (m_nowPlayingRow==index) return;
    m_nowPlayingRow=index;
    m_queueList->setProperty("nowPlayingRow",index);
    m_queueList->viewport()->update();
    m_queueList->setCurrentRow(index);
    if (QListWidgetItem* item = m_queueList->item(index))
    {
        m_queueList->scrollToItem(
            item,
            QAbstractItemView::PositionAtCenter);
    }
}

QString ImmersivePlaybackPage::trackSubtitle(
    const PlaybackQueueItem& item) const
{
    QStringList parts;
    if (!item.artist.isEmpty())
    {
        parts.append(item.artist);
    }
    if (!item.album.isEmpty())
    {
        parts.append(item.album);
    }
    return parts.isEmpty()
        ? QStringLiteral("未知歌手")
        : parts.join(QStringLiteral("  ·  "));
}

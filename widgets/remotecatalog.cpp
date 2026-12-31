#include "remotecatalog.h"
#include "duotoneiconrenderer.h"
#include "widgets/uimotion.h"

#include <QHeaderView>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTableView>
#include <algorithm>
#include <cmath>

using Action = RemoteCatalog::Action;

namespace {
QColor fade(QColor c, int alpha) { c.setAlpha(alpha); return c; }

// A deterministic jacket for tracks without downloaded artwork. Never fetch
// network images on the view's paint path.
void jacket(QPainter& p, const QRectF& box, const QString& album, bool over, qreal phase)
{
    const auto seed = qHash(album, 0);
    static const QColor inks[] = {QColor("#be6241"), QColor("#286771"), QColor("#766193"),
                                  QColor("#315182"), QColor("#9a653a"), QColor("#327862")};
    const QColor ink = inks[seed % std::size(inks)];
    p.save();
    p.translate(box.topLeft());
    p.scale(box.width()/40.,box.height()/40.);
    QPainterPath bounds;
    bounds.addRoundedRect(QRectF(0,0,40,40),7,7);
    p.setClipPath(bounds);
    QLinearGradient gradient(3,39,33,0);
    gradient.setColorAt(0,ink.darker(148));
    gradient.setColorAt(1,ink.lighter(145));
    p.fillPath(bounds,gradient);
    const QPointF light(10 + int((seed>>6)%20), 10 + int((seed>>11)%8));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255,236,190,224));
    p.drawEllipse(light,7,7);
    for(int i=0;i<3;++i) {
        const qreal y=18+6*i, h=8+int((seed>>4)%7);
        QPainterPath sea;
        sea.moveTo(-1,y);
        sea.cubicTo(14,y+((i%2)?-h:h),26,y+((i%2)?h:-h),41,y-2);
        sea.lineTo(41,41); sea.lineTo(-1,41); sea.closeSubpath();
        p.fillPath(sea,i==1 ? QColor(255,245,216,80) : fade(ink.darker(135+i*16),184));
    }
    if(over) {
        p.fillRect(QRectF(0,0,40,40),QColor(12,19,32,120));
        p.setPen(QPen(Qt::white,2.4,Qt::SolidLine,Qt::RoundCap));
        for(int i=0;i<4;++i){
            const qreal h = 4.8+3.2*std::sin(phase*2+i*1.7);
            p.drawLine(QPointF(13.1+4.6*i,20-h),QPointF(13.1+4.6*i,20+h));
        }
    }
    p.restore();
}
}

class RemoteCatalog::Painter final : public QStyledItemDelegate
{
public:
    explicit Painter(RemoteCatalog* owner) : QStyledItemDelegate(owner), m(owner) {}
    void paint(QPainter* canvas, const QStyleOptionViewItem& o, const QModelIndex& i) const override
    {
        if (!i.isValid() || i.row()>=m->rowCount()) return;
        QPainter& p=*canvas;
        p.save();
        p.setClipRect(o.rect);
        p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        const auto& track=m->m_tracks.at(i.row());
        const bool hover=m->m_hoverRow==i.row();
        const bool hot=hover && m->m_hoverColumn==i.column();
        const bool selected=o.state.testFlag(QStyle::State_Selected);
        const auto tint=o.palette.color(QPalette::Highlight);
        const auto text=o.palette.color(QPalette::Text);
        const auto muted=fade(text,179);
        const qreal phase=m->m_pulse.state()==QAbstractAnimation::Running
            ? 6.2831853*m->m_pulse.currentValue().toDouble() : 0;
        const QRect r=o.rect;
        if (hover || selected)
            p.fillRect(r,fade(tint,selected?36:19));
        if (selected && i.column()==0)
            p.fillRect(r.left(),r.top()+10,3,r.height()-20,tint);
        const auto action=m->actionAt(i);
        const auto label=[&](const QRect& rect,const QString& s,QColor ink,bool bold=false) {
            QFont f=o.font;
            if (bold) f.setWeight(QFont::DemiBold);
            p.setFont(f); p.setPen(ink);
            const auto elided=QFontMetrics(f).elidedText(s,Qt::ElideRight,rect.width());
            p.drawText(rect,Qt::AlignLeft|Qt::AlignVCenter|Qt::TextSingleLine,elided);
        };
        if (i.column()==0) {
            jacket(p,QRectF(r.left()+11,r.center().y()-18,38,38),
                   track.album.isEmpty()?track.title:track.album,hover,phase);
            const QRect title=r.adjusted(60,0,-6,0);
            if (m->m_view->isColumnHidden(1) && !track.artist.isEmpty()) {
                label(title.adjusted(0,1,0,-19),track.title,text,true);
                label(title.adjusted(0,20,0,0),track.artist,muted);
            } else label(title,track.title,text,true);
        } else if (action!=Action::None) {
            QString stem;
            switch(action) {
            case Action::Play: stem="play_2"; break;
            case Action::Favorite: stem=m->liked(i.row())?"like_2":"like_3"; break;
            case Action::Add: stem="add"; break;
            case Action::Download: stem="download"; break;
            case Action::Video: stem="mv"; break;
            default:break;
            }
            const qreal wave=hot?std::sin(phase):0;
            const QPointF centre=r.center();
            if(hot) {
                p.setPen(Qt::NoPen); p.setBrush(fade(tint,34));
                p.drawEllipse(centre,16,16);
            }
            p.translate(centre);
            if (hot && action==Action::Add) p.rotate(15.*wave);
            const auto side=hot?20.+wave:18.;
            const auto art=DuotoneIconRenderer::render(stem,QSize(21,21),o.palette,
                                                       m->m_view->devicePixelRatioF());
            const qreal y=action==Action::Download?2.*wave:0;
            p.drawPixmap(QRectF(-side/2,y-side/2,side,side),art,QRectF(art.rect()));
        } else {
            const auto value=i.data().toString();
            if (!value.isEmpty()) label(r.adjusted(8,0,-4,0),value,muted);
        }
        p.restore();
    }
private:
    RemoteCatalog* m;
};

RemoteCatalog::RemoteCatalog(QTableView* view, Source source)
    : QAbstractTableModel(view),m_view(view),m_source(source)
{
    view->setModel(this);
    view->setItemDelegate(new Painter(this));
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setSelectionMode(QAbstractItemView::SingleSelection);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setShowGrid(false);
    view->setAlternatingRowColors(false);
    view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view->setMouseTracking(true);
    view->verticalHeader()->hide();
    view->verticalHeader()->setDefaultSectionSize(56);
    auto* header=view->horizontalHeader();
    header->setSectionResizeMode(QHeaderView::Fixed);
    header->setDefaultAlignment(Qt::AlignLeft|Qt::AlignVCenter);
    header->setSectionResizeMode(0,QHeaderView::Stretch);
    header->setMinimumSectionSize(30);
    header->setMinimumHeight(34);
    header->setHighlightSections(false);
    view->installEventFilter(this);
    view->viewport()->installEventFilter(this);
    m_pulse.setObjectName(QStringLiteral("catalogHover"));
    m_pulse.setDuration(1340);
    m_pulse.setStartValue(0.);
    m_pulse.setEndValue(1.);
    m_pulse.setLoopCount(-1);
    connect(&m_pulse,&QVariantAnimation::valueChanged,this,[this] {
        if (!UiMotion::enabled(m_view)) m_pulse.stop();
        updateRow(m_hoverRow);
    });
    connect(view->verticalScrollBar(),&QScrollBar::valueChanged,this,[this] { highlight({}); });
    connect(view,&QTableView::clicked,this,[this](const QModelIndex& i){ activate(i,false); });
    connect(view,&QTableView::doubleClicked,this,[this](const QModelIndex& i){
        if (actionAt(i)==Action::None && i.column()!=videoColumn()) activate(i,true);
    });
    updateColumns();
}

int RemoteCatalog::rowCount(const QModelIndex& parent) const
{
    return parent.isValid()?0:int(m_tracks.size());
}

int RemoteCatalog::columnCount(const QModelIndex& parent) const
{
    return parent.isValid()?0:videoColumn()+1;
}

QVariant RemoteCatalog::headerData(int section, Qt::Orientation orient, int role) const
{
    if (role!=Qt::DisplayRole || orient!=Qt::Horizontal) return {};
    switch(section) {
    case 0: return tr("歌曲");
    case 1: return tr("歌手");
    case 2: return tr("专辑");
    case 3: return m_source==Source::Hall?tr("音质"):tr("状态");
    case 4: if (m_source==Source::Hall) return tr("来源"); break;
    case 5: if (m_source==Source::Hall) return tr("同步"); break;
    default: break;
    }
    return {};
}

Action RemoteCatalog::actionAt(const QModelIndex& i) const
{
    if (!i.isValid() || i.row() >= rowCount()) return Action::None;
    const int last=videoColumn();
    if (i.column()==last)
        return m_videos.contains(m_tracks.at(i.row()).mediaId)?Action::Video:Action::None;
    if (i.column()==last-1) return m_source==Source::Hall?Action::Download:Action::Play;
    if (i.column()==last-2) return m_source==Source::Hall?Action::Add:Action::Download;
    if (i.column()==last-3) return Action::Favorite;
    return Action::None;
}

bool RemoteCatalog::liked(int row) const
{
    return m_likes.contains(m_tracks.at(row).mediaId);
}

QVariant RemoteCatalog::data(const QModelIndex& i, int role) const
{
    if (!i.isValid() || i.row()>=rowCount()) return {};
    const auto& t=m_tracks.at(i.row());
    const auto& id=t.mediaId;
    if (role==Qt::UserRole) return id;
    if (role!=Qt::DisplayRole && role!=Qt::ToolTipRole && role!=Qt::AccessibleTextRole) return {};
    if (role!=Qt::DisplayRole) {
        switch(actionAt(i)) {
        case Action::Favorite:
            if (role==Qt::ToolTipRole && m_pending.contains(id))
                return m_failed?tr("收藏同步失败，点击账户栏重试"):tr("收藏等待同步");
            return liked(i.row())?tr("取消收藏"):tr("收藏");
        case Action::Download: return tr("下载到本地");
        case Action::Add: return tr("加入歌单");
        case Action::Play: return tr("播放");
        case Action::Video: return tr("播放 MV（本地优先）");
        default: break;
        }
        if (i.column()==0 && role==Qt::ToolTipRole)
            return QStringLiteral("<qt>%1</qt>").arg(QStringList{t.title,t.artist,t.album,t.quality}
                    .join('\n').toHtmlEscaped().replace('\n',QStringLiteral("<br>")));
    }
    switch(i.column()) {
    case 0: return t.title;
    case 1: return t.artist;
    case 2: return t.album;
    case 3:
        if (m_source==Source::Hall) return t.quality.isEmpty()?QStringLiteral("—"):t.quality;
        return m_offline.contains(id) ? (role==Qt::ToolTipRole?tr("已有离线缓存时仍可播放"):tr("离线")) : tr("在线");
    case 4:
        if (m_source==Source::Server) return {};
        if (m_local.contains(id)) return tr("本地 · 云端");
        if (m_downloads.contains(id)) return tr("已下载");
        return tr("云端");
    case 5:
        if (m_source==Source::Server) return {};
        if (m_pending.contains(id)) return m_failed?tr("同步失败"):tr("待同步");
        if (m_sync.value(id)=="synced") return tr("已同步");
        if (liked(i.row())) return tr("仅本机");
        return {};
    default: return {};
    }
}

// Invalidate the affected range once. Qt repaints only visible cells, even
// when a library sync changes every song. Single-row edits stay precise.
template<class Predicate>
void RemoteCatalog::notifyRows(int firstColumn, int lastColumn, Predicate differs)
{
    int first = 0;
    int last = rowCount() - 1;
    while (first <= last && !differs(first)) ++first;
    if (first > last) return;
    while (last > first && !differs(last)) --last;
    emit dataChanged(index(first, firstColumn), index(last, lastColumn));
}

bool RemoteCatalog::setSongs(const QList<HostMediaTrack>& songs, bool newView)
{
    const bool reset = newView || songs.size()!=m_tracks.size() ||
        !std::equal(songs.cbegin(),songs.cend(),m_tracks.cbegin(),[](const auto& a,const auto& b){
            return a.mediaId==b.mediaId && a.requestContextId==b.requestContextId;
        });
    if (reset) {
        highlight({});
        beginResetModel();
    }
    const auto old=m_tracks;
    m_tracks=songs;
    if (reset) {
        endResetModel();
        m_view->scrollToTop();
    } else {
        notifyRows(0, 3, [&](int row) {
            const auto& a = old.at(row);
            const auto& b = m_tracks.at(row);
            return a.title != b.title || a.artist != b.artist || a.album != b.album || a.quality != b.quality;
        });
    }
    m_hasVideos=!m_videos.isEmpty() && std::any_of(songs.cbegin(),songs.cend(),
        [this](const auto& t) { return m_videos.contains(t.mediaId); });
    updateColumns();
    return reset;
}

void RemoteCatalog::changed(const QSet<QString>& before,const QSet<QString>& after)
{
    notifyRows(0, videoColumn(), [&](int row) {
        const auto& id = m_tracks.at(row).mediaId;
        return before.contains(id) != after.contains(id);
    });
}

void RemoteCatalog::setFavorites(const QSet<QString>& ids)
{
    if (m_likes==ids) return;
    const auto previous=m_likes;
    m_likes=ids;
    changed(previous,ids);
}

void RemoteCatalog::setPending(const QSet<QString>& ids, bool failed)
{
    if(m_pending==ids && m_failed==failed) return;
    const auto previous=m_pending;
    const bool statusChanged=m_failed!=failed;
    m_pending=ids;
    m_failed=failed;
    changed(previous,ids);
    if (statusChanged && !ids.isEmpty() && rowCount())
        emit dataChanged(index(0,5),index(rowCount()-1,6));
}

void RemoteCatalog::setSources(const QSet<QString>& local, const QSet<QString>& downloads,
                               const QHash<QString,QString>& sync)
{
    if(m_local==local && m_downloads==downloads && m_sync==sync) return;
    const auto before=m_local, downloaded=m_downloads;
    const auto states=m_sync;
    m_local=local; m_downloads=downloads; m_sync=sync;
    notifyRows(4, 5, [&](int row) {
        const auto& id = m_tracks.at(row).mediaId;
        return before.contains(id) != local.contains(id) || downloaded.contains(id) != downloads.contains(id)
            || states.value(id) != sync.value(id);
    });
}

void RemoteCatalog::setOffline(const QSet<QString>& ids)
{
    if(m_offline==ids) return;
    const auto previous=m_offline;
    m_offline=ids;
    changed(previous,ids);
}

void RemoteCatalog::setVideos(const QSet<QString>& ids)
{
    if(m_videos==ids) return;
    const auto previous=m_videos;
    m_videos=ids;
    m_hasVideos=std::any_of(m_tracks.cbegin(),m_tracks.cend(),[&](const auto& t){return ids.contains(t.mediaId);});
    updateColumns();
    changed(previous,ids);
}

void RemoteCatalog::updateColumns()
{
    const int width=m_view->viewport()->width();
    const int actionWidth=width<550 ? 36:44;
    const int remaining=width-actionWidth*(m_hasVideos?4:3);
    const bool hall=m_source==Source::Hall;
    const auto section=[this](int col,int size,bool show) {
        m_view->setColumnHidden(col,!show);
        if (show && m_view->columnWidth(col)!=size) m_view->setColumnWidth(col,size);
    };
    section(1,qBound(98,remaining/5,164),remaining>=325);
    section(2,qBound(119,remaining/5,185),remaining>=528);
    section(3,hall?92:72,remaining>=640);
    if (hall) {
        section(4,100,remaining>=752);
        section(5,82,remaining>=880);
    }
    for(int c=videoColumn()-3;c<=videoColumn();++c)
        section(c,actionWidth,c!=videoColumn() || m_hasVideos);
}

void RemoteCatalog::updateRow(int row) const
{
    if(row<0 || row>=rowCount()) return;
    m_view->viewport()->update(0,m_view->rowViewportPosition(row),
                               m_view->viewport()->width(),m_view->rowHeight(row));
}

void RemoteCatalog::highlight(const QModelIndex& i)
{
    if (i.row()==m_hoverRow && i.column()==m_hoverColumn) return;
    const int old=m_hoverRow;
    m_hoverRow=i.row(); m_hoverColumn=i.column();
    if(i.isValid() && UiMotion::enabled(m_view)) {
        if (m_pulse.state()!=QAbstractAnimation::Running) m_pulse.start();
    } else m_pulse.stop();
    m_view->viewport()->setCursor(actionAt(i)!=Action::None?Qt::PointingHandCursor:Qt::ArrowCursor);
    updateRow(old);
    updateRow(m_hoverRow);
}

void RemoteCatalog::activate(const QModelIndex& index,bool play)
{
    if (!m_view->isEnabled() || !index.isValid() || index.row()>=rowCount()) return;
    const auto action=play?Action::Play:actionAt(index);
    if (onAction && action!=Action::None) onAction(action,index.row());
}

bool RemoteCatalog::eventFilter(QObject* target,QEvent* event)
{
    if (target==m_view && event->type()==QEvent::KeyPress) {
        auto* key=static_cast<QKeyEvent*>(event);
        if(key->key()==Qt::Key_Return || key->key()==Qt::Key_Enter || key->key()==Qt::Key_Space) {
            const auto current=m_view->currentIndex();
            if(current.isValid() && !key->isAutoRepeat()) {
                activate(current, current.column()<videoColumn()-3);
                return true;
            }
        }
    } else if (target==m_view->viewport()) {
        switch(event->type()) {
        case QEvent::Resize: updateColumns(); break;
        case QEvent::MouseMove:
            highlight(m_view->indexAt(static_cast<QMouseEvent*>(event)->position().toPoint())); break;
        case QEvent::Hide: case QEvent::Leave: highlight({}); break;
        default:break;
        }
    }
    return false;
}

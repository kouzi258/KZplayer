#include "downloadpage.h"
#include "user_data/applicationpaths.h"
#include "interface/IMusicUploadService.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <memory>
#include "widgets/musicfeedback.h"
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QProgressBar>
#include <QSettings>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

namespace {
QSettings transferSettings()
{
    if (QtMusicPaths::portableRoot().isEmpty())
        return QSettings(QStringLiteral("QtMusic"), QStringLiteral("MusicTest"));
    const auto dir = QtMusicPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return QSettings(QDir(dir).filePath(QStringLiteral("transfer.ini")), QSettings::IniFormat);
}

enum Role { Identifier = Qt::UserRole, Upload, Subtitle, Status, Progress, Verb, CanCancel, Failed };

bool running(const QString& state) { return state == "uploading" || state == "running"; }

QString verb(const QString& state)
{
    if (running(state) || state == "queued") return "pause";
    if (state == "paused") return "resume";
    if (state == "failed") return "retry";
    return "folder";
}

QString caption(const QString& action)
{
    if (action == "pause") return QObject::tr("暂停");
    if (action == "resume") return QObject::tr("继续");
    if (action == "retry") return QObject::tr("重试");
    return QObject::tr("打开目录");
}

QString bytes(qint64 n)
{
    return QLocale().formattedDataSize(n, n >= 1024 * 1024 ? 1 : 0);
}

QString status(const TransferRow& row)
{
    if (row.state == "queued") return row.upload ? QObject::tr("等待上传") : QObject::tr("等待下载");
    if (row.state == "paused") return QObject::tr("已暂停");
    if (row.state == "failed") return QObject::tr("传输失败");
    if (row.state == "canceled") return QObject::tr("已取消");
    if (row.state == "pending_review") return QObject::tr("上传待审核");
    if (row.state == "succeeded") return QObject::tr("下载完成");
    if (row.fraction >= 1) return row.upload ? QObject::tr("等待回执") : QObject::tr("校验保存");
    return (row.upload ? QObject::tr("上传中") : QObject::tr("下载中"))
        + QStringLiteral("  %1%").arg(int(row.fraction * 100));
}

class TransferDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    std::function<void(QString, QString)> trigger;

    QSize sizeHint(const QStyleOptionViewItem& opt, const QModelIndex&) const override
    {
        return {100, qMax(82, opt.fontMetrics.height() * 2 + 40)};
    }

    static QRect button(const QRect& rect, int index)
    {
        return {rect.right() - (index ? 65 : 121), rect.center().y() - 16, 54, 32};
    }

    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& i) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const auto r = opt.rect;
        const auto palette = opt.palette;
        const bool dark = palette.base().color().lightness() < 125;
        const auto ink = palette.text().color();
        auto muted = ink;
        muted.setAlpha(165);
        auto accent = i.data(Failed).toBool() ? QColor(dark ? "#ff9884" : "#ae3829")
            : i.data(Upload).toBool() ? QColor(dark ? "#80cebc" : "#277364")
            : palette.highlight().color();
        auto tint = accent;
        tint.setAlpha(dark ? 42 : 22);
        auto line = ink;
        line.setAlpha(24);
        p->setPen(Qt::NoPen);
        if (opt.state & (QStyle::State_MouseOver | QStyle::State_Selected))
        {
            p->setBrush(tint);
            p->drawRoundedRect(r.adjusted(3, 2, -3, -2), 10, 10);
        }
        const int y = r.center().y();
        const QPoint middle(r.left()+32, y);
        p->setBrush(tint);
        p->drawEllipse(middle, 19, 19);
        p->setPen(QPen(accent, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const int d = i.data(Upload).toBool() ? -1 : 1;
        p->drawLine(middle+QPoint(0,-8*d), middle+QPoint(0,5*d));
        p->drawPolyline(QPolygon({middle+QPoint(-5,0),middle+QPoint(0,5*d),middle+QPoint(5,0)}));
        p->drawLine(middle+QPoint(-7,9*d),middle+QPoint(7,9*d));
        const int left = r.left()+64;
        const int w = qMax(10, r.right()-left-140);
        auto f = opt.font;
        f.setPixelSize(15);
        f.setWeight(QFont::DemiBold);
        p->setFont(f);
        p->setPen(ink);
        p->drawText(QRect(left,y-30,w-112,24),Qt::AlignVCenter,
                    p->fontMetrics().elidedText(i.data().toString(),Qt::ElideRight,w-112));
        f.setPixelSize(13);
        f.setWeight(QFont::Normal);
        p->setFont(f);
        p->setPen(accent);
        p->drawText(QRect(left+w-112,y-30,112,24),Qt::AlignRight|Qt::AlignVCenter,i.data(Status).toString());
        p->setPen(Qt::NoPen);
        p->setBrush(line);
        p->drawRoundedRect(QRect(left,y-1,w,5),2.5,2.5);
        const int progress = qRound(i.data(Progress).toDouble()*w);
        if (progress > 0)
        {
            p->setBrush(accent);
            p->drawRoundedRect(QRect(left,y-1,progress,5),2.5,2.5);
        }
        p->setPen(muted);
        p->drawText(QRect(left,y+8,w,22),Qt::AlignVCenter,
                    p->fontMetrics().elidedText(i.data(Subtitle).toString(),Qt::ElideMiddle,w));
        const auto action = i.data(Verb).toString();
        const auto primary = button(r,0);
        const auto secondary = button(r,1);
        p->setPen(Qt::NoPen);
        p->setBrush(tint);
        const QRect area = action == "folder" ? primary.united(secondary) : primary;
        p->drawRoundedRect(area,8,8);
        p->setPen(accent);
        p->drawText(area,Qt::AlignCenter,caption(action));
        p->setPen(muted);
        if (i.data(CanCancel).toBool()) p->drawText(secondary,Qt::AlignCenter,tr("取消"));
        p->setPen(line);
        p->drawLine(r.bottomLeft()+QPoint(15,0),r.bottomRight()-QPoint(15,0));
        p->restore();
    }

    bool editorEvent(QEvent* event, QAbstractItemModel*, const QStyleOptionViewItem& opt,
                     const QModelIndex& i) override
    {
        if (event->type() != QEvent::MouseButtonRelease) return false;
        const auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() != Qt::LeftButton) return false;
        auto action = i.data(Verb).toString();
        auto area = button(opt.rect,0);
        if (action == "folder") area = area.united(button(opt.rect,1));
        if (!area.contains(mouse->pos()))
        {
            if (!i.data(CanCancel).toBool() || !button(opt.rect,1).contains(mouse->pos())) return false;
            action = "cancel";
        }
        trigger(i.data(Identifier).toString(), action);
        return true;
    }
};
}

DownloadPage::DownloadPage(QWidget* parent) : QWidget(parent)
{
    setObjectName("downloadPage");
    setProperty("modulePage", true);
    m_clock.start();
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20,18,20,14);
    root->setSpacing(12);
    auto* head = new QHBoxLayout;
    auto* nav = new QHBoxLayout;
    auto* foot = new QHBoxLayout;
    auto button = [this](QHBoxLayout* bar, const QString& name) {
        auto* b = new QPushButton(name,this);
        b->setCursor(Qt::PointingHandCursor);
        bar->addWidget(b);
        return b;
    };
    auto* title = new QLabel(tr("传输中心"),this);
    title->setProperty("textRole","title");
    head->addWidget(title);
    head->addStretch();
    auto* playlist = button(head,tr("下载歌单"));
    connect(playlist,&QPushButton::clicked,this,&DownloadPage::playlistRequested);
    auto* files = button(head,tr("上传文件"));
    files->setProperty("primary",true);
    connect(files,&QPushButton::clicked,this,[this]{ selectFiles(false); });
    auto* folder = button(head,tr("上传文件夹"));
    connect(folder,&QPushButton::clicked,this,[this]{ selectFiles(true); });
    connect(button(head,tr("设置")),&QPushButton::clicked,this,&DownloadPage::settingsDialog);
    root->addLayout(head);
    m_summary = new QLabel(this);
    m_summary->setProperty("textRole","secondary");
    auto* metrics = new QHBoxLayout;
    metrics->addWidget(m_summary);
    metrics->addStretch();
    m_overall = new QProgressBar(this);
    m_overall->setObjectName("transferOverall");
    m_overall->setRange(0,100);
    m_overall->setTextVisible(false);
    m_overall->setFixedHeight(8);
    m_overall->setMinimumWidth(70);
    m_overall->setMaximumWidth(180);
    metrics->addWidget(m_overall,1);
    root->addLayout(metrics);
    for (const auto& name : {tr("全部"),tr("下载"),tr("上传"),tr("失败"),tr("完成")})
    {
        auto* b = button(nav,name);
        b->setCheckable(true);
        connect(b,&QPushButton::clicked,this,[this,index = m_filters.size()] {
            m_filter = int(index);
            refresh();
        });
        m_filters.append(b);
    }
    m_search = new QLineEdit(this);
    m_search->setMinimumWidth(66);
    m_search->setClearButtonEnabled(true);
    m_search->setPlaceholderText(tr("搜索文件"));
    connect(m_search,&QLineEdit::textChanged,this,&DownloadPage::refresh);
    nav->addWidget(m_search,1);
    auto* batch = button(nav,tr("批量操作"));
    auto* menu = new QMenu(batch);
    batch->setMenu(menu);
    auto add = [this,menu](const QString& text,const QString& action) {
        menu->addAction(text,this,[this,action]{ runBatch(action); });
    };
    add(tr("暂停当前列表"),"pause");
    add(tr("继续已暂停"),"resume");
    add(tr("仅重试失败项"),"retry");
    menu->addSeparator();
    add(tr("取消进行中和暂停任务"),"cancel");
    add(tr("清除完成和取消记录"),"clear");
    root->addLayout(nav);
    m_notice = new QLabel(this);
    m_notice->setTextFormat(Qt::PlainText);
    m_notice->setWordWrap(true);
    m_notice->hide();
    root->addWidget(m_notice);
    m_list = new QListWidget(this);
    m_list->setObjectName("transferList");
    m_list->setUniformItemSizes(true);
    m_list->setMouseTracking(true);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* delegate = new TransferDelegate(m_list);
    delegate->trigger = [this](const QString& id, const QString& action){ request(id,action); };
    m_list->setItemDelegate(delegate);
    connect(m_list,&QListWidget::itemActivated,this,[this](QListWidgetItem* item) {
        request(item->data(Identifier).toString(),item->data(Verb).toString());
    });
    root->addWidget(m_list,1);
    m_empty = new QLabel(this);
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    m_empty->setProperty("textRole","secondary");
    root->addWidget(m_empty,1);
    connect(button(foot,tr("返回")),&QPushButton::clicked,this,&DownloadPage::backRequested);
    foot->addStretch();
    m_folder = button(foot,tr("打开下载目录"));
    connect(m_folder,&QPushButton::clicked,this,[this]{emit openDirectoryRequested(m_directory);});
    root->addLayout(foot);
    m_refresh = new QTimer(this);
    m_refresh->setSingleShot(true);
    m_refresh->setInterval(70);
    connect(m_refresh,&QTimer::timeout,this,&DownloadPage::refresh);
    auto settings = transferSettings();
    m_downloads = qBound(1,settings.value("transfer/downloads",2).toInt(),6);
    m_uploads = qBound(1,settings.value("transfer/uploads",2).toInt(),6);
    m_downloadKiB = qBound(0,settings.value("transfer/downloadKiB",0).toInt(),102400);
    m_uploadKiB = qBound(0,settings.value("transfer/uploadKiB",0).toInt(),102400);
    refresh();
}

void DownloadPage::updateRow(const TransferRow& row)
{
    auto& e = m_rows[row.id];
    if (!e.item)
    {
        e.item = new QListWidgetItem(m_list);
        e.item->setData(Identifier,row.id);
    }
    const auto now = m_clock.elapsed();
    if (!running(row.state) || !running(e.data.state) || row.bytes < e.lastBytes)
    {
        e.sampled = now;
        e.lastBytes = row.bytes;
        e.speed = 0;
    }
    else if (now-e.sampled >= 350 && row.bytes > e.lastBytes)
    {
        const double rate = (row.bytes-e.lastBytes)*1000.0/(now-e.sampled);
        e.speed = e.speed > 0 ? e.speed*0.6+rate*0.4 : rate;
        e.lastBytes = row.bytes;
        e.sampled = now;
    }
    e.data = row;
    paintEntry(e);
    if (!m_refresh->isActive() || m_refresh->remainingTime() > 120) m_refresh->start(100);
}

void DownloadPage::paintEntry(Entry& e)
{
    const auto& row = e.data;
    auto* item = e.item;
    QStringList info;
    if (row.total > 0) info << bytes(row.bytes) + " / " + bytes(row.total);
    if (running(row.state) && e.speed > 0 && row.bytes < row.total)
    {
        const auto secs = qMax(1LL,qRound64((row.total-row.bytes)/e.speed));
        info << bytes(qint64(e.speed)) + "/s"
             << (secs < 60 ? tr("约 %1 秒").arg(secs) : tr("约 %1 分钟").arg((secs+59)/60));
    }
    if (!row.detail.isEmpty()) info << row.detail;
    else if (row.upload && row.state == "paused") info << (row.bytes ? tr("已保留上传断点") : tr("等待继续上传"));
    else if (!running(row.state)) info << QDir::toNativeSeparators(row.path);
    item->setText(row.title);
    item->setData(Upload,row.upload);
    item->setData(Subtitle,info.join(QStringLiteral("   ·   ")));
    item->setData(Status,status(row));
    item->setData(Progress,qBound(0.,row.fraction,1.));
    item->setData(Verb,verb(row.state));
    item->setData(Failed,row.state == "failed");
    item->setData(CanCancel,verb(row.state) == "pause" || row.state == "paused" || row.state == "failed");
    item->setToolTip(QDir::toNativeSeparators(row.path)+"\n"+row.detail);
    item->setHidden(!matches(row));
}

void DownloadPage::removeRow(const QString& id)
{
    delete m_rows.take(id).item;
    if (!m_refresh->isActive()) m_refresh->start();
}

void DownloadPage::resetUploads()
{
    for (const auto& id : m_rows.keys()) if (m_rows.value(id).data.upload) removeRow(id);
}

bool DownloadPage::matches(const TransferRow& row) const
{
    const auto term = m_search->text().trimmed();
    return (m_filter == 0 || (m_filter == 1 && !row.upload) || (m_filter == 2 && row.upload)
        || (m_filter == 3 && row.state == "failed")
        || (m_filter == 4 && (row.state == "pending_review" || row.state == "succeeded")))
        && (row.title.contains(term,Qt::CaseInsensitive) || row.path.contains(term,Qt::CaseInsensitive));
}

void DownloadPage::refresh()
{
    double progress = 0;
    int counted = 0;
    int visible = 0, active = 0, queued = 0, failed = 0, paused = 0, done = 0;
    for (auto& e : m_rows)
    {
        const auto& row = e.data;
        const bool show = matches(row);
        e.item->setHidden(!show);
        visible += show;
        if (show && row.state != "canceled")
        {
            ++counted;
            active += running(row.state);
            queued += row.state == "queued";
            failed += row.state == "failed";
            paused += row.state == "paused";
            const bool complete = row.state == "succeeded" || row.state == "pending_review";
            done += complete;
            progress += complete ? 1.0 : qBound(0.,row.fraction,.99);
        }
        if (e.speed > 0 && m_clock.elapsed()-e.sampled > 4000)
        {
            e.speed = 0;
            paintEntry(e);
        }
    }
    for (int i=0;i<m_filters.size();++i) m_filters[i]->setChecked(i==m_filter);
    const auto percent = counted ? int(progress*100/counted) : 0;
    m_overall->setVisible(counted>0);
    m_overall->setValue(percent);
    m_overall->setToolTip(tr("当前筛选范围内各任务的平均进度，已取消的任务不计入"));
    m_summary->setText(counted ? tr("总进度 %1%    传输中 %2    排队 %3    暂停 %4    失败 %5    完成 %6")
                       .arg(percent).arg(active).arg(queued).arg(paused).arg(failed).arg(done)
                       : tr("在这里管理音乐下载和上传"));
    m_empty->setText(m_rows.isEmpty() ? tr("暂时没有传输任务\n\n从歌单下载音乐，或上传本机的音频文件")
                                       : tr("没有符合当前筛选条件的任务"));
    m_empty->setVisible(!visible);
    m_list->setVisible(visible);
    if (active && !m_refresh->isActive()) m_refresh->start(1000);
}

void DownloadPage::request(const QString& id, const QString& action)
{
    const auto row = m_rows.value(id).data;
    if (row.id.isEmpty()) return;
    if (action == "folder") emit openDirectoryRequested(QFileInfo(row.path).absolutePath());
    else emit actionRequested(id,row.upload,action);
}

void DownloadPage::runBatch(const QString& action)
{
    QStringList ids;
    for (int i=0;i<m_list->count();++i)
    {
        auto* item = m_list->item(i);
        if (item->isHidden()) continue;
        const auto id = item->data(Identifier).toString();
        const auto state = m_rows.value(id).data.state;
        if (action == verb(state) || (action == "cancel" && state != "failed" && item->data(CanCancel).toBool())
            || (action == "clear" && verb(state) == "folder")) ids.append(id);
    }
    if (ids.isEmpty()) return showNotice(tr("当前列表没有适用的任务"));
    if (action == "cancel" && !MusicFeedback::confirm(this,tr("取消传输"),
        tr("取消当前列表的 %1 个传输中、排队或暂停任务？").arg(ids.size()),tr("取消传输"),true)) return;
    for (const auto& id : ids) request(id,action);
    refresh();
}

void DownloadPage::setDownloadDirectory(const QString& directory)
{
    m_directory = directory;
    m_folder->setToolTip(QDir::toNativeSeparators(directory));
    m_folder->setEnabled(!directory.isEmpty());
}

void DownloadPage::showNotice(const QString& message)
{
    m_notice->setText(message);
    m_notice->show();
    QTimer::singleShot(6000,this,[this,message]{
        if (m_notice->text()==message) m_notice->hide();
    });
}

void DownloadPage::selectFiles(bool directory)
{
    const auto filters = MusicUploadPolicy{}.nameFilters();
    if (!directory)
    {
        const auto files = QFileDialog::getOpenFileNames(this,tr("上传音乐"),{},
                                                    tr("音频文件 (%1)").arg(filters.join(' ')));
        if (!files.isEmpty()) emit uploadRequested(files);
        return;
    }
    const auto path = QFileDialog::getExistingDirectory(this,tr("上传文件夹及子目录"));
    if (path.isEmpty()) return;
    showNotice(tr("正在查找音频文件…"));
    auto paths = std::make_shared<QStringList>();
    auto* worker = QThread::create([paths,path,filters]{
        QDirIterator it(path,filters,QDir::Files | QDir::Readable | QDir::NoSymLinks,QDirIterator::Subdirectories);
        while (it.hasNext()) paths->append(it.next());
        paths->sort(Qt::CaseInsensitive);
    });
    connect(worker,&QThread::finished,worker,&QObject::deleteLater);
    connect(worker,&QThread::finished,this,[this,paths]{
        if (paths->isEmpty()) return showNotice(tr("此目录没有支持的音频文件"));
        if (MusicFeedback::confirm(this,tr("上传文件夹"),
            tr("共找到 %1 个音频文件，确认加入上传队列？\n实际接收数量受服务器每日配额限制。")
                .arg(paths->size()),tr("加入上传队列"))) emit uploadRequested(*paths);
    });
    worker->start();
}

void DownloadPage::applySettings()
{
    emit limitsChanged(m_downloads,m_uploads,m_downloadKiB,m_uploadKiB);
}

void DownloadPage::settingsDialog()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("传输设置"));
    auto* form = new QFormLayout(&dialog);
    auto field = [&](QString label,int value,bool limit = false) {
        auto* spin = new QSpinBox(&dialog);
        spin->setRange(limit?0:1,limit?102400:6);
        if (limit)
        {
            spin->setSuffix(" KiB/s");
            spin->setSpecialValueText(tr("不限速"));
        }
        spin->setValue(value);
        form->addRow(label,spin);
        return spin;
    };
    auto* downloads = field(tr("并行下载任务"),m_downloads);
    auto* uploads = field(tr("并行上传任务"),m_uploads);
    auto* down = field(tr("后台下载平均限速"),m_downloadKiB,true);
    auto* up = field(tr("单个文件上传限速"),m_uploadKiB,true);
    form->addRow(new QLabel(tr("播放请求优先。下载按分块调速，瞬时速度可能较高。\n新版服务器支持分块续传，旧版服务器会重新发送文件。"),&dialog));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    form->addRow(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    auto settings = transferSettings();
    settings.setValue("transfer/downloads",m_downloads = downloads->value());
    settings.setValue("transfer/uploads",m_uploads = uploads->value());
    settings.setValue("transfer/downloadKiB",m_downloadKiB = down->value());
    settings.setValue("transfer/uploadKiB",m_uploadKiB = up->value());
    applySettings();
}

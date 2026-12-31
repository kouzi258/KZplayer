#include "mvcatalogwidget.h"
#include "widgets/elidedlabel.h"
#include "widgets/pagetransitioncontroller.h"
#include <QComboBox>
#include <QCompleter>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStackedLayout>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

namespace {
enum Data { Title = Qt::UserRole + 1, Audio, Source, Search, Origin };
enum class Location { Local, Server, Web, Missing };

QColor tint(QColor color, int alpha)
{
    color.setAlpha(alpha);
    return color;
}

class MvRow final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override
    {
        return {100, qMax(76, option.fontMetrics.height() * 2 + 30)};
    }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& i) const override
    {
        const QRect bounds = option.rect.adjusted(2, 2, -2, -2);
        const bool selected = option.state & QStyle::State_Selected;
        const bool hover = option.state & QStyle::State_MouseOver;
        const auto ink = option.palette.color(QPalette::Text);
        const auto accent = option.palette.color(QPalette::Highlight);
        const auto origin = Location(i.data(Origin).toInt());
        const bool dark = option.palette.color(QPalette::Base).lightness() < 136;
        const auto color = [&] {
            switch (origin) {
            case Location::Local:
                return dark ? QColor("#8cd5bd") : QColor("#206d61");
            case Location::Server:
                return dark ? QColor("#a5c8ff") : QColor("#395d9e");
            case Location::Web:
                return dark ? QColor("#efb98b") : QColor("#9a5025");
            default:
                return tint(ink, 155);
            }
        }();
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        p->setClipRect(option.rect);
        p->setPen(selected ? QPen(tint(accent, 78), 1.) : QPen(Qt::NoPen));
        p->setBrush(tint(selected ? accent : ink, selected ? 27 : hover ? 17 : 0));
        p->drawRoundedRect(bounds, 12, 12);
        const int y = bounds.center().y();
        const bool compact = bounds.width() < 410;
        const QRectF film(bounds.left() + 14, y - 20, compact ? 48 : 64, 40);
        QLinearGradient tinting(film.topLeft(), film.bottomRight());
        tinting.setColorAt(0., color.lighter(122));
        tinting.setColorAt(1., color.darker(119));
        p->setPen(Qt::NoPen);
        p->setBrush(tinting);
        p->drawRoundedRect(film, 7, 7);
        QColor paper = dark ? QColor("#142735") : QColor("#fff9ef");
        p->setBrush(tint(paper, 138));
        for (int k = 0; k < (compact ? 5 : 7); ++k) {
            const qreal x = film.x() + 6 + 8 * k;
            p->drawRoundedRect(QRectF(x, film.top() + 4, 4, 2.5), .9, .9);
            p->drawRoundedRect(QRectF(x, film.bottom() - 6.5, 4, 2.5), .9, .9);
        }
        p->setBrush(paper);
        p->setPen(QPen(paper, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QPointF c = film.center();
        p->drawPolygon(QPolygonF{c + QPointF(-4, -6), c + QPointF(6, 0), c + QPointF(-4, 6)});
        const auto source = i.data(Source).toString();
        auto f = option.font;
        f.setPixelSize(13);
        p->setFont(f);
        const int width = p->fontMetrics().horizontalAdvance(source) + 22;
        const QRect badge(bounds.right() - width - 16, y - 12, width, 25);
        p->setPen(Qt::NoPen);
        p->setBrush(tint(color, dark ? 36 : 24));
        p->drawRoundedRect(badge, 12, 12);
        p->setPen(color);
        p->drawText(badge, Qt::AlignCenter, source);
        const int x = film.right() + 14;
        const auto span = qMax(1, badge.x() - x - 9);
        p->setPen(tint(ink, 180));
        p->drawText(QRect(x, y + 1, span, 23), Qt::AlignLeft | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(i.data(Audio).toString(), Qt::ElideRight, span));
        p->setPen(selected ? accent : ink);
        f.setPixelSize(16);
        f.setWeight(QFont::DemiBold);
        p->setFont(f);
        p->drawText(QRect(x, y - 24, span, 24), Qt::AlignLeft | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(i.data(Title).toString(), Qt::ElideRight, span));
        p->restore();
    }
};
}

MvCatalogWidget::MvCatalogWidget(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("mvCatalog"));
    setProperty("motionBoundary", true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 12, 0, 0);
    layout->setSpacing(12);
    auto* header = new QHBoxLayout;
    m_search = new QLineEdit(this);
    m_search->setObjectName(QStringLiteral("mvCatalogSearch"));
    m_search->setAccessibleName(tr("搜索 MV 视频库"));
    m_search->setPlaceholderText(tr("搜索视频、歌曲、歌手或来源"));
    m_search->setClearButtonEnabled(true);
    m_scan = new QPushButton(tr("重新扫描"), this);
    m_scan->setObjectName(QStringLiteral("mvCatalogScan"));
    m_add = new QPushButton(tr("添加 MV"), this);
    m_add->setObjectName(QStringLiteral("mvCatalogAdd"));
    m_add->setToolTip(tr("添加本地或在线视频，关联曲库歌曲"));
    header->addWidget(m_search, 1);
    header->addWidget(m_scan);
    header->addWidget(m_add);
    layout->addLayout(header);

    m_pages = new QStackedLayout;
    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("mvCatalogList"));
    m_list->setAccessibleName(tr("视频列表"));
    m_list->setMinimumHeight(80);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setUniformItemSizes(true);
    m_list->setMouseTracking(true);
    m_list->setItemDelegate(new MvRow(m_list));
    m_pages->addWidget(m_list);
    m_empty = new QLabel(this);
    m_empty->setObjectName(QStringLiteral("mvCatalogEmpty"));
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setProperty("textRole", QStringLiteral("secondary"));
    m_empty->setTextFormat(Qt::PlainText);
    m_empty->setWordWrap(true);
    m_pages->addWidget(m_empty);
    layout->addLayout(m_pages, 1);
    auto* footer = new QHBoxLayout;
    m_hint = new ElidedLabel(this);
    m_hint->setObjectName(QStringLiteral("mvCatalogStatus"));
    m_hint->setTextFormat(Qt::PlainText);
    m_hint->setProperty("textRole", QStringLiteral("secondary"));
    m_edit = new QPushButton(tr("编辑绑定"), this);
    m_edit->setObjectName(QStringLiteral("mvCatalogEdit"));
    m_play = new QPushButton(tr("播放选中"), this);
    m_play->setObjectName(QStringLiteral("mvCatalogPlay"));
    m_play->setProperty("primary", true);
    m_cancel = new QPushButton(tr("取消打开"), this);
    m_cancel->setObjectName(QStringLiteral("mvCatalogCancel"));
    footer->addWidget(m_hint, 1);
    footer->addWidget(m_edit);
    footer->addWidget(m_play);
    footer->addWidget(m_cancel);
    layout->addLayout(footer);
    PageTransitionController::watch(this);
    connect(m_search, &QLineEdit::textChanged, this, &MvCatalogWidget::filter);
    connect(m_search, &QLineEdit::returnPressed, this, &MvCatalogWidget::playSelected);
    connect(m_scan, &QPushButton::clicked, this, [this] {
        if (auto* service = library())
            service->requestScan();
    });
    connect(m_play, &QPushButton::clicked, this, &MvCatalogWidget::playSelected);
    connect(m_cancel, &QPushButton::clicked, this, [this] { cancelResolution(); });
    connect(m_list, &QListWidget::itemActivated, this, [this] { playSelected(); });
    connect(m_list, &QListWidget::currentRowChanged, this, &MvCatalogWidget::updateActions);
    connect(m_edit, &QPushButton::clicked, this, [this] { editSelected(false); });
    connect(m_add, &QPushButton::clicked, this, [this] { editSelected(true); });
    updateActions();
    hide();
}

MvCatalogWidget::~MvCatalogWidget()
{
    disconnect(m_disconnect);
    disconnect(m_observation);
    cancelResolution();
}

IMvLibraryService* MvCatalogWidget::library() const
{
    return m_library ? qobject_cast<IMvLibraryService*>(m_library.data()) : nullptr;
}

void MvCatalogWidget::setLibrary(QObject* capability)
{
    cancelResolution();
    disconnect(m_observation);
    disconnect(m_disconnect);
    m_library = capability;
    if (auto* service = library()) {
        m_observation = service->observe(this, [this] { refresh(); });
        m_disconnect = connect(capability, &QObject::destroyed, this, [this] { setLibrary(nullptr); });
    }
    refresh();
    setVisible(library() != nullptr);
}

int MvCatalogWidget::selectedRow() const
{
    const int row = m_list->currentRow();
    return row >= 0 && row < m_videos.size() && !m_list->isRowHidden(row) ? row : -1;
}

void MvCatalogWidget::updateActions()
{
    const auto* service = library();
    const int row = selectedRow();
    const bool selected = service && row >= 0;
    // A reply can arrive after a filter, a rescan, or keyboard navigation.
    // Keep it only while the same video is still selected and visible.
    if (m_resolving && (!selected || m_pendingId != m_videos[row].mvId)) {
        cancelResolution();
        return;
    }
    const bool writable = service && service->writable();
    m_scan->setEnabled(service != nullptr);
    m_edit->setEnabled(selected && writable && !m_resolving);
    m_add->setEnabled(writable);
    m_play->setEnabled(selected && !m_resolving);
    m_play->setVisible(!m_resolving);
    m_cancel->setVisible(m_resolving);
}

void MvCatalogWidget::showHint(const QString& message)
{
    m_hint->setText(message);
    m_hint->setToolTip(message.toHtmlEscaped());
}

void MvCatalogWidget::refresh()
{
    const auto* service = library();
    const int row = selectedRow();
    const QString selected = row >= 0 ? m_videos[row].mvId : QString();
    const int scroll = m_list->verticalScrollBar()->value();
    m_error.clear();
    m_videos = service ? service->videos(&m_error) : QList<MvVideo>{};
    QHash<QString, QString> audio;
    for (const auto& video : std::as_const(m_videos))
        if (!video.audioAssetId.isEmpty())
            audio.insert(video.audioAssetId, tr("已绑定歌曲"));
    if (service && !audio.isEmpty()) {
        for (const auto& track : service->audioChoices()) {
            auto found = audio.find(track.assetId);
            if (found != audio.end())
                found.value() =
                    track.artist.isEmpty() ? track.title : track.title + QStringLiteral(" · ") + track.artist;
        }
    }
    m_scan->setToolTip(service ? tr("扫描 %1").arg(service->videoDirectory()).toHtmlEscaped() : QString());
    const QSignalBlocker block(m_list);
    m_list->clear();
    for (const auto& video : std::as_const(m_videos)) {
        const auto origin = video.localAvailable               ? Location::Local
                            : service->serverVideo(video.mvId) ? Location::Server
                            : !video.webUrl.isEmpty()          ? Location::Web
                                                               : Location::Missing;
        const QString source = origin == Location::Local    ? tr("本地")
                               : origin == Location::Server ? tr("服务器")
                               : origin == Location::Web    ? tr("在线")
                                                            : tr("文件缺失");
        const QString song = audio.value(video.audioAssetId, tr("未绑定歌曲"));
        const auto title = video.title.isEmpty() ? tr("未命名 MV") : video.title;
        auto* item =
            new QListWidgetItem(title + QStringLiteral("\n") + song + QStringLiteral(" · ") + source, m_list);
        item->setData(Title, title);
        item->setData(Audio, song);
        item->setData(Source, source);
        item->setData(Origin, int(origin));
        item->setData(Search, item->text().simplified().toCaseFolded());
        item->setToolTip(item->text().toHtmlEscaped());
        if (!selected.isEmpty() && selected == video.mvId)
            m_list->setCurrentItem(item);
    }
    filter();
    if (selectedRow() >= 0 && m_videos[selectedRow()].mvId == selected) {
        m_list->verticalScrollBar()->setValue(scroll);
        m_list->scrollToItem(m_list->currentItem());
    }
}

void MvCatalogWidget::filter()
{
    const auto query = m_search->text().simplified().toCaseFolded();
    const auto terms = query.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const QSignalBlocker block(m_list);
    int first = -1, count = 0;
    for (int row = 0; row < m_list->count(); ++row) {
        const auto* item = m_list->item(row);
        const auto value = item->data(Search).toString();
        const bool match = std::all_of(terms.cbegin(), terms.cend(),
                                       [&value](const QString& term) { return value.contains(term); });
        if (m_list->isRowHidden(row) == match)
            m_list->setRowHidden(row, !match);
        if (!match)
            continue;
        if (first < 0)
            first = row;
        ++count;
    }
    if (selectedRow() < 0)
        m_list->setCurrentRow(first);
    m_pages->setCurrentWidget(count ? static_cast<QWidget*>(m_list) : m_empty);
    m_empty->setText(query.isEmpty() ? tr("视频库里还没有 MV\n添加本地或在线视频，或重新扫描视频目录")
                                     : tr("没有找到匹配的 MV\n换个关键词，或清空搜索查看全部"));
    m_summary = !m_error.isEmpty() ? m_error
                : query.isEmpty()  ? tr("共 %1 个 MV  ·  双击或按回车播放").arg(count)
                                   : tr("找到 %1 个 MV，共 %2 个").arg(count).arg(m_videos.size());
    if (!m_resolving)
        showHint(m_summary);
    updateActions();
}

void MvCatalogWidget::playSelected()
{
    auto* service = library();
    const int row = selectedRow();
    if (!service || row < 0 || m_resolving)
        return;
    const auto generation = ++m_generation;
    const auto id = m_videos[row].mvId;
    m_pendingId = id;
    m_resolvedTitle = m_videos[row].title;
    m_resolving = true;
    updateActions();
    showHint(tr("正在打开 %1…").arg(m_resolvedTitle));
    emit resolutionChanged();
    if (generation != m_generation || !m_library)
        return;
    service->resolveVideo(id, this, [this, generation](const QUrl& source, const QString& error) {
        if (generation != m_generation)
            return;
        m_resolving = false;
        m_pendingId.clear();
        updateActions();
        emit resolutionChanged();
        if (generation != m_generation)
            return;
        if (!error.isEmpty() || source.isEmpty()) {
            showHint(error.isEmpty() ? tr("无法找到视频，请检查绑定。") : error);
            return;
        }
        showHint(m_summary);
        emit sourceRequested(source);
    });
}

void MvCatalogWidget::cancelResolution(bool all)
{
    const bool wasResolving = m_resolving;
    ++m_generation;
    m_resolving = false;
    m_pendingId.clear();
    if (auto* service = library())
        service->cancelVideoResolution(all ? nullptr : this);
    if (wasResolving) {
        updateActions();
        showHint(m_summary);
        emit resolutionChanged();
    }
}

void MvCatalogWidget::editSelected(bool create)
{
    auto* service = library();
    const int row = selectedRow();
    if (!service || !service->writable() || (!create && row < 0))
        return;
    const MvVideo original = create ? MvVideo{} : m_videos[row];
    const bool remote = !create && service->serverVideo(original.mvId);
    auto* dialog = new QDialog(this);
    dialog->setObjectName(QStringLiteral("mvBindingDialog"));
    dialog->setProperty("motionBoundary", true);
    PageTransitionController::watch(dialog);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(create ? tr("添加 MV") : tr("编辑 MV 绑定"));
    auto* layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(15);
    auto* heading = new QLabel(dialog->windowTitle(), dialog);
    heading->setProperty("textRole", QStringLiteral("title"));
    layout->addWidget(heading);
    auto* form = new QFormLayout;
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(11);
    form->setRowWrapPolicy(QFormLayout::DontWrapRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* title = new QLineEdit(original.title, dialog);
    title->setObjectName(QStringLiteral("mvBindingTitle"));
    title->setPlaceholderText(tr("选择本地文件后可自动填入名称"));
    auto* audio = new QComboBox(dialog);
    audio->setObjectName(QStringLiteral("mvBindingAudio"));
    audio->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    audio->setMinimumContentsLength(8);
    audio->addItem(tr("暂不绑定歌曲"), QString());
    for (const auto& track : service->audioChoices())
        audio->addItem(track.artist.isEmpty() ? track.title
                                              : track.title + QStringLiteral(" · ") + track.artist,
                       track.assetId);
    int initial = audio->findData(original.audioAssetId);
    if (initial < 0 && !original.audioAssetId.isEmpty()) {
        initial = audio->count();
        audio->addItem(tr("原绑定歌曲（暂不可用）"), original.audioAssetId);
    }
    audio->setEditable(true);
    audio->setInsertPolicy(QComboBox::NoInsert);
    audio->setCurrentIndex(qMax(0, initial));
    audio->lineEdit()->setClearButtonEnabled(true);
    audio->lineEdit()->setPlaceholderText(tr("输入歌名或歌手，再从列表选择"));
    audio->setToolTip(tr("按歌名或歌手搜索，从结果中选定一首歌"));
    audio->completer()->setCompletionMode(QCompleter::PopupCompletion);
    audio->completer()->setCaseSensitivity(Qt::CaseInsensitive);
    audio->completer()->setFilterMode(Qt::MatchContains);
    audio->completer()->setMaxVisibleItems(8);
    auto* local = new QLineEdit(original.localUrl.toLocalFile(), dialog);
    local->setObjectName(QStringLiteral("mvBindingLocal"));
    local->setPlaceholderText(tr("本地文件路径"));
    local->setClearButtonEnabled(true);
    auto* browse = new QPushButton(tr("选择文件"), dialog);
    auto* localRow = new QHBoxLayout;
    localRow->addWidget(local, 1);
    localRow->addWidget(browse);
    auto* web = new QLineEdit(remote ? QString() : original.webUrl.toString(QUrl::FullyEncoded), dialog);
    web->setObjectName(QStringLiteral("mvBindingWeb"));
    web->setClearButtonEnabled(true);
    web->setPlaceholderText(remote ? tr("已由服务器提供，可填写其他视频地址") : tr("粘贴视频直链或直播地址"));
    auto* message = new QLabel(dialog);
    message->setObjectName(QStringLiteral("mvBindingMessage"));
    message->setTextFormat(Qt::PlainText);
    message->setWordWrap(true);
    message->setProperty("textRole", QStringLiteral("secondary"));
    message->setText(remote ? tr("服务器条目由服务器维护。选择本地文件或填入新地址，可保存到本机。")
                            : tr("本地文件和在线地址至少填一项。播放时优先使用本地文件。"));
    form->addRow(tr("视频名称"), title);
    form->addRow(tr("绑定歌曲"), audio);
    form->addRow(tr("本地文件"), localRow);
    form->addRow(tr("在线地址"), web);
    layout->addLayout(form);
    layout->addWidget(message);
    layout->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, dialog);
    layout->addWidget(buttons);
    buttons->button(QDialogButtonBox::Save)->setText(tr("保存"));
    buttons->button(QDialogButtonBox::Save)->setProperty("primary", true);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    connect(browse, &QPushButton::clicked, dialog, [dialog, local, title] {
        auto* chooser = new QFileDialog(dialog, tr("选择本地 MV"));
        chooser->setAttribute(Qt::WA_DeleteOnClose);
        chooser->setOption(QFileDialog::DontUseNativeDialog);
        chooser->setFileMode(QFileDialog::ExistingFile);
        chooser->setNameFilters(
            {tr("视频 (*.mp4 *.mkv *.avi *.mov *.flv *.webm *.wmv *.ts *.m4v *.mpeg *.mpg *.m3u8)"),
             tr("所有文件 (*)")});
        connect(chooser, &QFileDialog::fileSelected, local, [local, title](const QString& path) {
            local->setText(path);
            if (title->text().trimmed().isEmpty())
                title->setText(QFileInfo(path).completeBaseName());
        });
        chooser->open();
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog,
            [this, dialog, original, title, audio, local, web, message, context = m_library] {
                auto* service = library();
                if (!context || context != m_library || !service || !service->writable()) {
                    message->setText(tr("视频库已切换或无法写入，请关闭窗口后重试。"));
                    return;
                }
                if (audio->currentIndex() < 0 ||
                    audio->currentText() != audio->itemText(audio->currentIndex())) {
                    message->setText(tr("请从搜索结果中选定一首歌，或选择“暂不绑定歌曲”。"));
                    audio->setFocus();
                    return;
                }
                const auto path = local->text().trimmed();
                const auto address = web->text().trimmed();
                if (path.isEmpty() && address.isEmpty()) {
                    message->setText(tr("请选择本地视频，或填入在线地址。"));
                    local->setFocus();
                    return;
                }
                MvVideo video = original;
                video.title = title->text().trimmed();
                video.audioAssetId = audio->currentData().toString();
                video.localUrl = path.isEmpty() ? QUrl()
                                 : path.startsWith("file:", Qt::CaseInsensitive)
                                     ? QUrl(path)
                                     : QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath());
                video.webUrl = QUrl(address, QUrl::StrictMode);
                if (!address.isEmpty() && (!video.webUrl.isValid() || video.webUrl.host().isEmpty())) {
                    message->setText(tr("请检查在线地址中的协议和服务器名称。"));
                    web->setFocus();
                    return;
                }
                QString reason;
                if (!service->saveBinding(video, &reason)) {
                    message->setText(reason);
                    return;
                }
                dialog->accept();
            });
    dialog->resize(590, 370);
    dialog->open();
}

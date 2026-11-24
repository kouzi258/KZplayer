#include "mvcatalogwidget.h"
#include "widgets/pagetransitioncontroller.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

MvCatalogWidget::MvCatalogWidget(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("mvCatalog"));
    setProperty("motionBoundary", true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(18);
    auto* actions = new QHBoxLayout;
    auto* title = new QLabel(QStringLiteral("MV 视频库"), this);
    title->setProperty("textRole", QStringLiteral("title"));
    actions->addWidget(title);
    actions->addStretch();
    auto* refreshButton = new QPushButton(QStringLiteral("重新扫描"), this);
    auto* play = new QPushButton(QStringLiteral("播放选中"), this);
    play->setObjectName(QStringLiteral("mvCatalogPlay"));
    m_edit = new QPushButton(QStringLiteral("编辑绑定"), this);
    m_add = new QPushButton(QStringLiteral("添加 Web / 本地 MV"), this);
    m_add->setObjectName(QStringLiteral("mvCatalogAdd"));
    actions->addWidget(refreshButton); actions->addWidget(m_add);
    layout->addLayout(actions);
    auto* selectionActions = new QHBoxLayout;
    play->setProperty("primary", true);
    selectionActions->addWidget(play);
    selectionActions->addWidget(m_edit);
    selectionActions->addStretch();
    layout->addLayout(selectionActions);
    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("mvCatalogList"));
    m_list->setMinimumHeight(80);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setSpacing(4);
    layout->addWidget(m_list, 1);
    m_hint = new QLabel(this); m_hint->setTextFormat(Qt::PlainText); m_hint->setWordWrap(true);
    layout->addWidget(m_hint);
    m_hint->setProperty("textRole", QStringLiteral("secondary"));
    PageTransitionController::watch(this);
    connect(refreshButton, &QPushButton::clicked, this, [this] { if (auto* service = library()) service->requestScan(); });
    connect(play, &QPushButton::clicked, this, &MvCatalogWidget::playSelected);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this] { playSelected(); });
    connect(m_edit, &QPushButton::clicked, this, [this] { editSelected(false); });
    connect(m_add, &QPushButton::clicked, this, [this] { editSelected(true); });
    hide();
}
MvCatalogWidget::~MvCatalogWidget() { cancelResolution(); disconnect(m_observation); }
IMvLibraryService* MvCatalogWidget::library() const { return m_library ? qobject_cast<IMvLibraryService*>(m_library.data()) : nullptr; }
void MvCatalogWidget::setLibrary(QObject* capability) {
    cancelResolution();
    disconnect(m_observation);
    m_library = capability;
    if (auto* service = library()) m_observation = service->observe(this, [this] { refresh(); });
    refresh();
    setVisible(library() != nullptr);
}
void MvCatalogWidget::refresh() {
    auto* service = library(); if (!service) return;
    const int row = m_list->currentRow();
    const QString selected = row >= 0 && row < m_videos.size() ? m_videos[row].mvId : QString();
    QString error;
    m_videos = service->videos(&error);
    QHash<QString, QString> audio;
    for (const auto& track : service->audioChoices()) audio.insert(track.assetId, track.title + " · " + track.artist);
    m_list->clear();
    for (const auto& video : m_videos) {
        const QString source = video.localAvailable ? QStringLiteral("本地")
            : service->serverVideo(video.mvId) ? QStringLiteral("服务器")
            : !video.webUrl.isEmpty() ? QStringLiteral("Web") : QStringLiteral("本地缺失");
        auto* item = new QListWidgetItem(QStringLiteral("%1\n%2  ·  %3").arg(video.title, source,
            video.audioAssetId.isEmpty() ? QStringLiteral("未绑定音频") : audio.value(video.audioAssetId, QStringLiteral("已绑定音频"))), m_list);
        item->setSizeHint(QSize(0, 64));
        item->setToolTip(item->text());
        if (video.mvId == selected) m_list->setCurrentItem(item);
    }
    if (m_list->currentRow() < 0 && m_list->count()) m_list->setCurrentRow(0);
    m_edit->setEnabled(service->writable()); m_add->setEnabled(service->writable());
    m_hint->setText(error.isEmpty() ? QStringLiteral("%1  ·  %2 个 MV；双击播放，按名称自动绑定音频。").arg(service->videoDirectory()).arg(m_videos.size()) : error);
}
void MvCatalogWidget::playSelected() {
    const int row = m_list->currentRow();
    if (row < 0 || row >= m_videos.size()) return;
    auto* service = library(); if (!service) return;
    cancelResolution();
    const auto generation = ++m_generation;
    m_resolvedTitle = m_videos[row].title;
    m_resolving = true;
    emit resolutionChanged();
    m_hint->setText(QStringLiteral("正在打开 MV，本地文件优先…"));
    service->resolveVideo(m_videos[row].mvId, this, [this, generation](const QUrl& source, const QString& error) {
        if (generation != m_generation) return;
        m_resolving = false;
        emit resolutionChanged();
        if (!error.isEmpty() || source.isEmpty()) { m_hint->setText(error.isEmpty() ? QStringLiteral("MV 不可用。") : error); return; }
        emit sourceRequested(source);
    });
}
void MvCatalogWidget::cancelResolution(bool all) {
    const bool wasResolving = m_resolving;
    ++m_generation; m_resolving = false;
    if (auto* service = library()) service->cancelVideoResolution(all ? nullptr : this);
    if (wasResolving) emit resolutionChanged();
}
void MvCatalogWidget::editSelected(bool create) {
    auto* service = library(); if (!service || !service->writable()) return;
    const int row = m_list->currentRow();
    if (!create && (row < 0 || row >= m_videos.size())) return;
    const MvVideo original = create ? MvVideo{} : m_videos[row];
    auto* dialog = new QDialog(this);
    dialog->setObjectName(QStringLiteral("mvBindingDialog"));
    dialog->setProperty("motionBoundary", true);
    PageTransitionController::watch(dialog);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(QStringLiteral("绑定 MV 与音频")); dialog->resize(620,320);
    auto* form = new QFormLayout(dialog);
    form->setContentsMargins(20,20,20,20);
    form->setSpacing(10);
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* title = new QLineEdit(original.title, dialog);
    title->setObjectName(QStringLiteral("mvBindingTitle"));
    auto* audio = new QComboBox(dialog); audio->addItem(QStringLiteral("暂不绑定音频"), QString());
    for (const auto& track : service->audioChoices()) audio->addItem(track.title + " · " + track.artist, track.assetId);
    audio->setCurrentIndex(qMax(0, audio->findData(original.audioAssetId)));
    auto* local = new QLineEdit(original.localUrl.toLocalFile(), dialog);
    local->setObjectName(QStringLiteral("mvBindingLocal"));
    local->setPlaceholderText(QStringLiteral("本地文件完整路径，可留空"));
    auto* browse = new QPushButton(QStringLiteral("选择文件"), dialog);
    auto* localRow = new QHBoxLayout; localRow->addWidget(local); localRow->addWidget(browse);
    auto* web = new QLineEdit(original.webUrl.toString(QUrl::FullyEncoded), dialog);
    web->setObjectName(QStringLiteral("mvBindingWeb"));
    web->setPlaceholderText(QStringLiteral("https://服务器/video.mp4，可留空"));
    auto* error = new QLabel(dialog); error->setTextFormat(Qt::PlainText); error->setWordWrap(true);
    form->addRow(QStringLiteral("名称"), title); form->addRow(QStringLiteral("绑定音频"), audio);
    form->addRow(QStringLiteral("本地视频"), localRow); form->addRow(QStringLiteral("在线视频地址"), web);
    form->addRow(error);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, dialog); form->addRow(buttons);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("保存"));
    buttons->button(QDialogButtonBox::Save)->setProperty("primary",true);
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(browse, &QPushButton::clicked, dialog, [dialog, local] {
        auto* chooser = new QFileDialog(dialog, QStringLiteral("选择本地 MV"));
        chooser->setAttribute(Qt::WA_DeleteOnClose); chooser->setOption(QFileDialog::DontUseNativeDialog);
        chooser->setFileMode(QFileDialog::ExistingFile);
        connect(chooser, &QFileDialog::fileSelected, local, &QLineEdit::setText); chooser->open();
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [this, dialog, original, title, audio, local, web, error] {
        auto* service = library(); if (!service) return;
        MvVideo video = original; video.title = title->text().trimmed(); video.audioAssetId = audio->currentData().toString();
        const QString path = local->text().trimmed();
        video.localUrl = path.isEmpty() ? QUrl() : path.startsWith("file:", Qt::CaseInsensitive) ? QUrl(path) : QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath());
        video.webUrl = QUrl(web->text().trimmed(), QUrl::StrictMode);
        QString reason;
        if (!service->saveBinding(video, &reason)) { error->setText(reason); return; }
        dialog->accept();
    });
    dialog->open();
}

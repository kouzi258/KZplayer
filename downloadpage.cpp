#include "downloadpage.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFrame>
#include <QHBoxLayout>
#include <QFont>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSpacerItem>
#include <QVBoxLayout>
#include <QUrl>

namespace
{
QString formatBytes(qint64 bytes)
{
    if (bytes < 1024)
    {
        return QString::number(bytes) + " B";
    }
    if (bytes < 1024 * 1024)
    {
        return QString::number(bytes / 1024.0, 'f', 1) + " KB";
    }
    if (bytes < 1024LL * 1024LL * 1024LL)
    {
        return QString::number(bytes / 1024.0 / 1024.0, 'f', 1) + " MB";
    }
    return QString::number(bytes / 1024.0 / 1024.0 / 1024.0, 'f', 2) + " GB";
}
}

DownloadPage::DownloadPage(QWidget* parent)
    : QWidget(parent)
    , titleLabel(nullptr)
    , summaryLabel(nullptr)
    , directoryLabel(nullptr)
    , emptyLabel(nullptr)
    , backButton(nullptr)
    , openDirButton(nullptr)
    , listContainer(nullptr)
    , tasksLayout(nullptr)
{
    setObjectName("downloadPage");
    setProperty("modulePage", true);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(24, 24, 24, 24);
    rootLayout->setSpacing(16);

    auto* headerCard = new QFrame(this);
    headerCard->setObjectName("downloadHeader");
    auto* headerLayout = new QVBoxLayout(headerCard);
    headerLayout->setContentsMargins(22, 20, 22, 20);
    headerLayout->setSpacing(10);

    titleLabel = new QLabel(tr("下载管理"), headerCard);
    titleLabel->setObjectName("downloadTitle");

    summaryLabel = new QLabel(tr("当前没有下载任务"), headerCard);
    summaryLabel->setObjectName("downloadSummary");

    directoryLabel = new QLabel(tr("下载目录：未设置"), headerCard);
    directoryLabel->setObjectName("downloadDirectory");
    directoryLabel->setWordWrap(true);

    auto* actionRow = new QHBoxLayout;
    actionRow->setSpacing(10);
    backButton = new QPushButton(tr("返回"), headerCard);
    openDirButton = new QPushButton(tr("打开目录"), headerCard);
    backButton->setCursor(Qt::PointingHandCursor);
    openDirButton->setCursor(Qt::PointingHandCursor);
    actionRow->addWidget(backButton);
    actionRow->addWidget(openDirButton);
    actionRow->addStretch();

    headerLayout->addWidget(titleLabel);
    headerLayout->addWidget(summaryLabel);
    headerLayout->addWidget(directoryLabel);
    headerLayout->addLayout(actionRow);

    auto* listCard = new QFrame(this);
    listCard->setObjectName("downloadListCard");
    auto* listCardLayout = new QVBoxLayout(listCard);
    listCardLayout->setContentsMargins(18, 18, 18, 18);
    listCardLayout->setSpacing(12);

    auto* scrollArea = new QScrollArea(listCard);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidgetResizable(true);

    listContainer = new QWidget(scrollArea);
    tasksLayout = new QVBoxLayout(listContainer);
    tasksLayout->setContentsMargins(0, 0, 0, 0);
    tasksLayout->setSpacing(12);

    emptyLabel = new QLabel(tr("暂无下载任务，点击在线音乐的下载按钮后会在这里显示进度。"), listContainer);
    emptyLabel->setObjectName("downloadEmpty");
    emptyLabel->setWordWrap(true);
    emptyLabel->setAlignment(Qt::AlignCenter);
    tasksLayout->addWidget(emptyLabel);
    tasksLayout->addStretch(1);

    scrollArea->setWidget(listContainer);
    listCardLayout->addWidget(scrollArea);

    rootLayout->addWidget(headerCard);
    rootLayout->addWidget(listCard, 1);

    connect(backButton, &QPushButton::clicked, this, &DownloadPage::onBackClicked);
    connect(openDirButton, &QPushButton::clicked, this, &DownloadPage::onOpenDirectoryClicked);
}

void DownloadPage::setDownloadDirectory(const QString& path)
{
    downloadDir = path;
    if (downloadDir.isEmpty())
    {
        directoryLabel->setText(tr("下载目录：未设置"));
    }
    else
    {
        directoryLabel->setText(tr("下载目录：%1").arg(downloadDir));
    }
}

QString DownloadPage::downloadDirectory() const
{
    return downloadDir;
}

void DownloadPage::addOrUpdateTask(const QString& musicId,
                                   const QString& title,
                                   const QString& sourceUrl,
                                   const QString& savePath)
{
    TaskWidgets* widgets = findTaskWidgets(musicId);
    if (!widgets)
    {
        TaskWidgets created = createTaskWidgets(musicId);
        widgets = &taskWidgets[musicId];
        *widgets = created;

        tasksLayout->insertWidget(tasksLayout->count() - 1, widgets->card);
    }

    widgets->titleLabel->setText(title.isEmpty() ? musicId : title);
    widgets->sourceLabel->setText(tr("来源：%1").arg(sourceUrl));
    widgets->pathLabel->setText(tr("保存到：%1").arg(savePath));
    widgets->statusLabel->setText(tr("准备下载"));
    widgets->statusLabel->setProperty("statusState", QStringLiteral("idle"));
    widgets->statusLabel->update();
    widgets->progressBar->setValue(0);
    widgets->progressBar->setFormat(tr("0%"));

    refreshEmptyState();
    refreshSummary();
}

void DownloadPage::updateTaskProgress(const QString& musicId, qint64 bytesReceived, qint64 bytesTotal)
{
    TaskWidgets* widgets = findTaskWidgets(musicId);
    if (!widgets)
    {
        return;
    }

    if (bytesTotal > 0)
    {
        const int percent = static_cast<int>((bytesReceived * 100) / bytesTotal);
        widgets->progressBar->setRange(0, 100);
        widgets->progressBar->setValue(percent);
        widgets->progressBar->setFormat(QString("%1%").arg(percent));
        widgets->statusLabel->setText(tr("下载中：%1 / %2").arg(formatBytes(bytesReceived), formatBytes(bytesTotal)));
    }
    else
    {
        widgets->progressBar->setRange(0, 0);
        widgets->statusLabel->setText(tr("下载中：%1").arg(formatBytes(bytesReceived)));
    }
}

void DownloadPage::updateTaskStatus(const QString& musicId, const QString& statusText)
{
    TaskWidgets* widgets = findTaskWidgets(musicId);
    if (!widgets)
    {
        return;
    }

    widgets->statusLabel->setText(statusText);
}

void DownloadPage::markTaskFinished(const QString& musicId, const QString& statusText)
{
    TaskWidgets* widgets = findTaskWidgets(musicId);
    if (!widgets)
    {
        return;
    }

    widgets->progressBar->setRange(0, 100);
    widgets->progressBar->setValue(100);
    widgets->progressBar->setFormat(tr("100%"));
    widgets->statusLabel->setText(statusText);
    widgets->statusLabel->setProperty("statusState", QStringLiteral("done"));
    widgets->statusLabel->update();
}

void DownloadPage::onBackClicked()
{
    emit backRequested();
}

void DownloadPage::onOpenDirectoryClicked()
{
    if (downloadDir.isEmpty())
    {
        return;
    }

    emit openDirectoryRequested(downloadDir);
}

DownloadPage::TaskWidgets DownloadPage::createTaskWidgets(const QString& musicId)
{
    Q_UNUSED(musicId);

    TaskWidgets widgets;

    auto* card = new QFrame(listContainer);
    card->setObjectName("downloadTaskCard");
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(8);

    auto* title = new QLabel(card);
    title->setObjectName("taskTitle");
    QFont titleFont = title->font();
    titleFont.setPointSize(titleFont.pointSize() + 1);
    titleFont.setBold(true);
    title->setFont(titleFont);

    auto* source = new QLabel(card);
    source->setObjectName("taskSource");
    source->setWordWrap(true);

    auto* path = new QLabel(card);
    path->setObjectName("taskPath");
    path->setWordWrap(true);

    auto* status = new QLabel(card);
    status->setObjectName("taskStatus");
    status->setWordWrap(true);

    auto* progress = new QProgressBar(card);
    progress->setRange(0, 100);
    progress->setValue(0);
    progress->setFormat("0%");

    layout->addWidget(title);
    layout->addWidget(source);
    layout->addWidget(path);
    layout->addWidget(status);
    layout->addWidget(progress);

    widgets.card = card;
    widgets.titleLabel = title;
    widgets.sourceLabel = source;
    widgets.pathLabel = path;
    widgets.statusLabel = status;
    widgets.progressBar = progress;
    return widgets;
}

DownloadPage::TaskWidgets* DownloadPage::findTaskWidgets(const QString& musicId)
{
    auto it = taskWidgets.find(musicId);
    if (it == taskWidgets.end())
    {
        return nullptr;
    }
    return &it.value();
}

void DownloadPage::refreshEmptyState()
{
    const bool hasTasks = !taskWidgets.isEmpty();
    emptyLabel->setVisible(!hasTasks);
}

void DownloadPage::refreshSummary()
{
    if (taskWidgets.isEmpty())
    {
        summaryLabel->setText(tr("当前没有下载任务"));
    }
    else
    {
        summaryLabel->setText(tr("当前共有 %1 个下载任务").arg(taskWidgets.size()));
    }
}

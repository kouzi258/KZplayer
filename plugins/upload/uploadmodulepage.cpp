#include "uploadmodulepage.h"

#include <QDesktopServices>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
QString formatBytes(qint64 bytes)
{
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(bytes / 1024.0 / 1024.0, 0, 'f', 2);
}

QString normalizedExtension(QString extension)
{
    extension = extension.trimmed().toLower();
    if (!extension.isEmpty() && !extension.startsWith('.')) extension.prepend('.');
    return extension;
}

QString stateText(const QString& state)
{
    if (state == QStringLiteral("queued")) return QObject::tr("等待上传");
    if (state == QStringLiteral("uploading")) return QObject::tr("上传中");
    if (state == QStringLiteral("pending_review")) return QObject::tr("已提交，等待审核");
    if (state == QStringLiteral("failed")) return QObject::tr("上传失败");
    if (state == QStringLiteral("canceled")) return QObject::tr("已取消");
    return state.isEmpty() ? QObject::tr("未知状态") : state;
}
}

UploadModulePage::UploadModulePage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("uploadModulePage"));
    setProperty("modulePage", true);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(24, 24, 24, 24);
    rootLayout->setSpacing(16);

    auto* headerCard = new QFrame(this);
    headerCard->setObjectName(QStringLiteral("uploadHeader"));
    auto* headerLayout = new QVBoxLayout(headerCard);
    headerLayout->setContentsMargins(22, 20, 22, 20);
    headerLayout->setSpacing(10);

    auto* titleLabel = new QLabel(tr("音乐上传"), headerCard);
    titleLabel->setObjectName(QStringLiteral("uploadTitle"));
    m_policyLabel = new QLabel(headerCard);
    m_policyLabel->setObjectName(QStringLiteral("uploadQuota"));
    m_policyLabel->setWordWrap(true);
    m_directoryLabel = new QLabel(tr("选择文件后显示来源目录"), headerCard);
    m_directoryLabel->setObjectName(QStringLiteral("uploadDirectory"));
    m_directoryLabel->setWordWrap(true);
    m_validationLabel = new QLabel(headerCard);
    m_validationLabel->setObjectName(QStringLiteral("uploadValidation"));
    m_validationLabel->setWordWrap(true);
    m_validationLabel->hide();

    auto* formLayout = new QFormLayout;
    formLayout->setHorizontalSpacing(12);
    formLayout->setVerticalSpacing(10);
    m_fileEdit = new QLineEdit(headerCard);
    m_fileEdit->setObjectName(QStringLiteral("uploadFilePath"));
    m_fileEdit->setReadOnly(true);
    m_fileEdit->setPlaceholderText(tr("请选择要上传的音乐文件"));
    formLayout->addRow(tr("文件"), m_fileEdit);

    auto* actionRow = new QHBoxLayout;
    actionRow->setSpacing(10);
    auto* chooseButton = new QPushButton(tr("选择文件"), headerCard);
    chooseButton->setObjectName(QStringLiteral("uploadChooseButton"));
    m_uploadButton = new QPushButton(tr("上传"), headerCard);
    m_uploadButton->setObjectName(QStringLiteral("uploadSubmitButton"));
    auto* backButton = new QPushButton(tr("返回"), headerCard);
    backButton->setObjectName(QStringLiteral("uploadBackButton"));
    auto* openFolderButton = new QPushButton(tr("打开目录"), headerCard);
    openFolderButton->setObjectName(QStringLiteral("uploadOpenFolderButton"));
    actionRow->addWidget(chooseButton);
    actionRow->addWidget(m_uploadButton);
    actionRow->addWidget(backButton);
    actionRow->addWidget(openFolderButton);
    actionRow->addStretch();

    headerLayout->addWidget(titleLabel);
    headerLayout->addWidget(m_policyLabel);
    headerLayout->addWidget(m_directoryLabel);
    headerLayout->addLayout(formLayout);
    headerLayout->addWidget(m_validationLabel);
    headerLayout->addLayout(actionRow);

    auto* listCard = new QFrame(this);
    listCard->setObjectName(QStringLiteral("uploadListCard"));
    auto* listLayout = new QVBoxLayout(listCard);
    listLayout->setContentsMargins(18, 18, 18, 18);
    auto* scrollArea = new QScrollArea(listCard);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidgetResizable(true);
    m_tasksContainer = new QWidget(scrollArea);
    m_tasksLayout = new QVBoxLayout(m_tasksContainer);
    m_tasksLayout->setContentsMargins(0, 0, 0, 0);
    m_tasksLayout->setSpacing(12);
    m_emptyLabel = new QLabel(tr("暂无上传任务"), m_tasksContainer);
    m_emptyLabel->setObjectName(QStringLiteral("uploadEmpty"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_tasksLayout->addWidget(m_emptyLabel);
    m_tasksLayout->addStretch(1);
    scrollArea->setWidget(m_tasksContainer);
    listLayout->addWidget(scrollArea);

    rootLayout->addWidget(headerCard);

    m_tagPanel = new QFrame(this);
    m_tagPanel->setObjectName(QStringLiteral("uploadTagPanel"));
    auto* tagLayout = new QVBoxLayout(m_tagPanel);
    tagLayout->setContentsMargins(18, 16, 18, 16);
    tagLayout->setSpacing(8);
    auto* tagTitle = new QLabel(tr("歌曲标签"), m_tagPanel);
    tagTitle->setObjectName(QStringLiteral("uploadTagTitle"));
    tagLayout->addWidget(tagTitle);
    auto* targetRow = new QHBoxLayout;
    m_tagUpload = new QComboBox(m_tagPanel);
    m_tagUpload->setObjectName(QStringLiteral("uploadTagTarget"));
    m_tagSearch = new QLineEdit(m_tagPanel);
    m_tagSearch->setObjectName(QStringLiteral("uploadTagSearch"));
    m_tagSearch->setPlaceholderText(tr("搜索已有标签"));
    auto* searchButton = new QPushButton(tr("搜索"), m_tagPanel);
    searchButton->setObjectName(QStringLiteral("uploadTagSearchButton"));
    m_tagMatches = new QComboBox(m_tagPanel);
    m_tagMatches->setObjectName(QStringLiteral("uploadTagMatches"));
    m_tagMatches->setMinimumWidth(150);
    targetRow->addWidget(m_tagUpload, 1);
    targetRow->addWidget(m_tagSearch, 1);
    targetRow->addWidget(searchButton);
    targetRow->addWidget(m_tagMatches, 1);
    tagLayout->addLayout(targetRow);
    auto* proposalRow = new QHBoxLayout;
    m_tagTitle = new QLineEdit(m_tagPanel);
    m_tagTitle->setObjectName(QStringLiteral("uploadTagProposalTitle"));
    m_tagTitle->setPlaceholderText(tr("选择已有标签或输入新标签"));
    m_tagProminence = new QComboBox(m_tagPanel);
    m_tagProminence->setObjectName(QStringLiteral("uploadTagProminence"));
    m_tagProminence->addItem(tr("隐藏标签"), static_cast<int>(MusicTagProminence::Secondary));
    m_tagProminence->addItem(tr("显著标签"), static_cast<int>(MusicTagProminence::Primary));
    auto* submitTag = new QPushButton(tr("提交审核"), m_tagPanel);
    submitTag->setObjectName(QStringLiteral("uploadTagSubmitButton"));
    proposalRow->addWidget(m_tagTitle, 1);
    proposalRow->addWidget(m_tagProminence);
    proposalRow->addWidget(submitTag);
    tagLayout->addLayout(proposalRow);
    m_tagProposals = new QListWidget(m_tagPanel);
    m_tagProposals->setObjectName(QStringLiteral("uploadTagProposalList"));
    m_tagProposals->setMaximumHeight(96);
    tagLayout->addWidget(m_tagProposals);
    m_tagStatus = new QLabel(m_tagPanel);
    m_tagStatus->setObjectName(QStringLiteral("uploadTagStatus"));
    m_tagStatus->setWordWrap(true);
    tagLayout->addWidget(m_tagStatus);
    m_tagPanel->hide();
    rootLayout->addWidget(m_tagPanel);
    rootLayout->addWidget(listCard, 1);

    connect(chooseButton, &QPushButton::clicked, this, &UploadModulePage::chooseFile);
    connect(m_uploadButton, &QPushButton::clicked, this, &UploadModulePage::startUpload);
    connect(backButton, &QPushButton::clicked, this, &UploadModulePage::backRequested);
    connect(openFolderButton, &QPushButton::clicked, this, &UploadModulePage::openFileFolder);
    connect(searchButton, &QPushButton::clicked, this,
            [this]() { emit tagSearchRequested(m_tagSearch->text().trimmed()); });
    connect(m_tagMatches, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index >= 0) m_tagTitle->setText(m_tagMatches->itemText(index));
    });
    connect(m_tagUpload, &QComboBox::currentIndexChanged, this, [this](int) {
        const QString uploadId = selectedUploadId();
        if (!uploadId.isEmpty()) emit uploadTagProposalsRequested(uploadId);
    });
    connect(submitTag, &QPushButton::clicked, this, [this]() {
        const QString uploadId = selectedUploadId();
        const QString title = m_tagTitle->text().trimmed();
        if (uploadId.isEmpty() || title.isEmpty()) return;
        emit tagProposalRequested(
            uploadId, title,
            static_cast<MusicTagProminence>(m_tagProminence->currentData().toInt()));
    });
    refreshPolicyText();
}

void UploadModulePage::setPolicy(const MusicUploadPolicy& policy)
{
    m_policy = policy;
    refreshPolicyText();
}

void UploadModulePage::setSelectedFile(const QString& filePath)
{
    const QString trimmedPath = filePath.trimmed();
    m_selectedFile = trimmedPath.isEmpty()
        ? QString()
        : QDir::cleanPath(trimmedPath);
    m_fileEdit->setText(m_selectedFile);
    const QFileInfo info(m_selectedFile);
    m_directoryLabel->setText(m_selectedFile.isEmpty()
        ? tr("选择文件后显示来源目录")
        : tr("来源目录：%1").arg(info.absolutePath()));
    m_validationLabel->clear();
    m_validationLabel->hide();
}

bool UploadModulePage::submitSelectedFile(QString* validationError)
{
    const QString error = validateSelectedFile();
    if (validationError) *validationError = error;
    m_validationLabel->setText(error);
    m_validationLabel->setVisible(!error.isEmpty());
    if (!error.isEmpty()) return false;
    emit uploadRequested(m_selectedFile);
    return true;
}

void UploadModulePage::renderTasks(const QList<MusicUploadSnapshot>& tasks)
{
    const QString selected = selectedUploadId();
    m_tagUpload->blockSignals(true);
    m_tagUpload->clear();
    QSet<QString> visibleIds;
    for (const MusicUploadSnapshot& snapshot : tasks)
    {
        if (snapshot.taskId.isEmpty()) continue;
        visibleIds.insert(snapshot.taskId);
        renderTask(snapshot);
        if (snapshot.state == QStringLiteral("pending_review") && !snapshot.uploadId.isEmpty())
            m_tagUpload->addItem(QFileInfo(snapshot.localPath).fileName(), snapshot.uploadId);
    }
    const QStringList existingIds = m_tasks.keys();
    for (const QString& taskId : existingIds)
    {
        if (!visibleIds.contains(taskId)) delete m_tasks.take(taskId).card;
    }
    m_emptyLabel->setVisible(visibleIds.isEmpty());
    const int previous = m_tagUpload->findData(selected);
    if (previous >= 0) m_tagUpload->setCurrentIndex(previous);
    m_tagUpload->blockSignals(false);
    m_tagPanel->setVisible(m_tagUpload->count() > 0);
    if (m_tagUpload->count() > 0 && selectedUploadId() != selected)
        emit uploadTagProposalsRequested(selectedUploadId());
}

void UploadModulePage::renderTags(const MusicTagServiceSnapshot& snapshot)
{
    m_tagMatches->blockSignals(true);
    m_tagMatches->clear();
    for (const MusicTagDefinition& tag : snapshot.canonicalTags)
        m_tagMatches->addItem(tag.title, tag.tagKey);
    m_tagMatches->blockSignals(false);
    m_tagProposals->clear();
    for (const MusicTagProposalView& proposal : snapshot.uploadProposals)
    {
        const QString level = proposal.prominence == MusicTagProminence::Primary
            ? tr("显著") : tr("隐藏");
        m_tagProposals->addItem(tr("%1 · %2 · %3")
            .arg(proposal.title, level,
                 proposal.state == MusicTagProposalState::Pending ? tr("待审核") : tr("已处理")));
    }
    m_tagStatus->setText(!snapshot.errorMessage.isEmpty()
        ? snapshot.errorMessage : snapshot.statusMessage);
}

int UploadModulePage::taskProgress(const QString& taskId) const
{
    const auto it = m_tasks.constFind(taskId);
    return it == m_tasks.cend() ? -1 : it->progress->value();
}

QString UploadModulePage::taskState(const QString& taskId) const
{
    const auto it = m_tasks.constFind(taskId);
    return it == m_tasks.cend() ? QString() : it->state;
}

void UploadModulePage::cancelTask(const QString& taskId)
{
    if (!taskId.isEmpty()) emit cancelRequested(taskId);
}

QString UploadModulePage::selectedUploadId() const
{
    return m_tagUpload ? m_tagUpload->currentData().toString() : QString{};
}

void UploadModulePage::chooseFile()
{
    const QString filePath = QFileDialog::getOpenFileName(
        this, tr("选择音乐文件"), QString(),
        tr("音频文件 (*.mp3 *.flac *.wav *.m4a *.ogg *.aac *.wma)"));
    if (!filePath.isEmpty()) setSelectedFile(filePath);
}

void UploadModulePage::startUpload()
{
    submitSelectedFile();
}

void UploadModulePage::openFileFolder()
{
    if (!m_selectedFile.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_selectedFile).absolutePath()));
}

QString UploadModulePage::validateSelectedFile() const
{
    const QFileInfo info(m_selectedFile);
    if (m_selectedFile.isEmpty() || !info.exists() || !info.isFile())
        return tr("请选择有效的音乐文件。");
    if (m_policy.maxFileBytes > 0 && info.size() > m_policy.maxFileBytes)
        return tr("文件大小为 %1，超过服务器允许的 %2。")
            .arg(formatBytes(info.size()), formatBytes(m_policy.maxFileBytes));

    QSet<QString> accepted;
    for (const QString& extension : m_policy.acceptedExtensions)
        accepted.insert(normalizedExtension(extension));
    const QString extension = normalizedExtension(info.suffix());
    if (!accepted.isEmpty() && !accepted.contains(extension))
        return tr("服务器不接受 %1 文件。支持：%2")
            .arg(extension, m_policy.acceptedExtensions.join(QStringLiteral(", ")));
    return {};
}

UploadModulePage::TaskWidgets UploadModulePage::createTaskCard(const QString& taskId)
{
    TaskWidgets widgets;
    widgets.card = new QFrame(m_tasksContainer);
    widgets.card->setObjectName(QStringLiteral("uploadTaskCard"));
    widgets.card->setProperty("taskId", taskId);
    auto* layout = new QVBoxLayout(widgets.card);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(8);
    widgets.title = new QLabel(widgets.card);
    widgets.title->setObjectName(QStringLiteral("uploadTaskTitle"));
    widgets.detail = new QLabel(widgets.card);
    widgets.detail->setObjectName(QStringLiteral("uploadTaskDetail"));
    widgets.detail->setWordWrap(true);
    widgets.status = new QLabel(widgets.card);
    widgets.status->setObjectName(QStringLiteral("uploadTaskStatus"));
    widgets.status->setWordWrap(true);
    widgets.progress = new QProgressBar(widgets.card);
    widgets.progress->setObjectName(QStringLiteral("uploadTaskProgress"));
    widgets.progress->setRange(0, 100);
    widgets.cancel = new QPushButton(tr("取消"), widgets.card);
    widgets.cancel->setObjectName(QStringLiteral("uploadCancelButton"));
    connect(widgets.cancel, &QPushButton::clicked, this,
            [this, taskId]() { cancelTask(taskId); });
    layout->addWidget(widgets.title);
    layout->addWidget(widgets.detail);
    layout->addWidget(widgets.status);
    layout->addWidget(widgets.progress);
    layout->addWidget(widgets.cancel, 0, Qt::AlignRight);
    return widgets;
}

void UploadModulePage::renderTask(const MusicUploadSnapshot& snapshot)
{
    if (!m_tasks.contains(snapshot.taskId))
    {
        TaskWidgets widgets = createTaskCard(snapshot.taskId);
        m_tasks.insert(snapshot.taskId, widgets);
        m_tasksLayout->insertWidget(qMax(0, m_tasksLayout->count() - 1), widgets.card);
    }
    TaskWidgets& widgets = m_tasks[snapshot.taskId];
    const QFileInfo info(snapshot.localPath);
    widgets.title->setText(info.fileName().isEmpty() ? snapshot.taskId : info.fileName());
    widgets.detail->setText(tr("文件：%1\n进度：%2 / %3")
        .arg(snapshot.localPath, formatBytes(snapshot.sentBytes), formatBytes(snapshot.totalBytes)));
    widgets.state = snapshot.state;
    QString status = stateText(snapshot.state);
    if (!snapshot.errorMessage.isEmpty()) status += tr("：%1").arg(snapshot.errorMessage);
    widgets.status->setText(status);
    const int percent = snapshot.totalBytes > 0
        ? static_cast<int>((snapshot.sentBytes * 100) / snapshot.totalBytes) : 0;
    widgets.progress->setValue(qBound(0, percent, 100));
    widgets.cancel->setVisible(snapshot.state == QStringLiteral("queued")
                               || snapshot.state == QStringLiteral("uploading"));
}

void UploadModulePage::refreshPolicyText()
{
    m_policyLabel->setText(
        tr("服务器策略：单文件上限 %1，每日最多接收 %2 次。支持：%3")
            .arg(formatBytes(m_policy.maxFileBytes))
            .arg(m_policy.maxAcceptedPerDay)
            .arg(m_policy.acceptedExtensions.join(QStringLiteral(", "))));
}

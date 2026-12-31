#include "widgets/pageinsets.h"
#include "widgets/catalogscene.h"
#include "widgets/elidedlabel.h"
#include "widgets/smoothscroll.h"
#include "uploadmodulepage.h"
#include "widgets/pagetransitioncontroller.h"

#include <QDesktopServices>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QFont>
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
#include <QTabBar>
#include <QScrollBar>

namespace
{
QString formatBytes(qint64 bytes)
{
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(bytes / 1024.0 / 1024.0, 0, 'f', 2);
}

QString stateText(const QString& state)
{
    if (state == QStringLiteral("queued")) return QObject::tr("等待上传");
    if (state == QStringLiteral("paused")) return QObject::tr("已暂停，可在传输中心继续");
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
    rootLayout->setContentsMargins(24, 20, 24, 20);
    rootLayout->setSpacing(16);
    PageInsets::apply(this, 960);

    auto* header = new QWidget(this);
    m_scene = new CatalogScene(CatalogScene::Kind::Upload,header);
    auto* titleLabel = new QLabel(tr("上传音乐"), header);
    titleLabel->setObjectName(QStringLiteral("uploadTitle"));
    titleLabel->setProperty("textRole", QStringLiteral("title"));
    auto* backButton = new QPushButton(tr("返回"), header);
    backButton->setObjectName(QStringLiteral("uploadBackButton"));
    m_summary = new ElidedLabel(header);
    m_summary->setText(tr("将本地歌曲分享至服务器"));
    m_scene->layoutCompact(titleLabel,m_summary,backButton);
    rootLayout->addWidget(header);
    m_sections = new QTabBar(this);
    m_sections->setObjectName(QStringLiteral("uploadSectionNavigation"));
    m_sections->setExpanding(false);
    m_sections->addTab(tr("选择文件"));
    m_sections->addTab(tr("上传记录"));
    m_sections->addTab(tr("歌曲标签"));
    m_sections->setTabEnabled(2, false);
    rootLayout->addWidget(m_sections);

    // Scroll the whole workflow so forms keep their natural height at small sizes.
    auto* scrollArea = new QScrollArea(this);
    scrollArea->setObjectName(QStringLiteral("uploadPageScroll"));
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidgetResizable(true);
    auto* content = new QWidget(scrollArea);
    content->setObjectName(QStringLiteral("uploadPageContent"));
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 8, 0);
    contentLayout->setSpacing(16);
    contentLayout->setSizeConstraint(QLayout::SetMinimumSize);
    scrollArea->setWidget(content);
    rootLayout->addWidget(scrollArea, 1);

    auto makeLabel = [](const QString& text, QWidget* parent) {
        auto* label = new QLabel(text, parent);
        label->setTextFormat(Qt::PlainText);
        label->setMinimumWidth(0);
        label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        label->setWordWrap(true);
        return label;
    };
    auto makeSectionTitle = [&makeLabel](const QString& text, QWidget* parent) {
        auto* label = makeLabel(text, parent);
        QFont font = label->font();
        font.setPointSize(12);
        font.setBold(true);
        label->setFont(font);
        return label;
    };

    auto* headerCard = new QFrame(content);
    headerCard->setObjectName(QStringLiteral("uploadHeader"));
    headerCard->setProperty("surfaceRole", QStringLiteral("panel"));
    auto* headerLayout = new QVBoxLayout(headerCard);
    headerLayout->setContentsMargins(20, 18, 20, 18);
    headerLayout->setSpacing(12);
    headerLayout->addWidget(makeSectionTitle(tr("选择音乐文件"), headerCard));

    m_accountLabel = makeLabel(tr("请先登录已配对的服务器账户，再上传音乐。"), headerCard);
    m_accountLabel->setObjectName(QStringLiteral("uploadAccountStatus"));
    m_loginButton = new QPushButton(tr("前往登录"), headerCard);
    m_loginButton->setObjectName(QStringLiteral("uploadLoginButton"));
    m_loginButton->hide();
    headerLayout->addWidget(m_accountLabel);
    headerLayout->addWidget(m_loginButton, 0, Qt::AlignLeft);

    m_policyLabel = makeLabel({}, headerCard);
    m_policyLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_policyLabel->setObjectName(QStringLiteral("uploadQuota"));
    headerLayout->addWidget(m_policyLabel);
    auto* fileRow = new QHBoxLayout;
    fileRow->setSpacing(10);
    m_fileEdit = new QLineEdit(headerCard);
    m_fileEdit->setObjectName(QStringLiteral("uploadFilePath"));
    m_fileEdit->setReadOnly(true);
    m_fileEdit->setMinimumWidth(0);
    m_fileEdit->setAccessibleName(tr("音乐文件路径"));
    m_fileEdit->setPlaceholderText(tr("选择一个本地音频文件"));
    m_chooseButton = new QPushButton(tr("选择文件"), headerCard);
    m_chooseButton->setObjectName(QStringLiteral("uploadChooseButton"));
    fileRow->addWidget(m_fileEdit, 1);
    fileRow->addWidget(m_chooseButton);
    headerLayout->addLayout(fileRow);
    m_directoryLabel = makeLabel(tr("选择文件后可查看来源目录"), headerCard);
    m_directoryLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_directoryLabel->setObjectName(QStringLiteral("uploadDirectory"));
    headerLayout->addWidget(m_directoryLabel);
    m_validationLabel = makeLabel({}, headerCard);
    m_validationLabel->setObjectName(QStringLiteral("uploadValidation"));
    m_validationLabel->hide();
    headerLayout->addWidget(m_validationLabel);

    auto* actionRow = new QHBoxLayout;
    actionRow->setSpacing(10);
    m_openFolderButton = new QPushButton(tr("打开目录"), headerCard);
    m_openFolderButton->setObjectName(QStringLiteral("uploadOpenFolderButton"));
    m_openFolderButton->setEnabled(false);
    m_uploadButton = new QPushButton(tr("开始上传"), headerCard);
    m_uploadButton->setObjectName(QStringLiteral("uploadSubmitButton"));
    m_uploadButton->setProperty("primary", true);
    m_uploadButton->setEnabled(false);
    actionRow->addWidget(m_openFolderButton);
    actionRow->addStretch();
    actionRow->addWidget(m_uploadButton);
    headerLayout->addLayout(actionRow);
    contentLayout->addWidget(headerCard);

    auto* listCard = new QFrame(content);
    listCard->setObjectName(QStringLiteral("uploadListCard"));
    listCard->setProperty("surfaceRole", QStringLiteral("panel"));
    auto* listLayout = new QVBoxLayout(listCard);
    listLayout->setContentsMargins(20, 18, 20, 18);
    listLayout->setSpacing(12);
    listLayout->addWidget(makeSectionTitle(tr("上传记录"), listCard));
    m_tasksContainer = new QWidget(listCard);
    m_tasksLayout = new QVBoxLayout(m_tasksContainer);
    m_tasksLayout->setContentsMargins(0, 0, 0, 0);
    m_tasksLayout->setSpacing(12);
    m_emptyLabel = makeLabel(tr("还没有上传记录。选择音乐文件后，点击“开始上传”。"), m_tasksContainer);
    m_emptyLabel->setObjectName(QStringLiteral("uploadEmpty"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setMinimumHeight(72);
    m_tasksLayout->addWidget(m_emptyLabel);
    listLayout->addWidget(m_tasksContainer);
    contentLayout->addWidget(listCard);

    m_tagPanel = new QFrame(content);
    m_tagPanel->setObjectName(QStringLiteral("uploadTagPanel"));
    m_tagPanel->setProperty("surfaceRole", QStringLiteral("panel"));
    auto* tagLayout = new QVBoxLayout(m_tagPanel);
    tagLayout->setContentsMargins(20, 18, 20, 18);
    tagLayout->setSpacing(12);
    auto* tagTitle = makeSectionTitle(tr("歌曲标签"), m_tagPanel);
    tagTitle->setObjectName(QStringLiteral("uploadTagTitle"));
    tagLayout->addWidget(tagTitle);
    tagLayout->addWidget(makeLabel(tr("为已提交的歌曲补充标签，审核通过后展示。"), m_tagPanel));

    auto* tagForm = new QFormLayout;
    tagForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    tagForm->setRowWrapPolicy(QFormLayout::WrapAllRows);
    tagForm->setVerticalSpacing(8);
    m_tagUpload = new QComboBox(m_tagPanel);
    m_tagUpload->setObjectName(QStringLiteral("uploadTagTarget"));
    m_tagUpload->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_tagUpload->setMinimumContentsLength(10);
    tagForm->addRow(tr("选择歌曲"), m_tagUpload);
    auto* searchRow = new QHBoxLayout;
    searchRow->setSpacing(10);
    m_tagSearch = new QLineEdit(m_tagPanel);
    m_tagSearch->setObjectName(QStringLiteral("uploadTagSearch"));
    m_tagSearch->setPlaceholderText(tr("输入关键词搜索已有标签"));
    auto* searchButton = new QPushButton(tr("搜索"), m_tagPanel);
    searchButton->setObjectName(QStringLiteral("uploadTagSearchButton"));
    searchRow->addWidget(m_tagSearch, 1);
    searchRow->addWidget(searchButton);
    tagForm->addRow(tr("查找标签"), searchRow);
    m_tagMatches = new QComboBox(m_tagPanel);
    m_tagMatches->setObjectName(QStringLiteral("uploadTagMatches"));
    m_tagMatches->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_tagMatches->setMinimumContentsLength(10);
    m_tagMatches->setPlaceholderText(tr("搜索后选择一个已有标签"));
    tagForm->addRow(tr("搜索结果"), m_tagMatches);
    m_tagTitle = new QLineEdit(m_tagPanel);
    m_tagTitle->setObjectName(QStringLiteral("uploadTagProposalTitle"));
    m_tagTitle->setPlaceholderText(tr("选择已有标签或输入新标签"));
    tagForm->addRow(tr("标签名称"), m_tagTitle);
    tagLayout->addLayout(tagForm);

    auto* proposalRow = new QHBoxLayout;
    proposalRow->setSpacing(10);
    m_tagProminence = new QComboBox(m_tagPanel);
    m_tagProminence->setObjectName(QStringLiteral("uploadTagProminence"));
    m_tagProminence->setAccessibleName(tr("标签展示方式"));
    m_tagProminence->addItem(tr("隐藏标签"), static_cast<int>(MusicTagProminence::Secondary));
    m_tagProminence->addItem(tr("显著标签"), static_cast<int>(MusicTagProminence::Primary));
    auto* submitTag = new QPushButton(tr("提交标签审核"), m_tagPanel);
    submitTag->setObjectName(QStringLiteral("uploadTagSubmitButton"));
    proposalRow->addWidget(m_tagProminence);
    proposalRow->addStretch();
    proposalRow->addWidget(submitTag);
    tagLayout->addLayout(proposalRow);
    m_tagProposals = new QListWidget(m_tagPanel);
    m_tagProposals->setObjectName(QStringLiteral("uploadTagProposalList"));
    m_tagProposals->setMinimumHeight(96);
    m_tagProposals->setMaximumHeight(144);
    m_tagProposals->setWordWrap(true);
    tagLayout->addWidget(m_tagProposals);
    m_tagStatus = makeLabel({}, m_tagPanel);
    m_tagStatus->setObjectName(QStringLiteral("uploadTagStatus"));
    tagLayout->addWidget(m_tagStatus);
    m_tagPanel->hide();
    contentLayout->addWidget(m_tagPanel);
    contentLayout->addStretch(1);
    connect(m_sections, &QTabBar::tabBarClicked, this, [this, scrollArea, headerCard, listCard](int index) {
        QWidget* target = index == 0 ? headerCard : index == 1 ? listCard : m_tagPanel;
        if (!target->isVisible()) return;
        SmoothScroll::to(scrollArea, target);
    });
    connect(scrollArea->verticalScrollBar(),&QScrollBar::valueChanged,this,[this,scrollArea,listCard](int position) {
        int section = position + 40 >= listCard->y() ? 1 : 0;
        if (m_tagPanel->isVisible() && (position + 40 >= m_tagPanel->y()
            || (position > 0 && position == scrollArea->verticalScrollBar()->maximum()))) section=2;
        m_sections->setCurrentIndex(section);
    });
    PageTransitionController::watch(this);
    PageTransitionController::watch(m_tagPanel);

    connect(m_chooseButton, &QPushButton::clicked, this, &UploadModulePage::chooseFile);
    connect(m_uploadButton, &QPushButton::clicked, this, &UploadModulePage::startUpload);
    connect(backButton, &QPushButton::clicked, this, &UploadModulePage::backRequested);
    connect(m_openFolderButton, &QPushButton::clicked, this, &UploadModulePage::openFileFolder);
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
    connect(m_loginButton, &QPushButton::clicked, this, &UploadModulePage::loginRequested);
    refreshPolicyText();
}

void UploadModulePage::setPolicy(const MusicUploadPolicy& policy)
{
    m_policy = policy;
    m_chooseButton->setEnabled(!m_policy.normalizedExtensions().isEmpty());
    refreshPolicyText();
}

void UploadModulePage::renderAccount(const AccountSessionSnapshot& account)
{
    m_canUpload = account.state == AccountSessionState::SignedIn
        && !account.userId.isEmpty();
    m_uploadButton->setEnabled(m_canUpload && !m_selectedFile.isEmpty());
    m_tagPanel->setEnabled(m_canUpload);
    m_loginButton->setVisible(!m_canUpload);
    m_loginButton->setText(account.state == AccountSessionState::SignedOut
        ? tr("前往登录") : tr("查看账户"));
    if (m_canUpload)
        m_accountLabel->setText(tr("上传账户：%1 · 文件提交后由管理员审核。")
            .arg(account.displayName.isEmpty() ? account.userId : account.displayName));
    else if (account.state == AccountSessionState::Refreshing
             || account.state == AccountSessionState::Authenticating)
        m_accountLabel->setText(tr("正在连接账户，请稍候再上传。"));
    else
        m_accountLabel->setText(account.errorMessage.isEmpty()
            ? tr("请先登录已配对的服务器账户，再上传音乐。")
            : tr("账户暂不可用：%1，请前往账户页面重试。").arg(account.errorMessage));
}

void UploadModulePage::setSelectedFile(const QString& filePath)
{
    const QString trimmedPath = filePath.trimmed();
    m_selectedFile = trimmedPath.isEmpty()
        ? QString()
        : QDir::cleanPath(trimmedPath);
    m_fileEdit->setText(m_selectedFile);
    m_fileEdit->setToolTip(m_selectedFile);
    m_uploadButton->setEnabled(m_canUpload && !m_selectedFile.isEmpty());
    m_openFolderButton->setEnabled(!m_selectedFile.isEmpty());
    const QFileInfo info(m_selectedFile);
    m_directoryLabel->setText(m_selectedFile.isEmpty()
        ? tr("选择文件后显示来源目录")
        : tr("来源目录：%1").arg(info.absolutePath()));
    m_validationLabel->clear();
    m_validationLabel->hide();
    if (isVisible() && !m_selectedFile.isEmpty())
        PageTransitionController::install(m_fileEdit->parentWidget())->reveal();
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
    int active = 0, queued = 0;
    for (const MusicUploadSnapshot& snapshot : tasks)
    {
        if (snapshot.taskId.isEmpty()) continue;
        visibleIds.insert(snapshot.taskId);
        if (snapshot.state == QStringLiteral("uploading")) ++active;
        if (snapshot.state == QStringLiteral("queued")) ++queued;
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
    QStringList counts;
    if (active) counts << tr("%1 首上传中").arg(active);
    if (queued) counts << tr("%1 首排队中").arg(queued);
    if (m_tagUpload->count()) counts << tr("%1 首待审核").arg(m_tagUpload->count());
    m_summary->setText(counts.isEmpty() ? tr("将本地歌曲分享至服务器") : counts.join(QStringLiteral("  ·  ")));
    m_summary->setToolTip(m_summary->text());
    m_scene->setBusy(active > 0);
    const int previous = m_tagUpload->findData(selected);
    if (previous >= 0) m_tagUpload->setCurrentIndex(previous);
    m_tagUpload->blockSignals(false);
    m_tagPanel->setVisible(m_tagUpload->count() > 0);
    m_sections->setTabEnabled(2, m_tagUpload->count() > 0);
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
        tr("音频文件 (%1)").arg(m_policy.nameFilters().join(QLatin1Char(' '))));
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
    if (!m_canUpload) return tr("请先登录已配对的服务器账户，再上传音乐。");
    const QFileInfo info(m_selectedFile);
    if (m_selectedFile.isEmpty() || !info.exists() || !info.isFile())
        return tr("请选择有效的音乐文件。");
    if (m_policy.maxFileBytes > 0 && info.size() > m_policy.maxFileBytes)
        return tr("文件大小为 %1，超过服务器允许的 %2。")
            .arg(formatBytes(info.size()), formatBytes(m_policy.maxFileBytes));

    const auto accepted = m_policy.normalizedExtensions();
    if (accepted.isEmpty())
        return tr("当前服务器未开放音乐上传。");
    const QString extension = QStringLiteral(".") + info.suffix().toLower();
    if (!accepted.contains(extension))
        return tr("服务器不接受 %1 文件。支持：%2")
            .arg(extension, accepted.join(QStringLiteral(", ")));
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
    widgets.title->setTextFormat(Qt::PlainText);
    widgets.title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    widgets.title->setWordWrap(true);
    widgets.detail = new QLabel(widgets.card);
    widgets.detail->setObjectName(QStringLiteral("uploadTaskDetail"));
    widgets.detail->setTextFormat(Qt::PlainText);
    widgets.detail->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    widgets.detail->setWordWrap(true);
    widgets.status = new QLabel(widgets.card);
    widgets.status->setObjectName(QStringLiteral("uploadTaskStatus"));
    widgets.status->setTextFormat(Qt::PlainText);
    widgets.status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    widgets.status->setWordWrap(true);
    widgets.progress = new QProgressBar(widgets.card);
    widgets.progress->setObjectName(QStringLiteral("uploadTaskProgress"));
    widgets.progress->setRange(0, 100);
    widgets.progress->setTextVisible(false);
    widgets.progress->setFixedHeight(6);
    widgets.cancel = new QPushButton(tr("取消"), widgets.card);
    widgets.cancel->setObjectName(QStringLiteral("uploadCancelButton"));
    connect(widgets.cancel, &QPushButton::clicked, this,
            [this, taskId]() { cancelTask(taskId); });
    auto* heading = new QHBoxLayout;
    heading->addWidget(widgets.title, 1);
    heading->addWidget(widgets.cancel);
    layout->addLayout(heading);
    layout->addWidget(widgets.detail);
    layout->addWidget(widgets.status);
    layout->addWidget(widgets.progress);
    return widgets;
}

void UploadModulePage::renderTask(const MusicUploadSnapshot& snapshot)
{
    if (!m_tasks.contains(snapshot.taskId))
    {
        TaskWidgets widgets = createTaskCard(snapshot.taskId);
        m_tasks.insert(snapshot.taskId, widgets);
        m_tasksLayout->insertWidget(m_tasksLayout->indexOf(m_emptyLabel), widgets.card);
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
            .arg(m_policy.normalizedExtensions().join(QStringLiteral(", "))));
}

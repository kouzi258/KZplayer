#include "uploadmodulepage.h"
#include "runtimeconfig.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHttpMultiPart>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QRegularExpression>
#include <QUuid>

namespace
{
constexpr qint64 kMaxFileSize = 200LL * 1024LL * 1024LL;
constexpr int kMaxDailyUploads = 5;
constexpr const char* kEmailHint = "Test@Test";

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
    return QString::number(bytes / 1024.0 / 1024.0, 'f', 2) + " MB";
}

QString sanitizeFileName(QString name)
{
    name.replace(QRegularExpression(R"([\\/:*?"<>|])"), "_");
    return name.trimmed();
}

QString mimeTypeForFile(const QFileInfo& fileInfo)
{
    const QString suffix = fileInfo.suffix().toLower();
    if (suffix == QStringLiteral("wav")) return QStringLiteral("audio/wav");
    if (suffix == QStringLiteral("flac")) return QStringLiteral("audio/flac");
    if (suffix == QStringLiteral("m4a")) return QStringLiteral("audio/mp4");
    if (suffix == QStringLiteral("ogg")) return QStringLiteral("audio/ogg");
    if (suffix == QStringLiteral("aac")) return QStringLiteral("audio/aac");
    if (suffix == QStringLiteral("wma")) return QStringLiteral("audio/x-ms-wma");
    return QStringLiteral("audio/mpeg");
}

QByteArray buildMultipartBody(const QString& username,
                              const QString& userId,
                              const QString& fileName,
                              const QByteArray& fileBytes,
                              const QString& mimeType,
                              const QByteArray& boundary)
{
    QByteArray body;
    auto appendTextPart = [&body, &boundary](const QByteArray& name, const QByteArray& value) {
        body += "--";
        body += boundary;
        body += "\r\n";
        body += "Content-Disposition: form-data; name=\"" + name + "\"\r\n\r\n";
        body += value;
        body += "\r\n";
    };

    appendTextPart("username", username.toUtf8());
    if (!userId.trimmed().isEmpty())
    {
        appendTextPart("user_id", userId.trimmed().toUtf8());
    }

    body += "--";
    body += boundary;
    body += "\r\n";
    body += "Content-Disposition: form-data; name=\"file\"; filename=\"" + fileName.toUtf8() + "\"\r\n";
    body += "Content-Type: " + mimeType.toUtf8() + "\r\n\r\n";
    body += fileBytes;
    body += "\r\n";

    body += "--";
    body += boundary;
    body += "--\r\n";
    return body;
}

QString defaultUploadUrl()
{
    return QtMusicRuntime::uploadUrl().toString();
}
}

UploadModulePage::UploadModulePage(QWidget* parent)
    : QWidget(parent)
    , m_quotaLabel(nullptr)
    , m_directoryLabel(nullptr)
    , m_usernameEdit(nullptr)
    , m_fileEdit(nullptr)
    , m_chooseButton(nullptr)
    , m_uploadButton(nullptr)
    , m_backButton(nullptr)
    , m_openFolderButton(nullptr)
    , m_tasksContainer(nullptr)
    , m_tasksLayout(nullptr)
    , m_networkManager(new QNetworkAccessManager(this))
{
    setObjectName("uploadModulePage");
    setProperty("modulePage", true);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(24, 24, 24, 24);
    rootLayout->setSpacing(16);

    auto* headerCard = new QFrame(this);
    headerCard->setObjectName("uploadHeader");
    auto* headerLayout = new QVBoxLayout(headerCard);
    headerLayout->setContentsMargins(22, 20, 22, 20);
    headerLayout->setSpacing(10);

    auto* titleLabel = new QLabel(tr("音乐上传"), headerCard);
    titleLabel->setObjectName("uploadTitle");

    m_quotaLabel = new QLabel(headerCard);
    m_quotaLabel->setObjectName("uploadQuota");
    m_quotaLabel->setWordWrap(true);

    m_directoryLabel = new QLabel(tr("上传目录：选择文件后自动显示"), headerCard);
    m_directoryLabel->setObjectName("uploadDirectory");
    m_directoryLabel->setWordWrap(true);

    auto* formLayout = new QFormLayout;
    formLayout->setHorizontalSpacing(12);
    formLayout->setVerticalSpacing(10);
    m_usernameEdit = new QLineEdit(headerCard);
    m_usernameEdit->setPlaceholderText(tr("用户名，用于每日 5 次限制"));
    m_usernameEdit->setReadOnly(true);
    m_fileEdit = new QLineEdit(headerCard);
    m_fileEdit->setReadOnly(true);
    m_fileEdit->setPlaceholderText(tr("请选择要上传的音乐文件"));
    formLayout->addRow(tr("用户名"), m_usernameEdit);
    formLayout->addRow(tr("文件"), m_fileEdit);

    auto* actionRow = new QHBoxLayout;
    actionRow->setSpacing(10);
    m_chooseButton = new QPushButton(tr("选择文件"), headerCard);
    m_uploadButton = new QPushButton(tr("上传"), headerCard);
    m_backButton = new QPushButton(tr("返回"), headerCard);
    m_openFolderButton = new QPushButton(tr("打开目录"), headerCard);
    actionRow->addWidget(m_chooseButton);
    actionRow->addWidget(m_uploadButton);
    actionRow->addWidget(m_backButton);
    actionRow->addWidget(m_openFolderButton);
    actionRow->addStretch();

    headerLayout->addWidget(titleLabel);
    headerLayout->addWidget(m_quotaLabel);
    headerLayout->addWidget(m_directoryLabel);
    headerLayout->addLayout(formLayout);
    headerLayout->addLayout(actionRow);

    auto* listCard = new QFrame(this);
    listCard->setObjectName("uploadListCard");
    auto* listLayout = new QVBoxLayout(listCard);
    listLayout->setContentsMargins(18, 18, 18, 18);
    listLayout->setSpacing(12);

    auto* scrollArea = new QScrollArea(listCard);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidgetResizable(true);

    m_tasksContainer = new QWidget(scrollArea);
    m_tasksLayout = new QVBoxLayout(m_tasksContainer);
    m_tasksLayout->setContentsMargins(0, 0, 0, 0);
    m_tasksLayout->setSpacing(12);

    auto* emptyLabel = new QLabel(tr("暂无上传任务。选择文件并点击上传后，这里会显示进度。"), m_tasksContainer);
    emptyLabel->setObjectName("uploadEmpty");
    emptyLabel->setWordWrap(true);
    emptyLabel->setAlignment(Qt::AlignCenter);
    m_tasksLayout->addWidget(emptyLabel);
    m_tasksLayout->addStretch(1);

    scrollArea->setWidget(m_tasksContainer);
    listLayout->addWidget(scrollArea);

    rootLayout->addWidget(headerCard);
    rootLayout->addWidget(listCard, 1);

    connect(m_chooseButton, &QPushButton::clicked, this, &UploadModulePage::chooseFile);
    connect(m_uploadButton, &QPushButton::clicked, this, &UploadModulePage::startUpload);
    connect(m_backButton, &QPushButton::clicked, this, &UploadModulePage::onBackClicked);
    connect(m_openFolderButton, &QPushButton::clicked, this, &UploadModulePage::openFileFolder);

    refreshQuotaText();
}

void UploadModulePage::setCurrentUsername(const QString& username)
{
    m_currentUsername = username.trimmed();
    if (m_usernameEdit)
    {
        m_usernameEdit->setText(m_currentUsername.isEmpty() ? tr("未登录") : m_currentUsername);
    }
    refreshQuotaText();
}

QString UploadModulePage::currentUsername() const
{
    return m_currentUsername;
}

void UploadModulePage::setAuthContext(const QString& authToken, const QString& userId)
{
    const QString nextToken = authToken.trimmed();
    const QString nextUserId = userId.trimmed();
    if (m_authToken != nextToken || m_userId != nextUserId)
    {
        const QList<QNetworkReply*> replies = m_activeUploads.keys();
        for (QNetworkReply* reply : replies)
        {
            if (reply && reply->isRunning())
            {
                m_sessionCanceledReplies.insert(reply);
                reply->abort();
            }
        }
    }
    m_authToken = nextToken;
    m_userId = nextUserId;
}

QString UploadModulePage::uploadUrl() const
{
    return defaultUploadUrl();
}

QString UploadModulePage::quotaKey(const QString& username) const
{
    return QStringLiteral("quota/%1").arg(username.trimmed().isEmpty() ? QStringLiteral("guest") : username.trimmed());
}

QString UploadModulePage::todayKey() const
{
    return QDate::currentDate().toString(QStringLiteral("yyyyMMdd"));
}

QString UploadModulePage::defaultUsername() const
{
    return m_currentUsername.trimmed();
}

int UploadModulePage::usedToday(const QString& username) const
{
    QSettings settings;
    settings.beginGroup(quotaKey(username));
    if (settings.value(QStringLiteral("date")).toString() != todayKey())
    {
        settings.endGroup();
        return 0;
    }
    const int used = settings.value(QStringLiteral("used"), 0).toInt();
    settings.endGroup();
    return used;
}

void UploadModulePage::markUploadAccepted(const QString& username)
{
    QSettings settings;
    settings.beginGroup(quotaKey(username));
    const QString storedDate = settings.value(QStringLiteral("date")).toString();
    if (storedDate != todayKey())
    {
        settings.setValue(QStringLiteral("date"), todayKey());
        settings.setValue(QStringLiteral("used"), 0);
    }

    const int used = settings.value(QStringLiteral("used"), 0).toInt();
    settings.setValue(QStringLiteral("date"), todayKey());
    settings.setValue(QStringLiteral("used"), used + 1);
    settings.endGroup();
}

bool UploadModulePage::quotaAllows(const QString& username, qint64 fileSize, QString* reason) const
{
    if (fileSize > kMaxFileSize)
    {
        if (reason)
        {
            *reason = tr("文件大小超过 200MB，请联系管理员 %1 申请手动上传。当前文件大小：%2 MB")
                          .arg(QString::fromLatin1(kEmailHint))
                          .arg(QString::number(fileSize / 1024.0 / 1024.0, 'f', 2));
        }
        return false;
    }

    if (usedToday(username) >= kMaxDailyUploads)
    {
        if (reason)
        {
            *reason = tr("你今天已经上传满 5 次，请明天再试。若确需紧急上传，请联系管理员 %1")
                          .arg(QString::fromLatin1(kEmailHint));
        }
        return false;
    }

    return true;
}

void UploadModulePage::refreshQuotaText()
{
    if (m_currentUsername.trimmed().isEmpty())
    {
        m_quotaLabel->setText(tr("请先登录后再上传。单文件上限 200MB，超限请联系管理员 Test@Test 申请手动上传。"));
        return;
    }

    const int used = usedToday(m_currentUsername);
    m_quotaLabel->setText(tr("当前账号：%1。今天已上传 %2 / %3 次。单文件上限 200MB。超限请联系管理员 Test@Test 申请手动上传。")
                            .arg(m_currentUsername)
                            .arg(used)
                            .arg(kMaxDailyUploads));
}

void UploadModulePage::chooseFile()
{
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        tr("选择音乐文件"),
        QString(),
        tr("音频文件 (*.mp3 *.flac *.wav *.m4a *.ogg *.aac *.wma)"));

    if (filePath.isEmpty())
    {
        return;
    }

    m_selectedFile = filePath;
    m_fileEdit->setText(filePath);
    m_directoryLabel->setText(tr("上传目录：%1").arg(QFileInfo(filePath).absolutePath()));
    refreshQuotaText();
}

void UploadModulePage::addTask(const QString& filePath, const QString& title, const QString& detail, const QString& statusText)
{
    if (!m_tasks.contains(filePath))
    {
        TaskWidgets tw = createTaskCard();
        m_tasks.insert(filePath, tw);
        m_tasksLayout->insertWidget(qMax(0, m_tasksLayout->count() - 1), m_tasks[filePath].card);
    }

    TaskWidgets &widget = m_tasks[filePath];
    widget.title->setText(title);
    widget.detail->setText(detail);
    widget.status->setText(statusText);
    widget.progress->setText(QStringLiteral("0%"));
    widget.progressBarInner->setMinimumWidth(0);
}

void UploadModulePage::updateTaskStatus(const QString& filePath, const QString& statusText)
{
    auto it = m_tasks.find(filePath);
    if (it != m_tasks.end())
    {
        it->status->setText(statusText);
    }
}

void UploadModulePage::updateTaskProgress(const QString& filePath, int percent)
{
    auto it = m_tasks.find(filePath);
    if (it == m_tasks.end())
    {
        return;
    }

    percent = qBound(0, percent, 100);
    const int width = qMax(0, (it->progressBarOuter->width() * percent) / 100);
    it->progressBarInner->setMinimumWidth(width);
    it->progress->setText(QStringLiteral("%1%") .arg(percent));
}

UploadModulePage::TaskWidgets UploadModulePage::createTaskCard()
{
    TaskWidgets widgets;
    widgets.card = new QFrame(m_tasksContainer);
    widgets.card->setObjectName("uploadTaskCard");
    auto* layout = new QVBoxLayout(widgets.card);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(8);

    widgets.title = new QLabel(widgets.card);
    widgets.title->setObjectName("uploadTaskTitle");
    widgets.detail = new QLabel(widgets.card);
    widgets.detail->setObjectName("uploadTaskDetail");
    widgets.detail->setWordWrap(true);
    widgets.status = new QLabel(widgets.card);
    widgets.status->setObjectName("uploadTaskStatus");
    widgets.status->setWordWrap(true);

    widgets.progressBarOuter = new QFrame(widgets.card);
    widgets.progressBarOuter->setObjectName("uploadProgressOuter");
    auto* progressLayout = new QVBoxLayout(widgets.progressBarOuter);
    progressLayout->setContentsMargins(0, 0, 0, 0);
    progressLayout->setSpacing(0);

    widgets.progressBarInner = new QFrame(widgets.progressBarOuter);
    widgets.progressBarInner->setObjectName("uploadProgressInner");
    widgets.progressBarInner->setFixedHeight(16);
    widgets.progressBarInner->setMinimumWidth(0);
    widgets.progressBarInner->setMaximumWidth(widgets.progressBarOuter->width());
    progressLayout->addWidget(widgets.progressBarInner);

    widgets.progress = new QLabel(QStringLiteral("0%"), widgets.card);
    widgets.progress->setAlignment(Qt::AlignCenter);

    layout->addWidget(widgets.title);
    layout->addWidget(widgets.detail);
    layout->addWidget(widgets.status);
    layout->addWidget(widgets.progressBarOuter);
    layout->addWidget(widgets.progress);
    return widgets;
}

void UploadModulePage::startUpload()
{
    const QString username = defaultUsername();
    if (username.isEmpty() || m_authToken.isEmpty())
    {
        QMessageBox::information(this, tr("提示"), tr("请先登录后再上传。"));
        return;
    }
    const QString filePath = m_fileEdit->text().trimmed();

    if (filePath.isEmpty() || !QFileInfo::exists(filePath))
    {
        QMessageBox::warning(this, tr("提示"), tr("请先选择要上传的音乐文件。"));
        return;
    }

    const QFileInfo fileInfo(filePath);
    if (!fileInfo.isFile())
    {
        QMessageBox::warning(this, tr("提示"), tr("选择的路径不是有效文件。"));
        return;
    }

    QString reason;
    if (!quotaAllows(username, fileInfo.size(), &reason))
    {
        QMessageBox::warning(this, tr("上传受限"), reason);
        return;
    }

    const QString targetUploadUrl = uploadUrl();
    const QUrl url(targetUploadUrl);
    if (!url.isValid() || url.host().isEmpty())
    {
        QMessageBox::warning(this, tr("Upload failed"), tr("Upload server URL is not configured."));
        return;
    }

    markUploadAccepted(username);
    refreshQuotaText();

    QString fileName = sanitizeFileName(fileInfo.fileName());
    if (fileName.isEmpty())
    {
        fileName = QStringLiteral("upload.bin");
    }

    addTask(filePath,
            fileName,
            tr("用户：%1\n文件：%2\n大小：%3").arg(username, filePath, formatBytes(fileInfo.size())),
            tr("准备上传到 %1").arg(targetUploadUrl));

    QFile* file = new QFile(filePath, this);
    if (!file->open(QIODevice::ReadOnly))
    {
        QMessageBox::warning(this, tr("上传失败"), tr("无法读取文件。"));
        updateTaskStatus(filePath, tr("读取文件失败"));
        file->deleteLater();
        return;
    }

    const QByteArray fileBytes = file->readAll();
    file->close();
    file->deleteLater();

    QNetworkRequest request(url);
    request.setRawHeader("Accept", "*/*");
    request.setRawHeader("User-Agent", "curl/8.8.0");
    if (!m_authToken.isEmpty())
    {
        request.setRawHeader("Authorization", QByteArray("Bearer ") + m_authToken.toUtf8());
    }
    if (!m_userId.isEmpty())
    {
        request.setRawHeader("X-User-Id", m_userId.toUtf8());
    }

    const QByteArray boundary = QByteArray("----QtMusicBoundary") + QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    const QByteArray body = buildMultipartBody(username, m_userId, fileName, fileBytes, mimeTypeForFile(fileInfo), boundary);
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("multipart/form-data; boundary=%1").arg(QString::fromUtf8(boundary)));
    request.setHeader(QNetworkRequest::ContentLengthHeader, body.size());

    QNetworkReply* reply = m_networkManager->post(request, body);
    m_activeUploads.insert(reply, filePath);
    updateTaskStatus(filePath, tr("开始上传"));

    connect(reply, &QNetworkReply::uploadProgress, this, [this, filePath](qint64 bytesSent, qint64 bytesTotal) {
        if (bytesTotal > 0)
        {
            const int percent = static_cast<int>((bytesSent * 100) / bytesTotal);
            updateTaskProgress(filePath, percent);
            updateTaskStatus(filePath, tr("上传中：%1 / %2").arg(formatBytes(bytesSent), formatBytes(bytesTotal)));
        }
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, filePath]() {
        const bool sessionCanceled =
            m_sessionCanceledReplies.remove(reply);
        m_activeUploads.remove(reply);
        if (sessionCanceled)
        {
            updateTaskStatus(filePath, tr("登录状态已变化，上传已取消"));
            reply->deleteLater();
            return;
        }

        const QString responseText = QString::fromUtf8(reply->readAll());
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString reason = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
        if (reply->error() != QNetworkReply::NoError)
        {
            const QString detail = responseText.isEmpty() ? reply->errorString() : responseText;
            updateTaskStatus(filePath, tr("上传失败：HTTP %1 %2").arg(httpStatus).arg(reason));
            QMessageBox::warning(this, tr("上传失败"), tr("服务器返回：HTTP %1 %2\n%3")
                                                    .arg(httpStatus)
                                                    .arg(reason)
                                                    .arg(detail));
            reply->deleteLater();
            return;
        }

        updateTaskProgress(filePath, 100);
        emit uploadCompleted();
        updateTaskStatus(filePath, tr("上传完成，等待服务器审核"));
        QMessageBox::information(this, tr("上传完成"), tr("文件已上传，等待服务器后端人员审核。\nHTTP %1 %2\n服务器返回：%3")
                                                     .arg(httpStatus)
                                                     .arg(reason)
                                                     .arg(responseText.isEmpty() ? tr("无") : responseText));
        reply->deleteLater();
    });
}

void UploadModulePage::onBackClicked()
{
    emit backRequested();
}

void UploadModulePage::openFileFolder()
{
    const QString folder = QFileInfo(m_selectedFile).absolutePath();
    if (!folder.isEmpty())
    {
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    }
}

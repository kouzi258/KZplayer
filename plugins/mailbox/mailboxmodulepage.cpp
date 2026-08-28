#include "mailboxmodulepage.h"

#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QListWidget>
#include <QMessageBox>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSettings>
#include <QPushButton>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QUrlQuery>
#include <QUuid>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QSet>

namespace
{
QString createTableSql()
{
    return QStringLiteral(
        "CREATE TABLE IF NOT EXISTS inbox_messages ("
        "messageId TEXT PRIMARY KEY,"
        "sender TEXT NOT NULL,"
        "subject TEXT NOT NULL,"
        "body TEXT NOT NULL,"
        "category TEXT NOT NULL,"
        "recipient_scope TEXT NOT NULL DEFAULT 'broadcast',"
        "recipient_user_id TEXT,"
        "payload_json TEXT,"
        "expire_at TEXT,"
        "isRead INTEGER NOT NULL,"
        "receivedAt TEXT NOT NULL"
        ")");
}

QString createDeliveriesTableSql()
{
    return QStringLiteral(
        "CREATE TABLE IF NOT EXISTS inbox_deliveries ("
        "messageId TEXT NOT NULL,"
        "user_id TEXT NOT NULL,"
        "client_id TEXT NOT NULL,"
        "deliveredAt TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "PRIMARY KEY (messageId, user_id, client_id)"
        ")");
}

QString insertSql()
{
    return QStringLiteral(
        "INSERT INTO inbox_messages (messageId, sender, subject, body, category, recipient_scope, recipient_user_id, payload_json, expire_at, isRead, receivedAt) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(messageId) DO UPDATE SET "
        "sender = excluded.sender, subject = excluded.subject, body = excluded.body, "
        "category = excluded.category, recipient_scope = excluded.recipient_scope, recipient_user_id = excluded.recipient_user_id, "
        "payload_json = excluded.payload_json, expire_at = excluded.expire_at, isRead = excluded.isRead, receivedAt = excluded.receivedAt");
}

QString selectSql()
{
    return QStringLiteral(
        "SELECT messageId, sender, subject, body, category, recipient_scope, recipient_user_id, payload_json, expire_at, isRead, receivedAt "
        "FROM inbox_messages ORDER BY receivedAt DESC");
}

QString selectByIdSql()
{
    return QStringLiteral(
        "SELECT messageId, sender, subject, body, category, recipient_scope, recipient_user_id, payload_json, expire_at, isRead, receivedAt "
        "FROM inbox_messages WHERE messageId = ?");
}

QString deleteSql()
{
    return QStringLiteral("DELETE FROM inbox_messages WHERE messageId = ?");
}

QUrl buildMediaEndpointUrl(const QUrl& baseUrl, const QString& path)
{
    QUrl rel(path);
    return baseUrl.resolved(rel);
}

QString scopeLabel(const QString& scope)
{
    if (scope == QStringLiteral("private"))
    {
        return QObject::tr("私信");
    }
    if (scope == QStringLiteral("broadcast"))
    {
        return QObject::tr("广播");
    }
    return QObject::tr("站内信");
}
}

MailboxModulePage::MailboxModulePage(QWidget* parent)
    : QWidget(parent)
    , m_connectionName(QStringLiteral("QtMusicMailbox_%1")
                           .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))
    , m_networkManager(new QNetworkAccessManager(this))
    , m_summaryLabel(nullptr)
    , m_detailTitle(nullptr)
    , m_detailMeta(nullptr)
    , m_detailBody(nullptr)
    , m_inboxList(nullptr)
    , m_senderEdit(nullptr)
    , m_subjectEdit(nullptr)
    , m_bodyEdit(nullptr)
    , m_categoryCombo(nullptr)
    , m_receiveButton(nullptr)
    , m_refreshButton(nullptr)
    , m_markReadButton(nullptr)
    , m_deleteButton(nullptr)
    , m_backButton(nullptr)
{
    setObjectName("mailboxModulePage");
    setProperty("modulePage", true);

    if (!openDatabase() || !initSchema())
    {
        QMessageBox::warning(this, tr("站内信模块"), tr("数据库初始化失败：%1").arg(m_db.lastError().text()));
    }

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(24, 24, 24, 24);
    rootLayout->setSpacing(16);

    auto* headerCard = new QFrame(this);
    headerCard->setObjectName("mailboxHeader");
    auto* headerLayout = new QVBoxLayout(headerCard);
    headerLayout->setContentsMargins(22, 20, 22, 20);
    headerLayout->setSpacing(10);

    auto* titleLabel = new QLabel(tr("管理员站内信"), headerCard);
    titleLabel->setObjectName("mailboxTitle");

    m_summaryLabel = new QLabel(tr("用于接收注册欢迎、上传成功提醒、上传打回通知等管理员通知"), headerCard);
    m_summaryLabel->setObjectName("mailboxSummary");
    m_summaryLabel->setWordWrap(true);

    auto* formLayout = new QFormLayout;
    formLayout->setHorizontalSpacing(12);
    formLayout->setVerticalSpacing(10);
    m_senderEdit = new QLineEdit(headerCard);
    m_senderEdit->setPlaceholderText(tr("管理员或系统来源"));
    m_subjectEdit = new QLineEdit(headerCard);
    m_subjectEdit->setPlaceholderText(tr("消息主题"));
    m_categoryCombo = new QComboBox(headerCard);
    m_categoryCombo->addItem(tr("注册欢迎"), QStringLiteral("welcome"));
    m_categoryCombo->addItem(tr("上传成功提醒"), QStringLiteral("upload_success"));
    m_categoryCombo->addItem(tr("上传打回通知"), QStringLiteral("upload_reject"));
    m_categoryCombo->addItem(tr("系统通知"), QStringLiteral("system"));
    m_bodyEdit = new QTextEdit(headerCard);
    m_bodyEdit->setPlaceholderText(tr("消息正文"));
    m_bodyEdit->setMinimumHeight(100);

    formLayout->addRow(tr("来源"), m_senderEdit);
    formLayout->addRow(tr("主题"), m_subjectEdit);
    formLayout->addRow(tr("类别"), m_categoryCombo);
    formLayout->addRow(tr("正文"), m_bodyEdit);

    auto* actionRow = new QHBoxLayout;
    actionRow->setSpacing(10);
    m_receiveButton = new QPushButton(tr("拉取消息"), headerCard);
    m_refreshButton = new QPushButton(tr("刷新"), headerCard);
    m_markReadButton = new QPushButton(tr("标记已读"), headerCard);
    m_deleteButton = new QPushButton(tr("删除"), headerCard);
    m_backButton = new QPushButton(tr("返回"), headerCard);
    actionRow->addWidget(m_receiveButton);
    actionRow->addWidget(m_refreshButton);
    actionRow->addWidget(m_markReadButton);
    actionRow->addWidget(m_deleteButton);
    actionRow->addWidget(m_backButton);
    actionRow->addStretch();

    headerLayout->addWidget(titleLabel);
    headerLayout->addWidget(m_summaryLabel);
    headerLayout->addLayout(formLayout);
    headerLayout->addLayout(actionRow);

    auto* bodyLayout = new QHBoxLayout;
    bodyLayout->setSpacing(16);

    auto* listCard = new QFrame(this);
    listCard->setObjectName("mailboxListCard");
    auto* listLayout = new QVBoxLayout(listCard);
    listLayout->setContentsMargins(18, 18, 18, 18);
    listLayout->setSpacing(10);
    auto* inboxTitle = new QLabel(tr("收件箱"), listCard);
    m_inboxList = new QListWidget(listCard);
    listLayout->addWidget(inboxTitle);
    listLayout->addWidget(m_inboxList, 1);

    auto* detailCard = new QFrame(this);
    detailCard->setObjectName("mailboxDetailCard");
    auto* detailLayout = new QVBoxLayout(detailCard);
    detailLayout->setContentsMargins(18, 18, 18, 18);
    detailLayout->setSpacing(10);

    m_detailTitle = new QLabel(tr("请选择一条站内信查看详情"), detailCard);
    m_detailTitle->setObjectName("mailboxDetailTitle");
    m_detailTitle->setWordWrap(true);
    m_detailMeta = new QLabel(detailCard);
    m_detailMeta->setObjectName("mailboxMeta");
    m_detailMeta->setWordWrap(true);
    m_detailBody = new QTextEdit(detailCard);
    m_detailBody->setReadOnly(true);

    detailLayout->addWidget(m_detailTitle);
    detailLayout->addWidget(m_detailMeta);
    detailLayout->addWidget(m_detailBody, 1);

    bodyLayout->addWidget(listCard, 1);
    bodyLayout->addWidget(detailCard, 1);

    rootLayout->addWidget(headerCard);
    rootLayout->addLayout(bodyLayout, 1);

    connect(m_receiveButton, &QPushButton::clicked, this, &MailboxModulePage::simulateReceive);
    connect(m_refreshButton, &QPushButton::clicked, this, &MailboxModulePage::refreshInbox);
    connect(m_inboxList, &QListWidget::itemClicked, this, &MailboxModulePage::showDetails);
    connect(m_markReadButton, &QPushButton::clicked, this, &MailboxModulePage::markRead);
    connect(m_deleteButton, &QPushButton::clicked, this, &MailboxModulePage::deleteSelected);
    connect(m_backButton, &QPushButton::clicked, this, &MailboxModulePage::onBackClicked);

    reloadFromDatabase();
}

MailboxModulePage::~MailboxModulePage()
{
    if (m_db.isValid())
    {
        m_db.close();
    }
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connectionName);
}

QString MailboxModulePage::databasePath() const
{
    return QDir(qApp->applicationDirPath()).filePath(QStringLiteral("inbox.db"));
}

bool MailboxModulePage::openDatabase()
{
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                     m_connectionName);
    m_db.setDatabaseName(databasePath());
    return m_db.open();
}

bool MailboxModulePage::initSchema()
{
    QSqlQuery query(m_db);
    if (!query.exec(createTableSql()))
    {
        return false;
    }

    if (!query.exec(createDeliveriesTableSql()))
    {
        return false;
    }

    return ensureLegacyColumns();
}

bool MailboxModulePage::ensureLegacyColumns()
{
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("PRAGMA table_info(inbox_messages)")))
    {
        return false;
    }

    QStringList columns;
    while (query.next())
    {
        columns.append(query.value(1).toString());
    }

    const auto addColumn = [this](const QString& sql) {
        QSqlQuery alterQuery(m_db);
        return alterQuery.exec(sql);
    };

    if (!columns.contains(QStringLiteral("recipient_scope")))
    {
        if (!addColumn(QStringLiteral("ALTER TABLE inbox_messages ADD COLUMN recipient_scope TEXT NOT NULL DEFAULT 'broadcast'")))
        {
            return false;
        }
    }

    if (!columns.contains(QStringLiteral("recipient_user_id")))
    {
        if (!addColumn(QStringLiteral("ALTER TABLE inbox_messages ADD COLUMN recipient_user_id TEXT")))
        {
            return false;
        }
    }

    if (!columns.contains(QStringLiteral("payload_json")))
    {
        if (!addColumn(QStringLiteral("ALTER TABLE inbox_messages ADD COLUMN payload_json TEXT")))
        {
            return false;
        }
    }

    if (!columns.contains(QStringLiteral("expire_at")))
    {
        if (!addColumn(QStringLiteral("ALTER TABLE inbox_messages ADD COLUMN expire_at TEXT")))
        {
            return false;
        }
    }

    return true;
}

QString MailboxModulePage::categoryName(const QString& category) const
{
    if (category == QStringLiteral("welcome")) return tr("注册欢迎");
    if (category == QStringLiteral("upload_success")) return tr("上传成功提醒");
    if (category == QStringLiteral("upload_reject")) return tr("上传打回通知");
    if (category == QStringLiteral("broadcast")) return tr("广播消息");
    if (category == QStringLiteral("private")) return tr("私信");
    return tr("系统通知");
}

QString MailboxModulePage::clientId() const
{
    QSettings settings(QStringLiteral("QtMusic"), QStringLiteral("QtMusic"));
    QString id = settings.value(QStringLiteral("mailbox/client_id")).toString().trimmed();
    if (id.isEmpty())
    {
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        settings.setValue(QStringLiteral("mailbox/client_id"), id);
    }
    return id;
}

void MailboxModulePage::simulateReceive()
{
    refreshInbox();
}

void MailboxModulePage::setServerContext(const QString& serverBaseUrl,
                                         const QString& authToken,
                                         const QString& userId,
                                         const QString& username)
{
    const QString nextBaseUrl = serverBaseUrl.trimmed();
    const QString nextToken = authToken.trimmed();
    const QString nextUserId = userId.trimmed();
    const QString nextUsername = username.trimmed();
    if (m_mediaBaseUrl != nextBaseUrl
        || m_authToken != nextToken
        || m_userId != nextUserId
        || m_username != nextUsername)
    {
        ++m_contextRevision;
        const QList<QNetworkReply*> replies =
            m_networkManager->findChildren<QNetworkReply*>();
        for (QNetworkReply* reply : replies)
        {
            if (reply && reply->isRunning())
            {
                reply->abort();
            }
        }
    }

    m_mediaBaseUrl = nextBaseUrl;
    m_authToken = nextToken;
    m_userId = nextUserId;
    m_username = nextUsername;
    if (m_authToken.isEmpty() && m_summaryLabel)
    {
        m_summaryLabel->setText(tr("请先登录后查看和同步站内信。"));
    }
}

void MailboxModulePage::pullInboxFromServer()
{
    if (m_mediaBaseUrl.trimmed().isEmpty()
        || m_authToken.isEmpty()
        || !m_networkManager)
    {
        return;
    }

    const QUrl endpoint = buildMediaEndpointUrl(QUrl(m_mediaBaseUrl), QStringLiteral("/inbox/pull"));
    QUrl requestUrl(endpoint);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("client_id"), clientId());
    query.addQueryItem(QStringLiteral("limit"), QStringLiteral("20"));
    if (!m_userId.isEmpty())
    {
        query.addQueryItem(QStringLiteral("user_id"), m_userId);
    }
    if (!m_username.isEmpty())
    {
        query.addQueryItem(QStringLiteral("username"), m_username);
    }
    requestUrl.setQuery(query);

    QNetworkRequest request(requestUrl);
    request.setRawHeader("Accept", "application/json");
    if (!m_authToken.trimmed().isEmpty())
    {
        request.setRawHeader("Authorization", QByteArray("Bearer ") + m_authToken.toUtf8());
    }
    if (!m_userId.isEmpty())
    {
        request.setRawHeader("X-User-Id", m_userId.toUtf8());
    }
    if (!m_username.isEmpty())
    {
        request.setRawHeader("X-Username", m_username.toUtf8());
    }

    const quint64 requestContextRevision = m_contextRevision;
    QNetworkReply* reply = m_networkManager->get(request);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, requestContextRevision]() {
        if (requestContextRevision != m_contextRevision)
        {
            reply->deleteLater();
            return;
        }

        const QByteArray bytes = reply->readAll();
        if (reply->error() != QNetworkReply::NoError)
        {
            qWarning() << "站内信拉取失败:" << reply->errorString();
            reply->deleteLater();
            return;
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject())
        {
            qWarning() << "站内信响应解析失败:" << parseError.errorString();
            reply->deleteLater();
            return;
        }

        const QJsonObject root = document.object();
        if (root.value(QStringLiteral("code")).toInt(5000) != 0)
        {
            qWarning() << "站内信拉取接口返回错误:" << root.value(QStringLiteral("message")).toString();
            reply->deleteLater();
            return;
        }

        const QJsonObject payload = root.value(QStringLiteral("payload")).toObject();
        QJsonArray items = payload.value(QStringLiteral("items")).toArray();
        if (items.isEmpty())
        {
            items = root.value(QStringLiteral("items")).toArray();
        }
        for (const QJsonValue& value : items)
        {
            upsertMessage(value.toObject());
        }

        reloadFromDatabase();
        reply->deleteLater();
    });
}

void MailboxModulePage::refreshInbox()
{
    reloadFromDatabase();
    if (m_authToken.isEmpty())
    {
        m_summaryLabel->setText(tr("请先登录后查看和同步站内信。"));
        return;
    }
    pullInboxFromServer();
}

void MailboxModulePage::reloadFromDatabase()
{
    m_inboxList->clear();
    if (!m_db.isOpen())
    {
        m_summaryLabel->setText(tr("站内信数据库未打开。"));
        return;
    }

    QSqlQuery query(m_db);
    if (!query.exec(selectSql()))
    {
        m_summaryLabel->setText(tr("读取站内信失败：%1").arg(query.lastError().text()));
        return;
    }

    while (query.next())
    {
        const QString messageId = query.value(0).toString();
        const QString sender = query.value(1).toString();
        const QString subject = query.value(2).toString();
        const QString category = query.value(4).toString();
        const QString scope = query.value(5).toString();
        const bool isRead = query.value(9).toInt() != 0;
        const QString receivedAt = query.value(10).toString();

        auto* item = new QListWidgetItem;
        item->setData(Qt::UserRole, messageId);
        item->setText(QStringLiteral("[%1][%2] %3 - %4")
                          .arg(isRead ? tr("已读") : tr("未读"), scopeLabel(scope), sender, subject));
        item->setToolTip(tr("类别：%1\n时间：%2").arg(categoryName(category), receivedAt));
        m_inboxList->addItem(item);
    }

    m_summaryLabel->setText(tr("当前共有 %1 条站内信。客户端ID：%2").arg(m_inboxList->count()).arg(clientId()));

    if (m_inboxList->count() > 0)
    {
        showDetails(m_inboxList->item(0));
    }
    else
    {
        m_selectedMessageId.clear();
        m_detailTitle->setText(tr("暂无站内信"));
        m_detailMeta->clear();
        m_detailBody->clear();
    }
}

void MailboxModulePage::upsertMessage(const QJsonObject& item)
{
    const auto stringValue = [&item](const QString& primary, const QString& fallback, const QString& defaultValue = QString()) {
        const QString first = item.value(primary).toString().trimmed();
        if (!first.isEmpty())
        {
            return first;
        }

        const QString second = item.value(fallback).toString().trimmed();
        return second.isEmpty() ? defaultValue : second;
    };

    const QString messageId = stringValue(QStringLiteral("messageId"), QStringLiteral("message_id"));
    if (messageId.isEmpty())
    {
        return;
    }

    const auto jsonText = [](const QJsonValue& value) {
        if (value.isObject())
        {
            return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
        }
        if (value.isArray())
        {
            return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
        }
        return value.isNull() ? QString() : value.toVariant().toString();
    };

    QSqlQuery query(m_db);
    query.prepare(insertSql());
    query.addBindValue(messageId);
    query.addBindValue(stringValue(QStringLiteral("sender"), QStringLiteral("source"), QStringLiteral("system")));
    query.addBindValue(stringValue(QStringLiteral("subject"), QStringLiteral("title"), tr("站内信")));
    query.addBindValue(stringValue(QStringLiteral("body"), QStringLiteral("content")));
    query.addBindValue(stringValue(QStringLiteral("category"), QStringLiteral("type"), QStringLiteral("system")));
    query.addBindValue(stringValue(QStringLiteral("recipientScope"), QStringLiteral("recipient_scope"), QStringLiteral("broadcast")));
    query.addBindValue(stringValue(QStringLiteral("recipientUserId"), QStringLiteral("recipient_user_id")));
    query.addBindValue(jsonText(item.value(QStringLiteral("payload"))));
    query.addBindValue(item.value(QStringLiteral("expire_at")).toString());
    const bool isRead = item.contains(QStringLiteral("isRead"))
                            ? item.value(QStringLiteral("isRead")).toBool(false)
                            : item.value(QStringLiteral("is_read")).toBool(false);
    query.addBindValue(isRead ? 1 : 0);
    query.addBindValue(stringValue(QStringLiteral("receivedAt"),
                                   QStringLiteral("received_at"),
                                   QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)));
    if (!query.exec())
    {
        qWarning() << "站内信写入失败:" << query.lastError().text();
    }
}

void MailboxModulePage::showDetails(QListWidgetItem* item)
{
    if (!item)
    {
        return;
    }

    const QString messageId = item->data(Qt::UserRole).toString();
    QSqlQuery query(m_db);
    query.prepare(selectByIdSql());
    query.addBindValue(messageId);
    if (!query.exec() || !query.next())
    {
        return;
    }

    m_selectedMessageId = messageId;
    const QString sender = query.value(1).toString();
    const QString subject = query.value(2).toString();
    const QString body = query.value(3).toString();
    const QString category = query.value(4).toString();
    const QString scope = query.value(5).toString();
    const QString recipientUserId = query.value(6).toString();
    const QString payloadJson = query.value(7).toString();
    const QString expireAt = query.value(8).toString();
    const bool isRead = query.value(9).toInt() != 0;
    const QString receivedAt = query.value(10).toString();

    m_detailTitle->setText(subject);
    m_detailMeta->setText(tr("来源：%1\n类别：%2\n范围：%3\n接收用户：%4\n状态：%5\n时间：%6\n过期时间：%7")
                              .arg(sender,
                                   categoryName(category),
                                   scopeLabel(scope),
                                   recipientUserId.isEmpty() ? tr("全部") : recipientUserId,
                                   isRead ? tr("已读") : tr("未读"),
                                   receivedAt,
                                   expireAt.isEmpty() ? tr("无") : expireAt));
    if (body.trimmed().isEmpty() && !payloadJson.trimmed().isEmpty())
    {
        m_detailBody->setPlainText(payloadJson);
    }
    else
    {
        m_detailBody->setPlainText(body);
    }
}

void MailboxModulePage::markRead()
{
    if (m_selectedMessageId.isEmpty())
    {
        return;
    }

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE inbox_messages SET isRead = 1 WHERE messageId = ?"));
    query.addBindValue(m_selectedMessageId);
    if (query.exec())
    {
        refreshInbox();
    }
}

void MailboxModulePage::deleteSelected()
{
    if (m_selectedMessageId.isEmpty())
    {
        return;
    }

    QSqlQuery query(m_db);
    query.prepare(deleteSql());
    query.addBindValue(m_selectedMessageId);
    if (query.exec())
    {
        m_selectedMessageId.clear();
        refreshInbox();
    }
}

void MailboxModulePage::onBackClicked()
{
    emit backRequested();
}

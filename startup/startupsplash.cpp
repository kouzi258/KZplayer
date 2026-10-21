#include "startupsplash.h"

#include "themeruntime.h"

#include <QApplication>
#include <QCloseEvent>
#include <QEventLoop>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMovie>
#include <QProgressBar>
#include <QScreen>
#include <QThread>
#include <QVBoxLayout>

#include <exception>
#include <memory>

static void initializeStartupResources()
{
    Q_INIT_RESOURCE(startup);
}

StartupSplash::StartupSplash(QWidget* parent)
    : QWidget(parent, Qt::SplashScreen | Qt::FramelessWindowHint)
{
    initializeStartupResources();
    setObjectName(QStringLiteral("startupSplash"));
    setWindowTitle(QStringLiteral("QtMusic"));
    setProperty("surfaceRole", QStringLiteral("window"));
    setAttribute(Qt::WA_TranslucentBackground);
    resize(480, 380);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    auto* card = new QFrame(this);
    card->setObjectName(QStringLiteral("startupSplashCard"));
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(36, 28, 36, 28);
    layout->setSpacing(12);
    auto* title = new QLabel(QStringLiteral("QtMusic"), card);
    title->setObjectName(QStringLiteral("startupBrand"));
    title->setAlignment(Qt::AlignCenter);
    QFont titleFont = title->font();
    titleFont.setPointSize(25);
    titleFont.setBold(true);
    title->setFont(titleFont);
    layout->addWidget(title);

    auto* animation = new QLabel(card);
    animation->setObjectName(QStringLiteral("startupAnimation"));
    animation->setFixedSize(240, 160);
    animation->setAlignment(Qt::AlignCenter);
    m_movie = new QMovie(QStringLiteral(":/startup/loading.gif"), QByteArray(), this);
    m_movie->setCacheMode(QMovie::CacheAll);
    if (m_movie->isValid())
    {
        animation->setMovie(m_movie);
        m_movie->start();
    }
    else
    {
        animation->setText(QStringLiteral("♫"));
    }
    layout->addWidget(animation, 0, Qt::AlignHCenter);

    auto* statusRow = new QHBoxLayout;
    m_status = new QLabel(card);
    m_status->setObjectName(QStringLiteral("startupStatus"));
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    m_percent = new QLabel(card);
    m_percent->setObjectName(QStringLiteral("startupPercent"));
    m_percent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    statusRow->addWidget(m_status, 1);
    statusRow->addWidget(m_percent);
    layout->addLayout(statusRow);
    m_progress = new QProgressBar(card);
    m_progress->setObjectName(QStringLiteral("startupProgress"));
    m_progress->setAccessibleName(tr("软件加载进度"));
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(6);
    layout->addWidget(m_progress);
    m_detail = new QLabel(card);
    m_detail->setObjectName(QStringLiteral("startupDetail"));
    m_detail->setTextFormat(Qt::PlainText);
    m_detail->setWordWrap(true);
    m_detail->setMinimumHeight(38);
    layout->addWidget(m_detail);
    root->addWidget(card);

    auto& theme = ThemeRuntime::instance();
    const QString background = theme.token(QStringLiteral("color.windowBg"), QStringLiteral("#0d131a")).toString();
    const QString border = theme.token(QStringLiteral("color.border"), QStringLiteral("#526c85")).toString();
    const QString secondary = theme.token(QStringLiteral("color.textSecondary"), QStringLiteral("#b3beca")).toString();
    const QString accent = theme.token(QStringLiteral("color.accent"), QStringLiteral("#6f8cff")).toString();
    const QString track = theme.token(QStringLiteral("color.elevatedBg"), QStringLiteral("#223445")).toString();
    setStyleSheet(QStringLiteral(
        "QFrame#startupSplashCard { background:%1; border:1px solid %2; border-radius:18px; }"
        "QLabel#startupDetail, QLabel#startupPercent { color:%3; }"
        "QProgressBar#startupProgress { background:%5; border:0; border-radius:3px; }"
        "QProgressBar#startupProgress::chunk { background:%4; border-radius:3px; }")
        .arg(background, border, secondary, accent, track));
    theme.registerWidget(this);
    setStage(0, tr("正在启动"), tr("首次启动会准备播放组件，完成后自动进入。"));
    if (auto* screen = QGuiApplication::primaryScreen())
        move(screen->availableGeometry().center() - rect().center());
}

void StartupSplash::updateText(const QString& status, const QString& detail)
{
    m_status->setText(status);
    m_detail->setText(detail.isEmpty() ? tr("请稍候，加载完成后自动进入。") : detail);
    repaint();
}

void StartupSplash::setStage(int progress, const QString& status, const QString& detail)
{
    m_lastProgress = qMax(m_lastProgress, qBound(0, progress, 100));
    m_progress->setRange(0, 100);
    m_progress->setValue(m_lastProgress);
    m_percent->setText(QStringLiteral("%1%").arg(m_lastProgress));
    updateText(status, detail);
}

void StartupSplash::setBusyStage(const QString& status, const QString& detail)
{
    m_progress->setRange(0, 0);
    m_percent->setText(tr("加载中"));
    updateText(status, detail);
}

QString StartupSplash::runBackgroundTask(const std::function<void()>& task)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (m_runningTask) return tr("已有加载任务正在执行。");
    m_runningTask = true;
    QString error;
    auto worker = std::unique_ptr<QThread>(QThread::create([&]() {
        try { task(); }
        catch (const std::exception& failure) { error = QString::fromUtf8(failure.what()); }
        catch (...) { error = tr("加载时发生未知错误。"); }
    }));
    worker->setObjectName(QStringLiteral("QtMusicStartupWorker"));
    QEventLoop loop;
    connect(worker.get(), &QThread::finished, &loop, &QEventLoop::quit);
    worker->start();
    loop.exec();
    worker->wait();
    m_runningTask = false;
    return error;
}

void StartupSplash::complete(QWidget* mainWindow)
{
    if (m_runningTask) return;
    setStage(100, tr("准备就绪"));
    if (mainWindow)
    {
        mainWindow->show();
        // The host is fully constructed now; let its first frame replace the splash.
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }
    m_movie->stop();
    m_complete = true;
    close();
}

void StartupSplash::closeEvent(QCloseEvent* event)
{
    // Native initialization cannot be interrupted safely by closing this window.
    if (!m_complete) event->ignore();
    else QWidget::closeEvent(event);
}

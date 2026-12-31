#include "startupsplash.h"

#include "themeruntime.h"
#include "widgets/libraryart.h"
#include "widgets/musicprogress.h"
#include "widgets/uimotion.h"
#include "widgets/vinyldisc.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDynamicPropertyChangeEvent>
#include <QEventLoop>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QScreen>
#include <QThread>
#include <QTimer>

#include <cmath>
#include <exception>
#include <memory>

namespace {
QColor translucent(QColor color, int opacity)
{
    color.setAlpha(opacity);
    return color;
}
}

StartupSplash::StartupSplash(QWidget* parent)
    : QWidget(parent, Qt::SplashScreen | Qt::FramelessWindowHint)
{
    setObjectName(QStringLiteral("startupSplash"));
    setWindowTitle(QStringLiteral("QtMusic"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_QuitOnClose, false);
    setFixedSize(548, 322);
    ThemeRuntime::instance().registerWidget(this);

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("startupStatus"));
    m_status->setTextFormat(Qt::PlainText);
    m_status->setGeometry(40,205,368,28);
    m_percent = new QLabel(this);
    m_percent->setObjectName(QStringLiteral("startupPercent"));
    m_percent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_percent->setGeometry(411,205,97,28);
    m_progress = new MusicProgress(this);
    m_progress->setObjectName(QStringLiteral("startupProgress"));
    m_progress->setAccessibleName(tr("软件加载进度"));
    m_progress->setGeometry(40,245,468,5);
    m_detail = new QLabel(this);
    m_detail->setObjectName(QStringLiteral("startupDetail"));
    m_detail->setTextFormat(Qt::PlainText);
    m_detail->setGeometry(40,260,468,29);

    const auto& theme = ThemeRuntime::instance();
    setStyleSheet(QStringLiteral(
        "QLabel { background:transparent; border:none; padding:0; }"
        "QLabel#startupStatus { font-size:16px; font-weight:600; color:%1; }"
        "QLabel#startupDetail { font-size:13px; color:%2; }"
        "QLabel#startupPercent { font-size:14px; font-weight:600; color:%3; }")
        .arg(theme.token("color.textPrimary","#292824").toString(),
             theme.token("color.textSecondary","#6f6a61").toString(),
             theme.token("color.accent","#af482c").toString()));
    m_frames = new QTimer(this);
    m_frames->setObjectName(QStringLiteral("startupAnimation"));
    m_frames->setTimerType(Qt::PreciseTimer);
    m_frames->setInterval(16);
    connect(m_frames, &QTimer::timeout, this, [this] { update(38,23,493,172); });
    qApp->installEventFilter(this);
    setStage(0, tr("正在启动"));
    if (auto* screen = QGuiApplication::primaryScreen())
        move(screen->availableGeometry().center() - rect().center());
}

void StartupSplash::renderLandscape()
{
    const auto& theme = ThemeRuntime::instance();
    const QColor paper(theme.token("color.windowBg","#fcfbf8").toString());
    const bool night = paper.lightness() < 135;
    const QColor sky = night ? QColor("#223340") : QColor("#fae8ce");
    m_landscape = QPixmap(size()*devicePixelRatioF());
    m_landscape.setDevicePixelRatio(devicePixelRatioF());
    m_landscape.fill(Qt::transparent);
    QPainter p(&m_landscape);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.setPen(Qt::NoPen);
    const QRectF card = QRectF(rect()).adjusted(12,10,-12,-14);
    for (int i=10; i>0; --i) {
        p.setBrush(QColor(19,23,29,3+(10-i)/2));
        p.drawRoundedRect(card.adjusted(-i,3-i,i,3+i),22+i,22+i);
    }
    QPainterPath path;
    path.addRoundedRect(card,22,22);
    p.setClipPath(path);
    p.fillRect(card, paper);
    const QRectF stage(12,10,524,181);
    p.fillRect(stage,sky);
    const QPixmap lake(LibraryArt::image(paper,{}));
    if (!lake.isNull()) {
        const auto src=stage.size().scaled(lake.size(),Qt::KeepAspectRatio);
        p.drawPixmap(stage,lake,QRectF((lake.width()-src.width())*.5,
                    (lake.height()-src.height())*.53,src.width(),src.height()));
    }
    QLinearGradient haze(stage.topLeft(), stage.topRight());
    haze.setColorAt(0,sky);
    haze.setColorAt(.22,translucent(sky,248));
    haze.setColorAt(.46,translucent(sky,168));
    haze.setColorAt(.78,translucent(sky,5));
    p.fillRect(stage,haze);
    QLinearGradient shore(0,141,0,191);
    shore.setColorAt(0,translucent(paper,0));
    shore.setColorAt(1,paper);
    p.fillRect(QRectF(12,141,524,50),shore);
    p.setClipping(false);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(128,121,111,62),1));
    p.drawPath(path);
    QFont wordmark(QStringLiteral("Georgia"));
    wordmark.setPixelSize(48);
    wordmark.setWeight(QFont::Bold);
    wordmark.setLetterSpacing(QFont::AbsoluteSpacing,-.55);
    p.setFont(wordmark);
    p.setPen(night?QColor("#ffefda"):QColor("#2e2822"));
    p.drawText(QPointF(41,108),QStringLiteral("QtMusic"));
}

void StartupSplash::paintEvent(QPaintEvent*)
{
    if (m_landscape.isNull() || m_landscape.devicePixelRatio() != devicePixelRatioF())
        renderLandscape();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.drawPixmap(0,0,m_landscape);
    const bool moving = m_clock.isValid();
    const qreal t = moving ? m_clock.elapsed()/1000. : 0.;
    const qreal reveal = moving ? 1 - std::pow(qMax(0.,1-t/.56),3) : 1;
    const bool night = palette().color(QPalette::Window).lightness()<135;
    const QColor accent = palette().color(QPalette::Highlight);
    p.setPen(QPen(accent,2.6,Qt::SolidLine,Qt::RoundCap));
    for (int i=0; i<14; ++i) {
        const qreal wave = std::sin(t*4.7-i*.54);
        const qreal length = 1.1+(3.8+wave*3.7)*std::sin(.35+i*.21);
        p.drawLine(QPointF(47+i*5,138-length),QPointF(47+i*5,138+length));
    }
    p.translate(416,102+11*(1-reveal));
    p.scale(1.13,1.13);
    drawSleevedRecord(p,accent,t/5.5,night,reveal);
}

void StartupSplash::syncMotion()
{
    if (!m_complete && UiMotion::enabled(this)) {
        if (!m_frames->isActive()) {
            m_clock.start();
            m_frames->start();
        }
    } else {
        m_frames->stop();
        m_clock.invalidate();
    }
    update();
}

bool StartupSplash::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == qApp && event->type() == QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName()=="qtMusicReducedMotion")
        syncMotion();
    return QWidget::eventFilter(watched,event);
}

void StartupSplash::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    syncMotion();
}

void StartupSplash::hideEvent(QHideEvent* event)
{
    m_frames->stop();
    m_clock.invalidate();
    QWidget::hideEvent(event);
}

void StartupSplash::updateText(const QString& status, const QString& detail)
{
    m_status->setText(status);
    m_detail->setText(detail);
    m_status->setAccessibleName(status);
    // Some late startup stages construct GUI objects synchronously.
    // Paint the current time without dispatching a nested UI event loop.
    if (isVisible()) repaint();
}

void StartupSplash::setStage(int progress, const QString& status, const QString& detail)
{
    m_lastProgress = qMax(m_lastProgress, qBound(0,progress,100));
    m_progress->setProgress(m_lastProgress,100);
    m_percent->setText(QStringLiteral("%1%").arg(m_lastProgress));
    updateText(status,detail);
}

void StartupSplash::setBusyStage(const QString& status, const QString& detail)
{
    m_progress->setBusy();
    m_percent->setText(tr("加载中"));
    updateText(status,detail);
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
    if (m_runningTask || m_complete) return;
    setStage(100, tr("准备就绪"));
    if (mainWindow)
    {
        mainWindow->show();
        // The host is fully constructed now; let its first frame replace the splash.
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }
    m_complete = true;
    m_frames->stop();
    if (!mainWindow || !UiMotion::enabled(this) || QGuiApplication::platformName()=="offscreen") {
        close();
        return;
    }
    // The main window is already usable. Never hold startup for an effect.
    setAttribute(Qt::WA_TransparentForMouseEvents);
    auto* fade = new QPropertyAnimation(this,"windowOpacity",this);
    fade->setDuration(165);
    fade->setStartValue(1.);
    fade->setEndValue(0.);
    fade->setEasingCurve(QEasingCurve::OutCubic);
    connect(fade,&QPropertyAnimation::finished,this,&QWidget::close);
    fade->start(QAbstractAnimation::DeleteWhenStopped);
}

void StartupSplash::closeEvent(QCloseEvent* event)
{
    // Native initialization cannot be interrupted safely by closing this window.
    if (!m_complete) event->ignore();
    else QWidget::closeEvent(event);
}

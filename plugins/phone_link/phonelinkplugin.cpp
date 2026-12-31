#include "phonelinkplugin.h"
#include "phonelinkserver.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "widgets/pageinsets.h"
#include "widgets/uimotion.h"
#include <QEnterEvent>
#include <QComboBox>
#include <QCheckBox>
#include <QFrame>
#include <QNetworkInterface>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <cmath>

namespace {
class LinkArt final : public QWidget
{
public:
    explicit LinkArt(QWidget* parent) : QWidget(parent)
    {
        setObjectName(QStringLiteral("phoneLinkArt"));
        setFixedSize(144,84);
        m_note.setObjectName(QStringLiteral("phoneNoteFlight"));
        m_note.setDuration(860);
        m_note.setLoopCount(-1);
        m_note.setStartValue(0.0);
        m_note.setEndValue(1.0);
        connect(&m_note, &QVariantAnimation::valueChanged, this, [this] {
            if (!UiMotion::enabled(this)) m_note.stop();
            update();
        });
    }
protected:
    void enterEvent(QEnterEvent* event) override
    {
        QWidget::enterEvent(event);
        if (UiMotion::enabled(this) && m_note.state() == QAbstractAnimation::Stopped)
            m_note.start();
    }
    void leaveEvent(QEvent* event) override
    {
        m_note.stop();
        update();
        QWidget::leaveEvent(event);
    }
    void hideEvent(QHideEvent* event) override
    {
        m_note.stop();
        QWidget::hideEvent(event);
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const auto ink = palette().color(QPalette::WindowText);
        const QPixmap scene(ink.lightness()>150 ? ":/styles/scenes/lake-nocturne.png" : ":/styles/scenes/lake-sunset.png");
        p.setPen(QPen(ink,3,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(54,62,54,73); p.drawLine(37,74,71,74);
        const auto screen = [&](QRectF frame, int radius) {
            QPainterPath path; path.addRoundedRect(frame,radius,radius);
            p.save(); p.setClipPath(path);
            p.fillPath(path,palette().brush(QPalette::Highlight));
            if (!scene.isNull()) {
                const qreal w = scene.height()*frame.width()/frame.height();
                p.drawPixmap(frame,scene,QRectF((scene.width()-w)*.8,0,w,scene.height()));
            }
            p.restore(); p.drawPath(path);
        };
        screen(QRectF(7,7,102,55),5);
        const qreal t = m_note.state() == QAbstractAnimation::Running ? m_note.currentValue().toReal() : 0;
        const qreal bounce = std::sin(3.14159265 * qBound(0.0, (t - 0.62) / 0.38, 1.0));
        p.save();
        p.translate(111, 52 - 6 * bounce);
        p.rotate(6 * bounce);
        p.translate(-111, -52);
        screen(QRectF(94,23,34,57),6);
        p.setPen(QPen(Qt::white,2,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(107,74,115,74);
        p.restore();
        if (t <= 0 || t >= 0.83) return;

        // Decorative transfer, independent of the server and pairing controls.
        const qreal progress = t / 0.83;
        const auto flight = std::sin(3.14159265 * progress);
        const auto size = qMin(1.0, 2.3 * flight);
        p.translate(48 + 63 * progress, 39 + 11 * progress - 29 * flight);
        p.rotate(-18 + 36 * progress);
        p.scale(size, size);
        p.setPen(Qt::NoPen);
        p.setBrush(palette().color(QPalette::Highlight));
        p.drawEllipse(QPointF(), 11, 11);
        const auto noteInk = palette().color(QPalette::HighlightedText);
        p.setPen(QPen(noteInk, 2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(0.5, 3), QPointF(0.5, -5));
        p.drawLine(QPointF(0.5, -5), QPointF(4.5, -3));
        p.setBrush(noteInk);
        p.drawEllipse(QPointF(-1.8, 3), 2.2, 1.8);
    }
private:
    QVariantAnimation m_note{this};
};
}

PhoneLinkPlugin::~PhoneLinkPlugin() { cleanup(); }
bool PhoneLinkPlugin::initialize()
{
    if (m_page) return true;
    auto* host = dynamic_cast<IHostCapabilityProvider*>(m_core);
    auto* playback = host ? qobject_cast<IPhonePlayback*>(host->hostCapability(PluginCapabilities::PhonePlayback)) : nullptr;
    if (!playback) return false;
    m_server = new PhoneLinkServer(playback,this);
    m_server->setRateProvider(host->hostCapability(PluginCapabilities::PlaybackRate));
    m_server->setAssistantProvider(host->hostCapability(PluginCapabilities::AssistantChat));
    auto* page = new QWidget;
    m_page = page;
    page->setObjectName("phoneLinkPage");
    page->setProperty("pluginPage",true);
    auto* layout = new QVBoxLayout(page);
    PageInsets::apply(page,680);
    layout->addStretch();
    auto* title = new QLabel(tr("手机联动"),page);
    title->setAlignment(Qt::AlignCenter);
    title->setProperty("textRole","title");
    layout->addWidget(title);
    auto* card = new QFrame(page);
    card->setProperty("surfaceRole","panel");
    auto* box = new QVBoxLayout(card);
    box->setContentsMargins(26,22,26,24); box->setSpacing(14);
    box->addWidget(new LinkArt(card),0,Qt::AlignHCenter);
    auto* state = new QLabel(card);
    state->setAlignment(Qt::AlignCenter);
    state->setProperty("textRole","title");
    box->addWidget(state);
    auto* info = new QLabel(card);
    info->setWordWrap(true); info->setAlignment(Qt::AlignCenter);
    box->addWidget(info);
    auto* addresses = new QComboBox(card);
    addresses->setMinimumContentsLength(16);
    addresses->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->addWidget(addresses);
    auto* allowChat = new QCheckBox(tr("允许小汐控制电脑上的音乐和插件"),card);
    allowChat->setObjectName("phoneLinkAssistant");
    box->addWidget(allowChat,0,Qt::AlignHCenter);
    auto* allowReceive = new QCheckBox(tr("允许手机发送音频到电脑曲库"),card);
    allowReceive->setObjectName("phoneReceive");
    box->addWidget(allowReceive,0,Qt::AlignHCenter);
    auto* buttons = new QHBoxLayout;
    auto* reload = new QPushButton(tr("刷新网络"),card);
    auto* cancel = new QPushButton(card);
    auto* approve = new QPushButton(tr("号码一致，允许连接"),card);
    auto* start = new QPushButton(card);
    start->setObjectName("phoneLinkToggle");
    start->setProperty("primary",true);
    approve->setObjectName("phoneLinkApprove");
    approve->setProperty("primary",true);
    for (auto* b : {reload,cancel,approve,start}) { b->setCursor(Qt::PointingHandCursor); buttons->addWidget(b); }
    box->addLayout(buttons);
    layout->addWidget(card);
    auto* privacy = new QLabel(page);
    privacy->setProperty("textRole","secondary"); privacy->setWordWrap(true);
    privacy->setAlignment(Qt::AlignCenter);
    layout->addWidget(privacy);
    layout->addStretch(2);
    const auto refresh = [=] {
        const bool on = m_server->active(), connected = m_server->paired(), pending = !m_server->code().isEmpty();
        allowChat->setVisible(pending && m_server->assistantAvailable());
        allowReceive->setVisible(pending && m_server->inboxAvailable());
        if (!pending) allowReceive->setChecked(false);
        addresses->setVisible(!pending);
        if (!pending) allowChat->setChecked(true);
        privacy->setText(pending && m_server->assistantAvailable()
            ? tr("勾选后，手机消息会发给电脑配置的模型。\n小汐可调用当前工具，包括修改音量、创建歌单等。")
            : connected && m_server->assistantEnabled()
            ? tr("小汐已授权。断开连接后清除手机会话并停止待处理请求。")
            : tr("配对后，手机可以遥控播放、收听和下载电脑曲库音乐。\n关闭联动即可撤销访问。"));
        state->setText(pending ? m_server->code() : connected ? tr("已连接") : on ? tr("等待手机连接") : tr("在手机上听"));
        info->setText(pending ? tr("请核对手机上的六位数字。来自 %1，75 秒内有效。").arg(m_server->peer())
            : connected ? tr("手机 %1  ·  %2").arg(m_server->peer(),m_server->receivingAllowed()?tr("可发送音乐到电脑"):tr("可遥控和下载音乐"))
            : on ? tr("打开手机上的 QtMusic，选择「连接电脑」。若没有自动发现，请输入下方的 IP 地址。")
            : !m_server->error.isEmpty() ? m_server->error
            : !addresses->count() ? tr("暂未发现局域网，请连接 Wi-Fi 后刷新。")
            : tr("让电脑和手机连接同一个 Wi-Fi，然后开启联动。"));
        addresses->setEnabled(!on);
        start->setText(on ? tr("关闭联动") : tr("开启联动"));
        start->setEnabled(on || addresses->count());
        approve->setVisible(pending);
        cancel->setVisible(pending || connected);
        cancel->setText(pending ? tr("拒绝") : tr("断开手机"));
        reload->setVisible(!on);
    };
    const auto scan = [=] {
        if (m_server->active()) return;
        addresses->clear();
        m_server->error.clear();
        for (const auto& iface : QNetworkInterface::allInterfaces()) {
            if (!iface.flags().testFlag(QNetworkInterface::IsRunning) || iface.flags().testFlag(QNetworkInterface::IsLoopBack)) continue;
            for (const auto& e : iface.addressEntries()) {
                if (e.ip().protocol()!=QAbstractSocket::IPv4Protocol || !e.ip().isPrivateUse()) continue;
                addresses->insertItem(iface.type()==QNetworkInterface::Wifi ? 0 : addresses->count(),
                    e.ip().toString()+"    "+iface.humanReadableName(),QStringList{e.ip().toString(),e.broadcast().toString()});
            }
        }
        addresses->setCurrentIndex(0);
        refresh();
    };
    connect(m_server,&PhoneLinkServer::changed,page,refresh);
    connect(reload,&QPushButton::clicked,page,scan);
    connect(start,&QPushButton::clicked,page,[=] {
        if (m_server->active()) { m_server->stop(); return; }
        const auto data = addresses->currentData().toStringList();
        if (!m_server->start(QHostAddress(data.value(0)),QHostAddress(data.value(1)))) refresh();
    });
    connect(cancel,&QPushButton::clicked,m_server,&PhoneLinkServer::revoke);
    connect(approve,&QPushButton::clicked,page,[=] { m_server->approve(allowChat->isChecked(),allowReceive->isChecked()); });
    scan();
    return true;
}
bool PhoneLinkPlugin::startPlugin()
{
    if (!initialize()) return false;
    m_page->setEnabled(true);
    return true;
}
bool PhoneLinkPlugin::stopPlugin()
{
    if (m_server) m_server->stop();
    if (m_page) m_page->setEnabled(false);
    return true;
}
void PhoneLinkPlugin::cleanup()
{
    delete m_page.data();
    delete m_server;
    m_server = nullptr;
}

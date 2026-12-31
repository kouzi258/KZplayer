#include "catalogscene.h"
#include "libraryart.h"
#include "uimotion.h"
#include "vinyldisc.h"

#include <QDynamicPropertyChangeEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>

namespace {
constexpr qreal Tau=6.28318530718;
QColor alpha(QColor c,int opacity) { c.setAlpha(opacity); return c; }

void broadcast(QPainter& p, bool dark, qreal phase, bool connected)
{
    const QColor base=dark ? QColor("#152838"):QColor("#174755");
    const QColor light=dark ? QColor("#ffa967"):QColor("#ffe5ab");
    p.setBrush(Qt::NoBrush);
    for (int i=0;i<3;++i) {
        const qreal f=std::fmod(phase*2+i/3.,1.);
        const qreal radius=48+65*f;
        p.setPen(QPen(alpha(light,int(205*(1-f))),1.8));
        p.drawEllipse(QPointF(),radius,radius);
    }
    p.setPen(Qt::NoPen); p.setBrush(QColor(10,34,40,70));
    p.drawRoundedRect(QRectF(-37,-29,81,69),11,11);
    for(int i=-1;i<=1;++i) {
        p.setPen(QPen(alpha(light,150),1.1));
        p.setBrush(base.lighter(100-8*i));
        p.drawRoundedRect(QRectF(-40,i*22-10,80,20),7,7);
        p.setPen(Qt::NoPen);
        p.setBrush(connected?QColor("#8ee9c8"):light);
        p.drawEllipse(QPointF(-28,i*22),2.5,2.5);
        p.setPen(QPen(alpha(light,180),1.6,Qt::SolidLine,Qt::RoundCap));
        for(int x=0;x<9;++x) {
            const qreal h=1.6+2.8*(1+std::sin(x*.84+phase*Tau*3+i*1.5))*.5;
            p.drawLine(QPointF(-11+x*5,i*22-h),QPointF(-11+x*5,i*22+h));
        }
    }
}

void mixer(QPainter& p, bool dark, qreal phase, bool connected)
{
    const QColor glow = dark ? QColor("#ffc381") : QColor("#fff1bd");
    const QColor panel = dark ? QColor("#122532") : QColor("#123e48");
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(10,22,30,82));
    p.drawRoundedRect(QRectF(-49,-34,107,81),15,15);
    p.setBrush(panel);
    p.setPen(QPen(alpha(glow,177),1.5));
    p.drawRoundedRect(QRectF(-53,-40,106,80),13,13);
    for (int i=0; i<5; ++i) {
        const int x = (i-2)*18;
        const qreal level = 16*std::sin(phase*Tau*2 + i*2.1);
        p.setPen(QPen(alpha(glow,90),2,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(x,-26),QPointF(x,19));
        p.setPen(QPen(i==2 ? QColor("#ec9465") : glow,2.3,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(x,level-4),QPointF(x,19));
        p.setPen(Qt::NoPen);
        p.setBrush(i==2 ? QColor("#ec9465") : glow);
        p.drawRoundedRect(QRectF(x-6,level-8,12,8),3,3);
        p.setBrush(connected ? QColor("#88eed0") : alpha(glow,120));
        p.drawEllipse(QPointF(x,28),2,2);
    }
}

void paperPlane(QPainter& p, qreal phase)
{
    const qreal wave = std::sin(phase*Tau*2);
    QPainterPath trail;
    trail.moveTo(-151,17);
    trail.cubicTo(-123,43,-86,17,-98,1);
    trail.cubicTo(-111,-16,-135,62,-36,15+wave*5);
    QPen dotted(QColor(255,245,210,201),2.6,Qt::CustomDashLine,Qt::RoundCap);
    dotted.setDashPattern({1.5,3});
    dotted.setDashOffset(-phase*18);
    p.setPen(dotted);
    p.setBrush(Qt::NoBrush);
    p.drawPath(trail);
    p.translate(6+4*std::cos(phase*Tau*2),wave*5);
    p.rotate(wave*5);
    const QPointF tip(48,-37);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(33,34,44,75));
    p.drawPolygon(QPolygonF{{-47,8},{49,-31},{27,44},{-9,19}});
    p.setBrush(QColor("#fef2d7"));
    p.drawPolygon(QPolygonF{{-51,1},tip,{-17,13}});
    p.setBrush(QColor("#c96741"));
    p.drawPolygon(QPolygonF{{-17,13},tip,{-12,36}});
    p.setBrush(QColor("#aa4429"));
    p.drawPolygon(QPolygonF{{-12,36},{-7,17},{7,24}});
    p.setBrush(QColor("#ffba78"));
    p.drawPolygon(QPolygonF{{-7,17},tip,{23,38}});
}
}

int CatalogScene::headerHeight() const
{
    const int h=parentWidget()->parentWidget()->height();
    if (m_kind==Kind::Records) return qBound(100,h/5,154);
    if (m_kind==Kind::Network) return qBound(78,h/6,128);
    return qBound(82,h/7,104);
}

CatalogScene::CatalogScene(Kind kind,QWidget* header) : QWidget(header),m_kind(kind)
{
    switch (kind) {
    case Kind::Network: setObjectName("lanArtwork"); break;
    case Kind::Records: setObjectName("musicHallArtwork"); break;
    case Kind::Mixer: setObjectName("adminArtwork"); break;
    case Kind::Upload: setObjectName("uploadArtwork"); break;
    }
    setAttribute(Qt::WA_TransparentForMouseEvents);
    header->setFixedHeight(headerHeight());
    header->parentWidget()->installEventFilter(this);
    setGeometry(header->rect());
    lower();
    header->installEventFilter(this);
    m_motion.setObjectName(QStringLiteral("catalogSceneMotion"));
    m_motion.setDuration(5200);
    m_motion.setLoopCount(-1);
    connect(&m_motion,&QVariantAnimation::valueChanged,this,[this](const QVariant& value){
        m_phase=std::fmod(value.toDouble(),1.);
        update(width()/2,0,width()-width()/2,height());
    });
}

void CatalogScene::layoutCompact(QLabel* title, QLabel* subtitle, QPushButton* action)
{
    auto* root = new QHBoxLayout(parentWidget());
    root->setContentsMargins(21,8,16,8);
    auto* info = new QVBoxLayout;
    info->setSpacing(3);
    auto* row = new QHBoxLayout;
    row->setSpacing(14);
    row->addWidget(title);
    row->addWidget(action);
    row->addStretch();
    info->addLayout(row);
    info->addWidget(subtitle);
    subtitle->setProperty("textRole",QStringLiteral("secondary"));
    subtitle->setTextFormat(Qt::PlainText);
    root->addLayout(info,5);
    root->addStretch(6);
}

void CatalogScene::setBusy(bool busy)
{
    m_busy=busy;
    syncMotion();
}

void CatalogScene::setConnected(bool connected)
{
    if (m_connected==connected) return;
    m_connected=connected;
    update();
}

void CatalogScene::syncMotion()
{
    const bool run = (m_hot || m_busy) && UiMotion::enabled(this);
    if (run==(m_motion.state()==QAbstractAnimation::Running)) return;
    if (!run) { m_motion.stop(); return; }
    const auto from=m_phase;
    m_motion.setStartValue(from);
    m_motion.setEndValue(from+1.);
    m_motion.start();
}

bool CatalogScene::eventFilter(QObject* watched,QEvent* event)
{
    if (!parentWidget()) return false;
    if (event->type()==QEvent::Resize && watched==parentWidget()->parentWidget()) {
        parentWidget()->setFixedHeight(headerHeight());
    }
    if (watched==parentWidget()) {
        if (event->type()==QEvent::Resize) setGeometry(parentWidget()->rect());
        if (event->type()==QEvent::Enter || event->type()==QEvent::Leave) {
            m_hot=event->type()==QEvent::Enter;
            syncMotion();
        }
    } else if (watched==qApp && event->type()==QEvent::DynamicPropertyChange &&
               static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName()=="qtMusicReducedMotion")
        syncMotion();
    return false;
}

void CatalogScene::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    m_hot=parentWidget()->underMouse();
    qApp->installEventFilter(this);
    syncMotion();
}

void CatalogScene::hideEvent(QHideEvent* e)
{
    qApp->removeEventFilter(this);
    m_motion.stop();
    QWidget::hideEvent(e);
}

void CatalogScene::redrawSky()
{
    m_background=palette().color(QPalette::Window);
    m_sky=QPixmap(size()*devicePixelRatioF());
    m_sky.setDevicePixelRatio(devicePixelRatioF());
    m_sky.fill(Qt::transparent);
    QPainter p(&m_sky);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    QPainterPath clip; clip.addRoundedRect(rect(),15,15);
    p.setClipPath(clip);
    const bool night=m_background.lightness()<135;
    const bool server=m_kind==Kind::Network || m_kind==Kind::Mixer;
    const QColor base=night ? (server?QColor("#193443"):QColor("#302b37"))
                            : (server?QColor("#e3efeb"):QColor("#faead5"));
    p.fillRect(rect(),base);
    // Use the opposite shore for the network view, with a cool teal wash.
    const QPixmap lake(LibraryArt::image(m_background,{}));
    if (!lake.isNull()) {
        p.save();
        const QSizeF span(width()*.68,height());
        const auto src=span.scaled(lake.size(),Qt::KeepAspectRatio);
        if (server) {p.translate(width(),0);p.scale(-1,1);}
        else p.translate(width()-span.width(),0);
        p.drawPixmap(QRectF(QPointF(),span),lake,QRectF((lake.width()-src.width())*.5,
             (lake.height()-src.height())*(server?.68:.47),src.width(),src.height()));
        p.restore();
    }
    QLinearGradient fade(0,0,width(),0);
    fade.setColorAt(0,base); fade.setColorAt(.35,base);
    fade.setColorAt(.53,alpha(base,123));
    fade.setColorAt(.73,server?QColor(33,98,111,111):alpha(base,22));
    fade.setColorAt(1,server?QColor(15,63,78,183):QColor(79,42,35,70));
    p.fillRect(rect(),fade);
}

void CatalogScene::paintEvent(QPaintEvent*)
{
    if (m_sky.size()!=size()*devicePixelRatioF() || m_sky.devicePixelRatioF()!=devicePixelRatioF()
        || m_background!=palette().color(QPalette::Window)) redrawSky();
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    p.drawPixmap(0,0,m_sky);
    QPainterPath clip; clip.addRoundedRect(rect(),15,15); p.setClipPath(clip);
    const bool dark=m_background.lightness()<135;
    const bool record=m_kind==Kind::Records;
    const auto scale=qMin(width()/510.,height()/(record?139.:110.));
    p.translate(width()*(record?.838:.846),height()*(record?.484:.5));
    p.scale(scale,scale);
    switch (m_kind) {
    case Kind::Network: broadcast(p,dark,m_phase,m_connected); break;
    case Kind::Mixer: mixer(p,dark,m_phase,m_connected); break;
    case Kind::Upload: paperPlane(p,m_phase); break;
    case Kind::Records: drawSleevedRecord(p,palette().color(QPalette::Highlight),m_phase,dark); break;
    }
}

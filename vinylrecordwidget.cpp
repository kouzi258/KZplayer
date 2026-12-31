#include "vinylrecordwidget.h"

#include <QConicalGradient>
#include <QHideEvent>
#include <QPainter>
#include <QPainterPath>
#include "widgets/libraryart.h"
#include "widgets/uimotion.h"
#include <QDynamicPropertyChangeEvent>
#include <QEasingCurve>
#include <QShowEvent>
#include <QSizePolicy>
#include <QTimer>
#include <QVariantAnimation>

#include <cmath>

VinylRecordWidget::VinylRecordWidget(QWidget* parent)
    : ThemeAwareWidget(parent)
    , m_rotationTimer(new QTimer(this))
    , m_stopAnimation(new QVariantAnimation(this))
    , m_coverTransition(new QVariantAnimation(this))
{
    setMinimumSize(130,120);
    setObjectName("immersiveRecord");
    qApp->installEventFilter(this);
    m_slide=new QVariantAnimation(this);
    m_slide->setEasingCurve(QEasingCurve::OutQuint);
    m_slide->setDuration(570);
    connect(m_slide,&QVariantAnimation::valueChanged,this,[this](const QVariant& value) {
        m_reveal=value.toReal();
        update();
    });
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_rotationTimer->setTimerType(Qt::PreciseTimer);
    m_rotationTimer->setInterval(20);
    m_rotationTimer->setObjectName("recordSpin");
    connect(m_rotationTimer, &QTimer::timeout, this, [this]() {
        const qint64 elapsedMs = qMax<qint64>(0, m_elapsed.restart());
        m_angle = std::fmod(m_angle + elapsedMs * 0.032, 360.0);
        update();
    });
    m_stopAnimation->setDuration(280);
    m_stopAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_stopAnimation,
            &QVariantAnimation::valueChanged,
            this,
            [this](const QVariant& value) {
        m_angle = std::fmod(value.toReal(), 360.0);
        update();
    });
    m_coverTransition->setDuration(480);
    m_coverTransition->setEasingCurve(QEasingCurve::InOutCubic);
    connect(m_coverTransition,
            &QVariantAnimation::valueChanged,
            this,
            [this](const QVariant& value) {
        m_coverTransitionProgress = value.toReal();
        update();
    });
    connect(m_coverTransition,
            &QVariantAnimation::finished,
            this,
            [this]() {
        m_previousCover = QPixmap();
    });
}

void VinylRecordWidget::setCoverPixmap(const QPixmap& cover)
{
    if (m_cover.cacheKey() == cover.cacheKey())
    {
        return;
    }

    m_coverTransition->stop();
    m_previousCover = m_jacket;
    m_jacket = {};
    if (m_animationEnabled && UiMotion::enabled(this) && !m_previousCover.isNull())
    {
        m_cover = cover;
        m_coverTransitionProgress = 0.0;
        m_coverTransition->setStartValue(0.0);
        m_coverTransition->setEndValue(1.0);
        m_coverTransition->start();
        return;
    }

    m_cover = cover;
    m_previousCover = QPixmap();
    m_coverTransitionProgress = 1.0;
    update();
}

void VinylRecordWidget::setPlaying(bool playing)
{
    if (m_playing == playing)
    {
        return;
    }
    const bool wasPlaying = m_playing;
    m_playing = playing;
    if (!playing && wasPlaying && m_animationEnabled && UiMotion::enabled(this))
    {
        m_rotationTimer->stop();
        m_stopAnimation->stop();
        updateReveal();
        m_stopAnimation->setStartValue(m_angle);
        m_stopAnimation->setEndValue(m_angle + 9.0);
        m_stopAnimation->start();
        return;
    }
    updateAnimationState();
}

void VinylRecordWidget::setAnimationEnabled(bool enabled)
{
    if (m_animationEnabled == enabled)
    {
        return;
    }
    m_animationEnabled = enabled;
    if (!enabled)
    {
        updateReveal();
        m_rotationTimer->stop();
        m_stopAnimation->stop();
        m_coverTransition->stop();
        m_previousCover = QPixmap();
        m_coverTransitionProgress = 1.0;
        update();
        return;
    }
    updateAnimationState();
}

void VinylRecordWidget::setAudioEnergy(qreal rms, qreal peak)
{
    const qreal boundedRms = qBound<qreal>(0.0, rms, 1.0);
    const qreal boundedPeak = qBound<qreal>(0.0, peak, 1.0);
    if (qAbs(m_audioRms - boundedRms) < 0.006
        && qAbs(m_audioPeak - boundedPeak) < 0.008)
    {
        return;
    }
    m_audioRms = boundedRms;
    m_audioPeak = boundedPeak;
    update();
}

QSize VinylRecordWidget::sizeHint() const
{
    return QSize(560,380);
}

// Cache the stationary print at the actual screen scale. The groove reflections
// can then move independently without resampling a full-resolution cover every frame.
void VinylRecordWidget::prepareJacket(int side)
{
    const int px=qMax(1,qRound(side*devicePixelRatioF()));
    if (m_jacket.width()==px && m_jacket.devicePixelRatioF()==devicePixelRatioF()) return;
    const QColor paper=themeColor("color.windowBg",palette().color(QPalette::Window));
    const QColor ink=themeColor("color.accent",palette().color(QPalette::Highlight));
    QPixmap source=m_cover;
    if (source.isNull()) {
        const QString scene=themeSnapshot().tokens.value("scene.image").toString();
        source=QPixmap(LibraryArt::image(paper,scene));
    }
    m_jacket=QPixmap(px,px);
    m_jacket.setDevicePixelRatio(devicePixelRatioF());
    m_jacket.fill(Qt::transparent);
    QPainter p(&m_jacket);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    QRectF r(0,0,side,side);
    QPainterPath clip;
    clip.addRoundedRect(r,side*.043,side*.043);
    p.setClipPath(clip);
    p.fillRect(r,ink);
    if (!source.isNull()) {
        const qreal extent=qMin(source.width(),source.height());
        const qreal crop=m_cover.isNull() && themeSnapshot().tokens.value("scene.image").toString().isEmpty()
            ? (paper.lightness()<135 ? .77 : .845) : .5;
        p.drawPixmap(r,source,QRectF((source.width()-extent)*crop,(source.height()-extent)*.5,extent,extent));
    } else {
        p.setPen(QPen(QColor(255,249,227,190),side*.006));
        for(int i=0;i<16;++i) p.drawEllipse(r.center(),side*(.04+.04*i),side*(.04+.04*i));
    }
    QLinearGradient spine(0,0,side,0);
    spine.setColorAt(0,QColor(15,10,7,104));
    spine.setColorAt(.015,QColor(255,253,240,44));
    spine.setColorAt(.038,QColor(255,253,240,17));
    spine.setColorAt(.044,QColor(12,11,12,40));
    spine.setColorAt(.05,Qt::transparent);
    spine.setColorAt(.92,Qt::transparent);
    spine.setColorAt(1,QColor(8,9,12,36));
    p.fillRect(r,spine);
    QLinearGradient gloss(0,0,side*.88,side);
    gloss.setColorAt(0,QColor(255,253,240,35));
    gloss.setColorAt(.6,Qt::transparent);
    gloss.setColorAt(1,QColor(0,0,12,36));
    p.fillRect(r,gloss);
    p.setPen(QPen(QColor(255,255,255,92),1.4));
    p.drawPath(clip);
}

void VinylRecordWidget::paintEvent(QPaintEvent*)
{
    const int side=qFloor(qMin((width()-34.)/1.49,height()-38.));
    if (side<8) return;
    prepareJacket(side);
    const qreal pulse=m_animationEnabled && !qApp->property("qtMusicReducedMotion").toBool()
        ? m_audioRms*.017+m_audioPeak*.008 : 0.;
    const qreal handover=std::sin(m_coverTransitionProgress*3.14159265);
    const qreal reveal=m_reveal-.19*handover;
    const qreal radius=side*(.479+pulse);
    const QPointF jacketCenter(width()*.5-side*reveal*.5,height()*.5-4);
    const QPointF spindle=jacketCenter+QPointF(side*reveal,0.);
    const QRectF jacket(jacketCenter.x()-side*.5,jacketCenter.y()-side*.5,side,side);

    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    p.setPen(Qt::NoPen);
    for(int i=15;i>0;--i) {
        p.setBrush(QColor(15,20,27,2+(15-i)/3));
        p.drawEllipse(spindle+QPointF(1,9),radius+i*.85,radius+i*.85);
        p.drawRoundedRect(jacket.adjusted(-i,9-i,i,9+i),side*.043+i,side*.043+i);
    }
    const QColor accent=themeColor("color.accent",palette().color(QPalette::Highlight));
    const bool dark=palette().color(QPalette::Window).lightness()<135;
    const QColor label=dark?QColor("#e48054"):accent.lighter(120);
    p.save();
    p.translate(spindle);
    p.scale(radius/100.,radius/100.);
    QConicalGradient sheen(QPointF(0,0),-19);
    const QColor black("#13141a"), glint("#4c4d53");
    sheen.setColorAt(0.,black); sheen.setColorAt(.085,QColor("#292a30"));
    sheen.setColorAt(.154,glint); sheen.setColorAt(.225,QColor("#202127"));
    sheen.setColorAt(.34,QColor("#111117")); sheen.setColorAt(.50,black);
    sheen.setColorAt(.64,glint); sheen.setColorAt(.77,QColor("#23232a"));
    sheen.setColorAt(.91,QColor("#111117")); sheen.setColorAt(1.,black);
    p.setPen(QPen(QColor("#17171b"),1));
    p.setBrush(sheen);
    p.drawEllipse(QPointF(),100,100);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255,255,255,88),.68));
    p.drawEllipse(QPointF(),98.6,98.6);
    for(int i=0;i<42;++i) {
        const qreal r=39+i*1.4;
        p.setPen(QPen(i%7==0?QColor(254,243,225,49):QColor(235,237,240,19),i%7==0?.65:.39));
        p.drawEllipse(QPointF(),r,r);
    }
    p.rotate(m_angle);
    p.setPen(QPen(QColor(255,249,229,85),.8,Qt::SolidLine,Qt::RoundCap));
    p.drawArc(QRectF(-87,-87,174,174),24*16,33*16);
    p.drawArc(QRectF(-67,-67,134,134),192*16,29*16);
    p.drawArc(QRectF(-57,-57,114,114),43*16,13*16);
    p.setPen(QPen(QColor(10,11,16),2));
    p.setBrush(label);
    p.drawEllipse(QPointF(),34,34);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#ffe3ac"));
    p.drawPie(QRectF(-33,-33,66,66),0,180*16);
    p.setBrush(label.darker(135));
    p.drawRoundedRect(QRectF(-12,-22,24,4),2,2);
    p.setBrush(QColor(255,242,224,218));
    p.drawRoundedRect(QRectF(-8,17,16,1.7),.85,.85);
    p.drawRoundedRect(QRectF(-5,21,10,1.5),.75,.75);
    p.setPen(QPen(QColor(255,255,255,100),1));
    p.setBrush(QColor("#202024"));
    p.drawEllipse(QPointF(),4,4);
    p.restore();

    QLinearGradient shade(jacket.right()-1,0,jacket.right()+side*.10,0);
    shade.setColorAt(0,QColor(4,4,12,138)); shade.setColorAt(1,Qt::transparent);
    p.save();
    QPainterPath disc;
    disc.addEllipse(spindle,radius,radius);
    p.setClipPath(disc);
    p.fillRect(QRectF(jacket.right()-1,jacket.top(),side*.11,side),shade);
    p.restore();

    if (!m_previousCover.isNull() && m_coverTransitionProgress<1.) {
        p.drawPixmap(jacket,m_previousCover,m_previousCover.rect());
        p.setOpacity(m_coverTransitionProgress);
    }
    p.drawPixmap(jacket,m_jacket,m_jacket.rect());
}

void VinylRecordWidget::onThemeChanged()
{
    m_jacket=QPixmap();
    update();
}

void VinylRecordWidget::enterEvent(QEnterEvent* event)
{
    ThemeAwareWidget::enterEvent(event);
    updateReveal();
}

void VinylRecordWidget::leaveEvent(QEvent* event)
{
    ThemeAwareWidget::leaveEvent(event);
    updateReveal();
}

bool VinylRecordWidget::eventFilter(QObject* object,QEvent* event)
{
    if (object==qApp && event->type()==QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName()=="qtMusicReducedMotion")
        updateAnimationState();
    return false;
}

void VinylRecordWidget::updateReveal()
{
    const bool motion=m_animationEnabled && UiMotion::enabled(this);
    const qreal goal=motion && underMouse()?.502:(m_playing?.437:.28);
    m_slide->stop();
    if (!motion || qAbs(goal-m_reveal)<.001) {
        m_reveal=goal;
        update();
        return;
    }
    m_slide->setStartValue(m_reveal);
    m_slide->setEndValue(goal);
    m_slide->start();
}

void VinylRecordWidget::showEvent(QShowEvent* event)
{
    ThemeAwareWidget::showEvent(event);
    updateAnimationState();
}

void VinylRecordWidget::hideEvent(QHideEvent* event)
{
    m_slide->stop();
    m_rotationTimer->stop();
    m_stopAnimation->stop();
    m_coverTransition->stop();
    m_previousCover = QPixmap();
    m_coverTransitionProgress = 1.0;
    ThemeAwareWidget::hideEvent(event);
}

void VinylRecordWidget::updateAnimationState()
{
    updateReveal();
    if (!m_animationEnabled || !UiMotion::enabled(this)) {
        m_stopAnimation->stop();
        m_coverTransition->stop();
        m_previousCover={};
        m_coverTransitionProgress=1.;
    }
    if (m_playing && m_animationEnabled && UiMotion::enabled(this))
    {
        m_stopAnimation->stop();
        m_elapsed.restart();
        m_rotationTimer->start();
    }
    else
    {
        m_rotationTimer->stop();
    }
}

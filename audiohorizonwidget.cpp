#include "audiohorizonwidget.h"

#include <QLinearGradient>
#include <QPainter>
#include <QSizePolicy>
#include "widgets/uimotion.h"
#include <cmath>

AudioHorizonWidget::AudioHorizonWidget(QWidget* parent)
    : ThemeAwareWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedSize(174,31);
}

void AudioHorizonWidget::setLevels(
    const std::array<float, AudioAnalysis::SpectrumBandCount>& bands,
    float rms,
    float beatStrength)
{
    m_bands = bands;
    m_rms = qBound(0.0F, rms, 1.0F);
    m_beatStrength = qBound(0.0F, beatStrength, 1.0F);
    update();
}

void AudioHorizonWidget::reset()
{
    m_bands.fill(0.0F);
    m_rms = 0.0F;
    m_beatStrength = 0.0F;
    update();
}

QSize AudioHorizonWidget::sizeHint() const
{
    return QSize(174,31);
}

void AudioHorizonWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QColor accent = themeColor(
        QStringLiteral("color.accent"),
        palette().color(QPalette::Highlight));
    const QColor secondary = themeColor(
        QStringLiteral("color.accentSecondary"),
        palette().color(QPalette::LinkVisited));
    constexpr int bars = 34;
    const qreal pitch = width()/qreal(bars);
    const qreal mid = height()*.5;
    const bool motion = UiMotion::enabled(this);
    QLinearGradient gradient(0,0,width(),0);
    gradient.setColorAt(0,secondary);
    gradient.setColorAt(.56,accent);
    gradient.setColorAt(1,secondary);
    painter.setPen(QPen(QBrush(gradient),2.4,Qt::SolidLine,Qt::RoundCap));
    for (int i=0; i<bars; ++i) {
        const qreal x=(i+.5)*pitch;
        const qreal t=i/qreal(bars-1);
        const qreal band=t*(AudioAnalysis::SpectrumBandCount-1);
        const int b=int(band), next=qMin(b+1,AudioAnalysis::SpectrumBandCount-1);
        const qreal level = m_bands[b]+(m_bands[next]-m_bands[b])*(band-b);
        const qreal active = motion ? qBound(0., level*1.6+m_rms*.36+m_beatStrength*.23,1.) : 0.;
        const qreal envelope=std::sin(t*3.14159265);
        const qreal contour=std::pow(std::sin(i*.64+.5),2);
        const qreal h=.35+envelope*(.55+contour*1.65+(mid-4)*active*(.63+.37*contour));
        painter.setOpacity(.30+envelope*.23+.45*active);
        painter.drawLine(QPointF(x,mid-h),QPointF(x,mid+h));
    }
}

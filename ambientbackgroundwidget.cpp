#include "ambientbackgroundwidget.h"

#include "widgets/libraryart.h"
#include "widgets/uimotion.h"
#include <cmath>
#include <QHideEvent>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QEasingCurve>
#include <QVariantAnimation>

namespace
{
QColor mixedColor(const QColor& from, const QColor& to, qreal amount)
{
    const qreal bounded = qBound<qreal>(0.0, amount, 1.0);
    return QColor::fromRgbF(
        from.redF() + (to.redF() - from.redF()) * bounded,
        from.greenF() + (to.greenF() - from.greenF()) * bounded,
        from.blueF() + (to.blueF() - from.blueF()) * bounded,
        1.0);
}

QColor averageColor(const QImage& image, int firstX, int lastX)
{
    quint64 red = 0;
    quint64 green = 0;
    quint64 blue = 0;
    quint64 count = 0;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = firstX; x < lastX; ++x)
        {
            const QColor color = image.pixelColor(x, y);
            if (color.alpha() < 32)
            {
                continue;
            }
            red += color.red();
            green += color.green();
            blue += color.blue();
            ++count;
        }
    }

    if (count == 0)
    {
        return {};
    }
    return QColor(static_cast<int>(red / count),
                  static_cast<int>(green / count),
                  static_cast<int>(blue / count));
}
}

AmbientBackgroundWidget::AmbientBackgroundWidget(QWidget* parent)
    : ThemeAwareWidget(parent)
    , m_transition(new QVariantAnimation(this))
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_transition->setDuration(520);
    m_transition->setEasingCurve(QEasingCurve::InOutCubic);
    connect(m_transition,
            &QVariantAnimation::valueChanged,
            this,
            [this](const QVariant& value) {
        const qreal progress = value.toReal();
        m_primary = mixedColor(m_fromPrimary, m_targetPrimary, progress);
        m_secondary = mixedColor(m_fromSecondary, m_targetSecondary, progress);
        m_tertiary = mixedColor(m_fromTertiary, m_targetTertiary, progress);
        update();
    });
    updateTargetColors(false);
}

void AmbientBackgroundWidget::setCoverPixmap(const QPixmap& cover)
{
    if (m_cover.cacheKey() == cover.cacheKey())
    {
        return;
    }
    m_cover = cover;
    updateTargetColors(m_animationEnabled && UiMotion::enabled(this));
}

void AmbientBackgroundWidget::setAnimationEnabled(bool enabled)
{
    if (m_animationEnabled == enabled)
    {
        return;
    }

    m_animationEnabled = enabled;
    if (!enabled)
    {
        m_transition->stop();
        m_primary = m_targetPrimary;
        m_secondary = m_targetSecondary;
        m_tertiary = m_targetTertiary;
        update();
    }
}

void AmbientBackgroundWidget::setAudioEnergy(qreal rms,qreal beatStrength)
{
    // Animate a small pool of light around the record, not the whole surface.
    const qreal next=m_animationEnabled && UiMotion::enabled(this)
        ? qBound(0.,rms*.42+beatStrength*.58,1.) : 0.;
    if (std::abs(next-m_energy)<.035 && (next>0. || m_energy==0.)) return;
    m_energy=next;
    update(0,height()/8,width()/2,height()*2/3);
}

void AmbientBackgroundWidget::updateScene()
{
    const QColor base=themeColor("color.windowBg",palette().color(QPalette::Window));
    const auto scene=themeSnapshot().tokens.value("scene.image").toString();
    const QPixmap lake(LibraryArt::image(base,scene));
    m_scene=QPixmap(size()*devicePixelRatioF());
    m_scene.setDevicePixelRatio(devicePixelRatioF());
    m_scene.fill(Qt::transparent);
    if (lake.isNull()) return;
    QPainter paint(&m_scene);
    paint.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF area(rect());
    const QSizeF source=area.size().scaled(lake.size(),Qt::KeepAspectRatio);
    paint.drawPixmap(area,lake,QRectF((lake.width()-source.width())*.5,
        (lake.height()-source.height())*.52,source.width(),source.height()));
    paint.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    const bool dark=base.lightness()<135;
    QLinearGradient horizontal(0,0,width(),0);
    horizontal.setColorAt(0,QColor(0,0,0,dark?151:90));
    horizontal.setColorAt(.28,QColor(0,0,0,dark?85:47));
    horizontal.setColorAt(.6,QColor(0,0,0,dark?34:13));
    horizontal.setColorAt(1,QColor(0,0,0,dark?75:37));
    paint.fillRect(rect(),horizontal);
    QLinearGradient vertical(0,0,0,height());
    vertical.setColorAt(0,QColor(0,0,0,40));
    vertical.setColorAt(.35,QColor(0,0,0,214));
    vertical.setColorAt(.55,Qt::black);
    vertical.setColorAt(.85,QColor(0,0,0,52));
    vertical.setColorAt(1,QColor(0,0,0,16));
    paint.fillRect(rect(),vertical);
}

void AmbientBackgroundWidget::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    QLinearGradient sky(rect().topLeft(),rect().bottomRight());
    sky.setColorAt(0,m_primary);
    sky.setColorAt(.53,m_secondary);
    sky.setColorAt(1,m_tertiary);
    p.fillRect(rect(),sky);
    if (m_scene.size()!=size()*devicePixelRatioF() || m_scene.devicePixelRatioF()!=devicePixelRatioF())
        updateScene();
    p.drawPixmap(0,0,m_scene);
    if (m_energy>.01 && m_animationEnabled && UiMotion::enabled(this)) {
        QColor glint=themeColor("color.accent",palette().color(QPalette::Highlight));
        glint.setAlphaF(m_energy*.22);
        QRadialGradient light(width()*.25,height()*.42,qMin(width()*.24,height()*.28));
        light.setColorAt(0,glint);
        glint.setAlpha(0);
        light.setColorAt(1,glint);
        p.fillRect(rect(),light);
    }
}

void AmbientBackgroundWidget::hideEvent(QHideEvent* event)
{
    m_transition->stop();
    m_primary = m_targetPrimary;
    m_secondary = m_targetSecondary;
    m_tertiary = m_targetTertiary;
    ThemeAwareWidget::hideEvent(event);
}

void AmbientBackgroundWidget::onThemeChanged()
{
    m_scene=QPixmap();
    updateTargetColors(m_animationEnabled && UiMotion::enabled(this));
}

void AmbientBackgroundWidget::updateTargetColors(bool animated)
{
    const QColor base = themeColor(
        QStringLiteral("color.windowBg"),
        palette().color(QPalette::Window));
    QVector<QColor> samples = sampledColors();
    if (samples.size() != 3
        || !samples.at(0).isValid()
        || !samples.at(1).isValid()
        || !samples.at(2).isValid())
    {
        const bool dark=base.lightness()<135;
        samples = {dark? QColor("#9a6a62") : QColor("#f8ae68"), base,
                   dark? QColor("#1f968d") : QColor("#83b8ad")};
    }

    const bool dark = base.lightness() < 128;
    const qreal coverAmount = dark ? 0.14 : 0.115;
    m_targetPrimary = mixedColor(base, samples.at(0), coverAmount);
    m_targetSecondary = mixedColor(base, samples.at(1), coverAmount);
    m_targetTertiary = mixedColor(base, samples.at(2), coverAmount);

    if (!animated || !m_primary.isValid())
    {
        m_transition->stop();
        m_primary = m_targetPrimary;
        m_secondary = m_targetSecondary;
        m_tertiary = m_targetTertiary;
        update();
        return;
    }

    m_fromPrimary = m_primary;
    m_fromSecondary = m_secondary;
    m_fromTertiary = m_tertiary;
    m_transition->stop();
    m_transition->setStartValue(0.0);
    m_transition->setEndValue(1.0);
    m_transition->start();
}

QVector<QColor> AmbientBackgroundWidget::sampledColors() const
{
    if (m_cover.isNull())
    {
        return {};
    }

    const QImage image = m_cover.toImage()
                             .scaled(36,
                                     36,
                                     Qt::IgnoreAspectRatio,
                                     Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_ARGB32);
    if (image.isNull())
    {
        return {};
    }

    return {
        averageColor(image, 0, 12),
        averageColor(image, 12, 24),
        averageColor(image, 24, 36)
    };
}

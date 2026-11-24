#include "visualizerwidget.h"
#include <QHideEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QRadialGradient>
#include <cmath>
#include <algorithm>

namespace {
constexpr qreal Tau = 6.283185307179586;
qreal level(const QVariant& value)
{
    bool ok = false;
    const double number = value.toDouble(&ok);
    return ok && std::isfinite(number) ? qBound(0.0, number, 1.0) : 0.0;
}
QColor alpha(QColor color, qreal opacity)
{
    color.setAlphaF(qBound(0.0, opacity, 1.0));
    return color;
}
QColor blend(const QColor& a, const QColor& b, qreal t)
{
    return QColor::fromRgbF(a.redF() * (1-t) + b.redF() * t,
                           a.greenF() * (1-t) + b.greenF() * t,
                           a.blueF() * (1-t) + b.blueF() * t);
}
QPointF radial(QPointF center, qreal angle, qreal radius)
{
    return center + QPointF(std::cos(angle), std::sin(angle)) * radius;
}
}

VisualizerWidget::VisualizerWidget(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("musicVisualizerCanvas"));
    setMinimumSize(280, 280);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAccessibleName(QStringLiteral("音乐频谱与节拍动效"));
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, &VisualizerWidget::advance);
}
void VisualizerWidget::setPlayback(quint64 session, bool playing)
{
    if (m_session != session || (m_playing && !playing)) reset();
    m_session = session; m_playing = playing;
}
void VisualizerWidget::setFrame(const QVariantMap& frame)
{
    if (!m_playing || !isVisible() || m_session == 0
        || frame.value(QStringLiteral("sessionId")).toULongLong() != m_session) return;
    const QVariantList bands = frame.value(QStringLiteral("bands")).toList();
    if (bands.size() != int(m_target.size())) return;
    const bool wasFresh = hasFreshFrame();
    if (!wasFresh) reset();
    for (int i = 0; i < bands.size(); ++i) m_target[size_t(i)] = level(bands[i]);
    const auto detailed = frame.value(QStringLiteral("visualBands")).toList();
    for (size_t i = 0; i < m_spectrumTarget.size(); ++i) {
        if (detailed.size() == int(m_spectrumTarget.size())) m_spectrumTarget[i] = level(detailed[int(i)]);
        else {
            const qreal index = qreal(i) * 7 / 31;
            const int left = int(index);
            m_spectrumTarget[i] = m_target[size_t(left)] * (1 - (index-left))
                + m_target[size_t(qMin(7, left+1))] * (index-left);
        }
    }
    m_rms = level(frame.value(QStringLiteral("rms")));
    m_peak = level(frame.value(QStringLiteral("peak")));
    m_beat = level(frame.value(QStringLiteral("beat"))) * level(frame.value(QStringLiteral("confidence")));
    std::array<qreal,32> magnitudes;
    const auto linear = frame.value(QStringLiteral("spectralMagnitudes")).toList();
    for (size_t i=0; i<magnitudes.size(); ++i) {
        if (linear.size()==int(magnitudes.size())) {
            const qreal value = linear[int(i)].toDouble();
            magnitudes[i] = std::isfinite(value) ? qBound(0.0,value,2.0) : 0;
        } else {
            // Compatibility with hosts that only published the visual soft knee.
            const qreal compressed = std::pow(qMin(.999,m_spectrumTarget[i]),1/.7);
            magnitudes[i] = .035*compressed/(1-compressed);
        }
    }
    qreal dt = wasFresh ? m_freshness.elapsed()/1000.0 : 0;
    const qint64 timestamp = frame.value(QStringLiteral("timestampMs"),-1).toLongLong();
    if (timestamp>=0 && m_lastFrameTimestamp>=0) {
        const qint64 delta = timestamp-m_lastFrameTimestamp;
        if (delta>0 && delta<1500) dt=delta/1000.0;
        else if (delta<0 || delta>=1500) m_onsetDetector.reset();
    }
    m_lastFrameTimestamp = timestamp;
    const qreal onset = m_onsetDetector.process(magnitudes,m_rms,m_peak,m_beat,dt);
    if (m_smooth && onset > 0) burst(onset);
    m_freshness.start();
    if (!m_smooth) { m_display = m_target; m_spectrum = m_spectrumTarget; m_energy = m_rms; }
    if (!m_timer.isActive()) { m_stepClock.start(); m_timer.start(); }
    if (!wasFresh) emit availabilityChanged();
    update();
}
bool VisualizerWidget::hasFreshFrame() const { return m_freshness.isValid() && m_freshness.elapsed() < 1500; }
void VisualizerWidget::reset()
{
    const bool hadFrame = m_freshness.isValid();
    m_timer.stop(); m_freshness.invalidate(); m_stepClock.invalidate();
    m_target.fill(0); m_display.fill(0); m_spectrumTarget.fill(0); m_spectrum.fill(0); m_peaks.fill(0);
    m_ripples.fill(Ripple{}); m_sparks.fill(Spark{});
    m_rms = m_peak = m_beat = m_energy = m_pulse = 0;
    m_phase = m_emission = 0; m_nextRipple = m_nextSpark = 0;
    m_onsetDetector.reset(); m_lastFrameTimestamp = -1;
    update();
    if (hadFrame) emit availabilityChanged();
}
void VisualizerWidget::setMode(int mode)
{
    if (m_mode != qBound(0,mode,2)) m_ripples.fill(Ripple{});
    m_mode = qBound(0,mode,2); update();
}
void VisualizerWidget::setIntensity(qreal intensity)
{
    m_intensity = std::isfinite(intensity) ? qBound(.5, intensity, 1.5) : 1.1;
    update();
}
void VisualizerWidget::setSmooth(bool smooth)
{
    m_smooth = smooth; m_timer.setInterval(smooth ? 16 : 250);
    m_stepClock.start();
    if (!smooth) {
        m_display = m_target; m_spectrum = m_spectrumTarget;
        m_ripples.fill(Ripple{}); m_sparks.fill(Spark{}); m_peaks.fill(0); m_pulse = 0;
    }
    update();
}
void VisualizerWidget::hideEvent(QHideEvent* event) { reset(); QWidget::hideEvent(event); }
void VisualizerWidget::burst(qreal strength)
{
    m_pulse = qMax(m_pulse, strength);
    const qreal energy = qMin(1.0,m_rms*2.8);
    const qreal maximum = *std::max_element(m_spectrumTarget.begin(),m_spectrumTarget.end());
    const qreal origin = m_mode==2
        ? (.53+energy*.035+strength*.025)*(1+maximum*.12*m_intensity)+.015
        : .51*(1+energy*.10+strength*.065*m_intensity)*(1+maximum*.18*m_intensity)+.02;
    m_ripples[size_t(m_nextRipple++ % int(m_ripples.size()))] = {0,strength,origin};
    emit rippleTriggered(strength);
    for (int i = 0; i < (m_mode == 2 ? 28 : 10); ++i) {
        const int slot = m_nextSpark++;
        m_sparks[size_t(slot % int(m_sparks.size()))] =
            {0, std::fmod(slot * 2.399963 + m_phase, Tau), 0.25 + (i % 4) * .10, strength};
    }
}
void VisualizerWidget::advance()
{
    if (!isVisible() || !m_playing || !hasFreshFrame()) { reset(); return; }
    const qreal dt = qBound(.001, m_stepClock.restart() / 1000.0, .1);
    if (m_smooth) {
        for (size_t i = 0; i < m_spectrum.size(); ++i) {
            const qreal rate = m_spectrumTarget[i] > m_spectrum[i] ? 28 : 9;
            m_spectrum[i] += (m_spectrumTarget[i] - m_spectrum[i]) * (1-std::exp(-dt*rate));
            m_peaks[i] = qMax(m_spectrum[i], m_peaks[i] - dt * .28);
        }
        m_energy += (m_rms-m_energy) * (1-std::exp(-dt*12));
        m_pulse *= std::exp(-dt*5);
        // Motion stops on silence; there is no idle/random rhythm generator.
        m_phase = std::fmod(m_phase + dt * m_energy * 2.6, Tau);
        for (auto& ripple : m_ripples) ripple.age += dt;
        for (auto& spark : m_sparks) spark.age += dt;
        // A bounded stream follows real energy; transients add a separate burst.
        if (m_mode == 2 && m_rms > .012) {
            m_emission += dt * qMin(100.0, m_energy * 260) * m_intensity;
            while (m_emission >= 1) {
                m_emission -= 1;
                const int slot = m_nextSpark++;
                m_sparks[size_t(slot % int(m_sparks.size()))] =
                    {0, std::fmod(slot * 2.399963 + m_phase * .2, Tau),
                     .1 + (slot % 5) * .035, qMin(1.0, .25 + m_energy * 2)};
            }
        }
    }
    update();
}
qreal VisualizerWidget::spectrumAt(qreal position) const
{
    const qreal index = qBound(0.0, position, 1.0) * 31;
    const int left = int(index);
    return m_spectrum[size_t(left)] * (1-(index-left))
         + m_spectrum[size_t(qMin(31, left+1))] * (index-left);
}
void VisualizerWidget::paintEvent(QPaintEvent*)
{
    QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
    const QColor accent = palette().color(QPalette::Highlight);
    const QColor secondary = palette().color(QPalette::LinkVisited);
    const QColor muted = palette().color(QPalette::PlaceholderText);
    const QColor base = palette().color(QPalette::Base);
    const QRectF panel = QRectF(rect()).adjusted(1, 1, -1, -1);
    p.setPen(QPen(alpha(palette().color(QPalette::Mid), .55), 1));
    p.setBrush(base); p.drawRoundedRect(panel, 18, 18);
    QPainterPath clip; clip.addRoundedRect(panel.adjusted(1,1,-1,-1), 18, 18); p.setClipPath(clip);
    const QRectF plot = panel.adjusted(24, 38, -24, -42);
    const QPointF center = plot.center();
    const qreal energy = qBound(0.0, m_energy * 2.8, 1.0);
    QRadialGradient aura(center, qMax(plot.width(), plot.height()) * .65);
    aura.setColorAt(0, alpha(accent, .03 + energy*.10 + m_pulse*.04));
    aura.setColorAt(.55, alpha(secondary, .015 + energy*.025));
    aura.setColorAt(1, alpha(base, 0));
    p.fillRect(panel, aura);
    QFont small = font(); small.setPointSize(8); small.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
    p.setFont(small); p.setPen(muted);
    if (m_mode != 2) p.drawText(QRectF(24, 14, width()-48, 20), Qt::AlignLeft,
               m_mode == 0 ? QStringLiteral("SPECTRAL TIDE / 流光频谱") : QStringLiteral("PULSE FIELD / 星环脉冲"));
    if (m_mode == 0) {
        const qreal baseline = plot.top() + plot.height()*.73;
        const qreal maxHeight = plot.height()*.62;
        const qreal cell = plot.width()/32;
        const qreal barWidth = qMax(2.0, cell*.55);
        QPainterPath ridge;
        for (size_t i=0; i<32; ++i) {
            const qreal v = qMin(.97, m_spectrum[i]*m_intensity);
            const qreal x = plot.left() + (i+.5)*cell;
            const qreal y = baseline - qMax(2.0, v*maxHeight);
            if (i==0) ridge.moveTo(x,y); else ridge.lineTo(x,y);
            const QColor color = blend(accent, secondary, qreal(i)/31);
            const QRectF bar(x-barWidth/2, y, barWidth, baseline-y);
            QLinearGradient gradient(bar.topLeft(),bar.bottomLeft());
            gradient.setColorAt(0, alpha(color,.95)); gradient.setColorAt(1,alpha(color,.22));
            p.setPen(Qt::NoPen); p.setBrush(alpha(color,.05));
            p.drawRoundedRect(bar.adjusted(-5,-5,5,4),5,5);
            p.setBrush(gradient); p.drawRoundedRect(bar,barWidth/2,barWidth/2);
            QLinearGradient reflection(QPointF(x,baseline+6),QPointF(x,baseline+plot.height()*.22));
            reflection.setColorAt(0,alpha(color,.18)); reflection.setColorAt(1,alpha(color,0));
            p.setBrush(reflection);
            p.drawRoundedRect(QRectF(x-barWidth/2,baseline+6,barWidth,(baseline-y)*.32),3,3);
            if (m_smooth && m_peaks[i]>.015) {
                const qreal peakY = baseline-qMin(.97,m_peaks[i]*m_intensity)*maxHeight-5;
                p.setPen(QPen(alpha(color,.75),2,Qt::SolidLine,Qt::RoundCap));
                p.drawLine(QPointF(x-barWidth/2,peakY),QPointF(x+barWidth/2,peakY));
            }
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(alpha(accent,.06),10)); p.drawPath(ridge);
        p.setPen(QPen(alpha(accent,.17),1)); p.drawPath(ridge);
        QLinearGradient floor(plot.left(),baseline,plot.right(),baseline);
        floor.setColorAt(0,alpha(accent,0)); floor.setColorAt(.5,alpha(accent,.55+m_pulse*.4)); floor.setColorAt(1,alpha(secondary,0));
        p.setPen(QPen(QBrush(floor),1.2)); p.drawLine(QPointF(plot.left(),baseline+2),QPointF(plot.right(),baseline+2));
        for (const auto& ripple:m_ripples) if (ripple.age<1) {
            const qreal span = plot.width()*.5*ripple.age;
            p.setPen(QPen(alpha(accent,(1-ripple.age)*ripple.strength*.45),1.5));
            p.drawEllipse(QPointF(center.x(),baseline),span,span*.12);
        }
        for (const auto& spark:m_sparks) if (spark.age<1 && m_smooth) {
            const qreal x = center.x()+std::cos(spark.angle)*plot.width()*.45;
            const qreal y = baseline-spark.age*plot.height()*spark.speed;
            p.setPen(Qt::NoPen); p.setBrush(alpha(blend(accent,secondary,(std::cos(spark.angle)+1)/2), (1-spark.age)*spark.strength));
            p.drawEllipse(QPointF(x,y),1.6,1.6);
        }
    } else if (m_mode == 2) {
        drawParticleWave(p, panel.adjusted(16, 16, -16, -16), clip);
    } else {
        const qreal radius = qMin(plot.width(),plot.height())*.255;
        const qreal core = radius*(1+energy*.10+m_pulse*.065*m_intensity);
        QRadialGradient glow(center,core*1.7);
        glow.setColorAt(0,alpha(base,.4)); glow.setColorAt(.50,alpha(accent,.035));
        glow.setColorAt(.61,alpha(accent,.17+energy*.12)); glow.setColorAt(.72,alpha(secondary,.035)); glow.setColorAt(1,alpha(base,0));
        p.setPen(Qt::NoPen); p.setBrush(glow); p.drawEllipse(center,core*1.7,core*1.7);
        drawRipples(p,center,qMin(plot.width(),plot.height())*.5,accent,secondary);
        const auto ringRadiusAt = [&](qreal t) {
            const qreal v=spectrumAt(t<.5?t*2:(1-t)*2);
            return core+v*radius*.18*m_intensity;
        };
        QPainterPath contour;
        // Include every spoke angle in the contour tessellation.
        for (int i=0; i<=192; ++i) {
            const qreal t=qreal(i)/192;
            const qreal angle=t*Tau-Tau/4;
            const QPointF point=radial(center,angle,ringRadiusAt(t));
            if (i==0) contour.moveTo(point); else contour.lineTo(point);
        }
        contour.closeSubpath(); p.setBrush(Qt::NoBrush);
        for (const auto& stroke : {qreal(12),qreal(6),qreal(1.7)}) {
            p.setPen(QPen(alpha(accent,stroke>8?.04:stroke>3?.09:.7),stroke)); p.drawPath(contour);
        }
        // Ninety-six display spokes interpolate/mirror the 32 measured bands.
        // Follow the deformed ring, including a gap for round caps and glow.
        // Clip against the full contour as well: an adjacent band can bulge
        // into a thick spoke even when its own radial origin is outside.
        QPainterPathStroker guard;
        guard.setWidth(6);
        const QPainterPath exclusion = contour.united(guard.createStroke(contour));
        p.save();
        p.setClipPath(clip.subtracted(exclusion), Qt::IntersectClip);
        const qreal spokeGap = qMax(6.0, radius*.035);
        const qreal outerLimit = qMin(plot.width(),plot.height())*.5-6;
        for (int i=0; i<96; ++i) {
            const qreal t=qreal(i)/96;
            const qreal v=spectrumAt(t<.5?t*2:(1-t)*2);
            const qreal angle=t*Tau-Tau/4;
            const qreal inner=ringRadiusAt(t)+spokeGap;
            const qreal outer=qMin(outerLimit,inner+radius*(.035+v*.58*m_intensity));
            if (outer <= inner) continue;
            const QColor color=blend(accent,secondary,(std::sin(angle+m_phase)+1)/2);
            const QPointF a=radial(center,angle,inner), b=radial(center,angle,outer);
            p.setPen(QPen(alpha(color,.08*v),7,Qt::SolidLine,Qt::RoundCap)); p.drawLine(a,b);
            p.setPen(QPen(alpha(color,.22+v*.75),qMax(1.2,radius*.018),Qt::SolidLine,Qt::RoundCap)); p.drawLine(a,b);
        }
        p.restore();
        p.setBrush(Qt::NoBrush); p.setPen(QPen(alpha(secondary,.26),1,Qt::DashLine));
        p.drawEllipse(center,core*.78,core*.78);
        for (int i=0;i<3;++i) {
            const QPointF dot=radial(center,m_phase+i*Tau/3,core*.78);
            p.setPen(Qt::NoPen); p.setBrush(alpha(accent,.7)); p.drawEllipse(dot,2,2);
        }
        for (const auto& spark:m_sparks) if (spark.age<1 && m_smooth) {
            const QPointF dot=radial(center,spark.angle,core*(1.1+spark.age*2*spark.speed));
            p.setPen(Qt::NoPen); p.setBrush(alpha(secondary,(1-spark.age)*spark.strength*.8));
            p.drawEllipse(dot,1.5+spark.strength,1.5+spark.strength);
        }
        QFont title=font(); title.setPointSize(qMax(10,int(radius*.16))); title.setLetterSpacing(QFont::AbsoluteSpacing,3);
        p.setFont(title); p.setPen(alpha(accent,.85));
        p.drawText(QRectF(center.x()-core,center.y()-21,core*2,34),Qt::AlignCenter,QStringLiteral("PULSE"));
        p.setFont(small); p.setPen(muted);
        p.drawText(QRectF(center.x()-core,center.y()+14,core*2,22),Qt::AlignCenter,QStringLiteral("%1% ENERGY").arg(qRound(m_rms*100)));
    }
    if (m_mode == 2) return;
    p.setFont(small); p.setPen(muted);
    if (width()>520) p.drawText(QRectF(24,height()-30,width()-48,20),Qt::AlignLeft,QStringLiteral("LIVE AUDIO"));
    const QString meter = QStringLiteral("能量 %1%  ·  节拍 %2%").arg(qRound(m_rms*100)).arg(qRound(m_beat*100));
    p.drawText(QRectF(24,height()-30,width()-48,20),width()>520?Qt::AlignRight:Qt::AlignCenter,meter);
}


void VisualizerWidget::drawParticleWave(QPainter& p, const QRectF& plot,
                                         const QPainterPath& clip)
{
    const QPointF center = plot.center();
    const qreal extent = qMin(plot.width(), plot.height()) * .5;
    const qreal energy = qMin(1.0, m_energy * 2.8);
    const qreal radius = extent * (.53 + energy * .035 + m_pulse * .025);
    // Warm ink keeps the fine spokes legible on the paper-like light theme.
    const bool lightSurface = palette().color(QPalette::Base).lightness() > 128;
    const QColor rose = lightSurface ? QColor(163, 79, 56) : QColor(255, 65, 178);
    const QColor gold = lightSurface ? QColor(153, 116, 50) : QColor(255, 215, 101);
    const auto colorAt = [&](qreal angle) {
        return blend(rose, gold, std::pow(std::abs(std::sin(angle)), 3));
    };
    const auto amplitudeAt = [&](qreal angle) {
        // Mirror the measured bands: bass at the sides, treble at the poles.
        const qreal frequency = std::abs(std::sin(angle));
        constexpr qreal step = 1.0 / 31;
        return spectrumAt(frequency) * .4
            + (spectrumAt(frequency-step) + spectrumAt(frequency+step)) * .2
            + (spectrumAt(frequency-2*step) + spectrumAt(frequency+2*step)) * .1;
    };
    const auto radiusAt = [&](qreal angle) {
        return radius * (1 + amplitudeAt(angle) * .12 * m_intensity);
    };
    QPainterPath contour;
    constexpr int Spokes = 240;
    for (int i = 0; i <= Spokes; ++i) {
        const qreal angle = i * Tau / Spokes;
        const QPointF point = radial(center, angle, radiusAt(angle));
        if (i == 0) contour.moveTo(point); else contour.lineTo(point);
    }
    contour.closeSubpath();
    QLinearGradient ringColor(center.x(), center.y()-radius, center.x(), center.y()+radius);
    ringColor.setColorAt(0, gold); ringColor.setColorAt(.32, rose);
    ringColor.setColorAt(.68, rose); ringColor.setColorAt(1, gold);
    p.setBrush(Qt::NoBrush);
    for (qreal width : {12.0, 6.0, 1.4}) {
        p.setOpacity(width > 8 ? .035 : width > 3 ? .09 : .65);
        p.setPen(QPen(QBrush(ringColor), width)); p.drawPath(contour);
    }
    p.setOpacity(1);
    QPainterPathStroker guard; guard.setWidth(5);
    p.save();
    p.setClipPath(clip.subtracted(contour.united(guard.createStroke(contour))), Qt::IntersectClip);
    for (int i = 0; i < Spokes; ++i) {
        const qreal angle = i * Tau / Spokes;
        const qreal v = amplitudeAt(angle);
        const qreal start = radiusAt(angle) + 4;
        const qreal length = 2 + radius * .80 * std::pow(v, 1.8) * m_intensity;
        const qreal end = qMin(extent - 6, start + length);
        if (end <= start) continue;
        const QColor color = colorAt(angle);
        const QPointF a = radial(center, angle, start), b = radial(center, angle, end);
        p.setPen(QPen(alpha(color, .10 * v), 5, Qt::SolidLine, Qt::RoundCap)); p.drawLine(a,b);
        p.setPen(QPen(alpha(color, .28 + .7 * v), qBound(1.0, radius*.009, 2.2), Qt::SolidLine, Qt::RoundCap));
        p.drawLine(a,b);
    }
    p.restore();
    if (!m_smooth) return;
    // Dust hugs the inner rim; beat sparks travel outward. All ages and counts are bounded.
    p.setPen(Qt::NoPen);
    for (const Spark& spark : m_sparks) {
        if (spark.age >= 1.4) continue;
        const qreal life = spark.age / 1.4;
        const qreal angle = spark.angle + life * .08;
        const qreal r = radiusAt(angle) * (.96 + spark.age * (spark.speed - .20));
        const QPointF dot = radial(center, angle, r);
        const QColor color = colorAt(angle);
        const qreal opacity = (1-life) * spark.strength;
        const qreal size = .8 + spark.strength * 1.7;
        p.setBrush(alpha(color, opacity*.10)); p.drawEllipse(dot, size*3, size*3);
        p.setBrush(alpha(color, opacity)); p.drawEllipse(dot, size, size);
    }
    drawRipples(p,center,extent,rose,gold);
}

void VisualizerWidget::drawRipples(QPainter& p, QPointF center, qreal extent,
                                    const QColor& accent, const QColor& secondary)
{
    p.setBrush(Qt::NoBrush);
    for (const Ripple& ripple:m_ripples) {
        constexpr qreal Lifetime = .95;
        if (ripple.age>=Lifetime) continue;
        const qreal progress = ripple.age/Lifetime;
        const qreal travel = 1-std::pow(1-progress,2);
        // Freeze the birth radius: later bass movement must not pull an
        // already emitted shockwave back towards the center.
        const qreal r = extent*(ripple.origin+travel*(.24+ripple.strength*.28)*m_intensity);
        const qreal opacity = std::pow(1-progress,1.3)*ripple.strength;
        const QColor color = blend(accent,secondary,ripple.strength*.35);
        p.setPen(QPen(alpha(color,opacity*.08),14)); p.drawEllipse(center,r,r);
        p.setPen(QPen(alpha(color,opacity*.22),7)); p.drawEllipse(center,r,r);
        p.setPen(QPen(alpha(color,opacity*.85),1.4+ripple.strength*2.8)); p.drawEllipse(center,r,r);
    }
}

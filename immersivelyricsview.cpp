#include "immersivelyricsview.h"
#include "widgets/uimotion.h"
#include "widgets/elidedlabel.h"

#include <QDynamicPropertyChangeEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QTextLayout>
#include <QTimer>
#include <QVariantAnimation>
#include <cmath>

namespace {
QColor fade(QColor color, qreal strength)
{
    color.setAlphaF(qBound(0.,strength,1.));
    return color;
}

QColor blend(const QColor& from, const QColor& to, qreal amount)
{
    const auto mix = [amount](int a, int b) { return qRound(a + amount * (b - a)); };
    return QColor(mix(from.red(), to.red()), mix(from.green(), to.green()), mix(from.blue(), to.blue()));
}

QString timeLabel(qint64 ms)
{
    return QStringLiteral("%1:%2").arg(ms/60000,2,10,QLatin1Char('0'))
        .arg(ms/1000%60,2,10,QLatin1Char('0'));
}

// Prefer natural word boundaries. Only the second line may need an ellipsis.
QStringList wrapped(const QString& text, const QFont& font, int span)
{
    const QFontMetrics fm(font);
    const int natural = fm.horizontalAdvance(text);
    if (natural <= span) return {text};
    // Prefer the pause in a lyric to breaking a word near the right edge.
    if (natural <= 2 * span) {
        const QString pauses = QStringLiteral("，。！？、：,!?…");
        int best = -1;
        for (int i = text.size()/3; i < text.size()*2/3; ++i) {
            if (!pauses.contains(text[i])) continue;
            if (best < 0 || std::abs(2*i+2-text.size()) < std::abs(2*best-text.size()))
                best = i + 1;
        }
        if (best > 0) {
            const QString left = text.left(best).trimmed();
            const QString right = text.mid(best).trimmed();
            if (!right.isEmpty() && fm.horizontalAdvance(left) <= span && fm.horizontalAdvance(right) <= span)
                return {left, right};
        }
    }
    QTextLayout layout(text,font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    auto row = layout.createLine();
    if (row.isValid()) {
        row.setLineWidth(qMin(span, qCeil(natural * .54)));
        if (fm.horizontalAdvance(text.mid(row.textLength())) > span) row.setLineWidth(span);
    }
    const int split = row.isValid() ? row.textLength() : text.size();
    layout.endLayout();
    if (split<=0 || split>=text.size()) return {fm.elidedText(text,Qt::ElideRight,span)};
    return {text.left(split).trimmed(),fm.elidedText(text.mid(split).trimmed(),Qt::ElideRight,span)};
}

// Work in shaped pixel advances. A cue can straddle the wrap and a space
// removed at the wrap must not displace the cue on the second row.
qreal highlightWidth(const LyricCursor& cursor, const QFontMetrics& metrics, const QString& original,
                     const QStringList& parts, int firstWidth)
{
    int split = parts.first().size();
    while (split < original.size() && original.at(split).isSpace())
        ++split;
    const auto advance = [&](int offset) {
        if (parts.size() < 2 || offset < split)
            return metrics.horizontalAdvance(parts.front(), qMin<int>(parts.front().size(), offset));
        return firstWidth +
               metrics.horizontalAdvance(parts.back(), qMin<int>(parts.back().size(), offset - split));
    };
    const int left = advance(cursor.from);
    return left + (advance(cursor.to) - left) * cursor.fraction;
}

QPen sweepPen(int width, qreal boundary, QColor lit, QColor rest, bool timed)
{
    if (boundary <= 0. || boundary >= 1.)
        return QPen(boundary >= 1. ? lit : rest);
    const qreal feather = timed ? 1.4 / qMax(width, 1) : .075;
    QLinearGradient sweep(0, 0, width, 0);
    sweep.setColorAt(qMax(0., boundary - feather), lit);
    sweep.setColorAt(qMin(1., boundary + feather), rest);
    return QPen(QBrush(sweep), 1);
}
}

// Both sizes share the same playback clock, including during a layout change.
// Leave QLabel's accessible text and the normal LRC rendering intact.
class ImmersiveLyricsView::CompactLabel final : public ElidedLabel
{
public:
    CompactLabel(QWidget* parent, ImmersiveLyricsView* view) : ElidedLabel(parent), m_view(view) {}

protected:
    void showEvent(QShowEvent* event) override
    {
        ElidedLabel::showEvent(event);
        if (m_view)
            m_view->syncMotion();
    }
    void hideEvent(QHideEvent* event) override
    {
        ElidedLabel::hideEvent(event);
        if (m_view)
            m_view->syncMotion();
    }
    void paintEvent(QPaintEvent* event) override
    {
        if (!m_view || m_view->m_snapshot.words.isEmpty() || !m_view->m_snapshot.hasLyrics) {
            ElidedLabel::paintEvent(event);
            return;
        }
        const auto metrics = fontMetrics();
        const auto area = contentsRect();
        const auto part = metrics.elidedText(text(), Qt::ElideRight, area.width());
        const int width = qMax(1, metrics.horizontalAdvance(part));
        const QColor lit = m_view->themeColor("color.accent", palette().color(QPalette::Highlight));
        const QColor rest = m_view->themeColor("color.textPrimary", palette().color(QPalette::Text));
        const auto filled = highlightWidth(m_view->wordCursor(this), metrics, text(), {part}, width);
        QPainter p(this);
        p.translate(area.left() + (area.width() - width) * .5, area.top());
        p.setPen(sweepPen(width, filled / width, lit, rest, true));
        p.drawText(QRectF(0, 0, width + 1, area.height()),
                   Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, part);
    }

private:
    QPointer<ImmersiveLyricsView> m_view;
};

QLabel* ImmersiveLyricsView::createCompactLabel(QWidget* parent)
{
    if (!m_compact)
        m_compact = new CompactLabel(parent, this);
    return m_compact;
}

ImmersiveLyricsView::ImmersiveLyricsView(QWidget* parent)
    : ThemeAwareWidget(parent), m_transition(new QVariantAnimation(this)), m_tick(new QTimer(this))
{
    setMinimumWidth(218);
    setObjectName("immersiveLyricsView");
    setAccessibleName(tr("同步歌词"));
    setMouseTracking(true);
    m_transition->setObjectName("lyricScroll");
    m_transition->setEasingCurve(QEasingCurve::OutCubic);
    m_transition->setStartValue(0.);
    m_transition->setEndValue(1.);
    connect(m_transition,&QVariantAnimation::valueChanged,this,[this](const QVariant& value) {
        m_progress=value.toReal();
        update();
    });
    connect(m_transition,&QVariantAnimation::finished,this,&ImmersiveLyricsView::settle);
    m_tick->setInterval(33);
    m_tick->setObjectName("lyricSweep");
    connect(m_tick,&QTimer::timeout,this,[this] {
        // Interpolate between real playback updates, never drift through a stall.
        if (m_clock.elapsed() > interpolationLimit())
            m_tick->stop();
        // Advance only the display. The transport and play history remain
        // authoritative even when a short word starts between two VLC events.
        const auto boundary = nextLineTime();
        if (m_snapshot.nextTimed && !m_boundarySent && boundary >= 0 && displayedPosition() >= boundary) {
            m_boundarySent = true;
            emit timedLineReached(displayedPosition());
        }
        if (isVisible())
            update(0, qMax(0, height() / 2 - 68), width(), 136);
        if (m_compact && m_compact->isVisible())
            m_compact->update();
    });
    qApp->installEventFilter(this);
}

void ImmersiveLyricsView::renderLyrics(const ImmersiveLyricsSnapshot& snapshot)
{
    if (m_snapshot.currentLine == snapshot.currentLine && m_snapshot.hasLyrics == snapshot.hasLyrics &&
        m_snapshot.previousLines == snapshot.previousLines && m_snapshot.nextLines == snapshot.nextLines &&
        m_snapshot.lineTimes == snapshot.lineTimes && m_snapshot.currentTimeMs == snapshot.currentTimeMs &&
        m_snapshot.words == snapshot.words && m_snapshot.nextTimed == snapshot.nextTimed)
        return;

    const bool scroll = m_snapshot.hasLyrics && snapshot.hasLyrics && m_animate && UiMotion::enabled(this) &&
                        (m_snapshot.currentTimeMs != snapshot.currentTimeMs ||
                         m_snapshot.currentLine != snapshot.currentLine);
    m_transition->stop();
    // Keep the old sweep as its line recedes, even during an interrupted seek.
    if (scroll) {
        for (auto& old : m_lines)
            if (!old.leaving && old.end == 0.) {
                old.previousTimed = !m_snapshot.words.isEmpty();
                old.previousFill = old.previousTimed ? m_visibleFill : fraction();
            }
    }
    QVector<Line> next;
    const int mid = snapshot.previousLines.size()>=3 || snapshot.lineTimes.size()>=7 ? 3 : 2;
    QStringList lines = snapshot.previousLines;
    while (lines.size()<mid) lines.prepend(QString());
    lines=lines.mid(lines.size()-mid);
    lines.append(snapshot.currentTimeMs<0 ? tr("歌词即将开始") :
                  snapshot.currentLine.isEmpty()?tr("间奏"):snapshot.currentLine);
    lines.append(snapshot.nextLines.mid(0,mid));

    const bool adjacent = scroll && ((m_snapshot.lineTimes.contains(snapshot.currentTimeMs)
                          && snapshot.currentTimeMs>=0)
                          || (snapshot.lineTimes.contains(m_snapshot.currentTimeMs)
                          && m_snapshot.currentTimeMs>=0));
    const int direction = snapshot.currentTimeMs>=m_snapshot.currentTimeMs ? 1 : -1;

    if (snapshot.hasLyrics) {
        for (int i=0; i<lines.size(); ++i) {
            if (lines[i].isEmpty()) continue;
            const auto at = i==mid ? snapshot.currentTimeMs : snapshot.lineTimes.value(i,-1);
            const qreal dest=i-mid;
            Line row{lines[i],at,dest+(adjacent?direction:direction*.18),dest,0.,false};
            for (auto& old : m_lines) {
                if (old.ms!=at || old.text!=row.text) continue;
                row.start=slot(old);
                row.opacity=opacity(old);
                row.previousFill=old.previousFill;
                row.previousTimed = old.previousTimed;
                old.text.clear();
                break;
            }
            next.append(row);
        }
    }
    if (scroll) {
        for (const auto& old : m_lines) {
            if (old.text.isEmpty() || opacity(old)<.04 || old.leaving) continue;
            const qreal origin=slot(old);
            next.append({old.text, old.ms, origin, origin - (adjacent ? direction : direction * .18),
                         opacity(old), true, old.previousFill, old.previousTimed});
        }
    }
    m_snapshot=snapshot;
    m_visibleFill = 0.;
    m_boundarySent = false;
    m_lines=std::move(next);
    setAccessibleDescription(snapshot.hasLyrics ? lines.value(mid) : tr("当前歌曲暂无歌词"));
    if (scroll) {
        m_progress=0.;
        m_transition->setDuration(adjacent ? 465 : 230);
        m_transition->start();
    } else settle();
    syncMotion();
}

void ImmersiveLyricsView::setPlayback(qint64 position, qint64 duration, bool playing, double rate)
{
    rate = qIsFinite(rate) ? qBound(.5, rate, 2.) : 1.;
    if (m_playing == playing && m_position == position && m_duration == duration &&
        qFuzzyCompare(m_rate, rate))
        return;
    m_rate = rate;
    if (position < m_position)
        m_boundarySent = false;
    m_position=position;
    m_duration=duration;
    m_playing=playing;
    m_clock.restart();
    if (isVisible() || (m_compact && m_compact->isVisible()))
        syncMotion();
}

void ImmersiveLyricsView::setAnimationEnabled(bool enabled)
{
    m_animate=enabled;
    syncMotion();
}

void ImmersiveLyricsView::settle()
{
    m_transition->stop();
    m_progress=1.;
    m_lines.removeIf([](const Line& r){return r.leaving;});
    update();
}

void ImmersiveLyricsView::syncMotion()
{
    const bool active = m_animate && UiMotion::enabled(this);
    const bool compact = m_compact && m_compact->isVisible();
    const auto next = nextLineTime();
    const bool approaching =
        m_snapshot.nextTimed && next >= 0 && next <= m_position + interpolationLimit() * m_rate;
    const bool compactActive =
        compact && (!m_snapshot.words.isEmpty() || approaching) && m_animate && UiMotion::enabled(m_compact);
    if (!active && m_progress < 1.)
        settle();
    if ((active || compactActive) && m_playing && m_snapshot.hasLyrics &&
        (m_snapshot.currentTimeMs >= 0 || approaching) && m_clock.isValid() &&
        m_clock.elapsed() <= interpolationLimit()) {
        const int interval = m_snapshot.words.isEmpty() ? 33 : 16;
        if (m_tick->interval() != interval)
            m_tick->setInterval(interval);
        if (!m_tick->isActive()) m_tick->start();
    } else
        m_tick->stop();
    if (compact)
        m_compact->update();
    if (isVisible())
        update();
}

bool ImmersiveLyricsView::eventFilter(QObject* obj,QEvent* event)
{
    if (obj==qApp && event->type()==QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName()=="qtMusicReducedMotion")
        syncMotion();
    return false;
}

void ImmersiveLyricsView::hideEvent(QHideEvent* e)
{
    m_tick->stop();
    m_mouseY=-1;
    settle();
    ThemeAwareWidget::hideEvent(e);
    if (m_compact && m_compact->isVisible())
        syncMotion();
}

void ImmersiveLyricsView::showEvent(QShowEvent* e)
{
    ThemeAwareWidget::showEvent(e);
    syncMotion();
}

QSize ImmersiveLyricsView::sizeHint() const {return QSize(460,480);}

qreal ImmersiveLyricsView::center(qreal row) const
{
    const qreal step = qBound(49.,height()/7.5,84.);
    return height()*.5 + row*step + qBound(-1.,row,1.)*qMin(12.,step*.145);
}

qreal ImmersiveLyricsView::slot(const Line& line) const
{
    return line.start + (line.end-line.start)*m_progress;
}

qreal ImmersiveLyricsView::opacity(const Line& line) const
{
    return line.opacity + ((line.leaving?0.:1.)-line.opacity)*m_progress;
}

const ImmersiveLyricsView::Line* ImmersiveLyricsView::lineAt(qreal y) const
{
    qreal distance = (center(1)-center(0))*.51;
    const Line* result=nullptr;
    for (const auto& line : m_lines) {
        const qreal d=std::abs(center(slot(line))-y);
        if (line.leaving || opacity(line)<.22 || line.ms<0 || d>distance) continue;
        result=&line;
        distance=d;
    }
    return result;
}

int ImmersiveLyricsView::interpolationLimit() const
{
    // The backup transport poll runs every 500 ms.
    return !m_snapshot.words.isEmpty() || m_snapshot.nextTimed ? 550 : 360;
}

qint64 ImmersiveLyricsView::displayedPosition() const
{
    if (!m_playing || !m_clock.isValid() || !m_animate)
        return m_position;
    const auto advance = qRound64(qMin<qint64>(interpolationLimit(), m_clock.elapsed()) * m_rate);
    return m_position + advance;
}

qint64 ImmersiveLyricsView::nextLineTime() const
{
    const int mid = m_snapshot.lineTimes.size() >= 7 ? 3 : 2;
    return m_snapshot.lineTimes.value(mid + 1, -1);
}

qint64 ImmersiveLyricsView::lineEnd() const
{
    const auto end = nextLineTime();
    return end > m_snapshot.currentTimeMs ? end : m_duration;
}

LyricCursor ImmersiveLyricsView::wordCursor(const QWidget* target) const
{
    const bool smooth = m_animate && UiMotion::enabled(target);
    auto cursor = lyricCursorAt(m_snapshot.words, smooth ? displayedPosition() : m_position, nextLineTime());
    // Reduced motion still follows each cue, with no animated wipe.
    if (!smooth)
        cursor.fraction = 1.;
    return cursor;
}

qreal ImmersiveLyricsView::fraction() const
{
    if (!m_animate || !UiMotion::enabled(this) || m_snapshot.currentTimeMs<0) return 1.;
    const auto end = lineEnd();
    if (end<=m_snapshot.currentTimeMs) return 1.;
    return qBound(
        0., qreal(displayedPosition() - m_snapshot.currentTimeMs) / (end - m_snapshot.currentTimeMs), 1.);
}

void ImmersiveLyricsView::paintEvent(QPaintEvent* event)
{
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
    const QColor primary=themeColor("color.textPrimary",palette().color(QPalette::WindowText));
    const QColor accent=themeColor("color.accent",palette().color(QPalette::Highlight));
    const QColor soft=themeColor("color.textSecondary",palette().color(QPalette::Text));
    if (!m_snapshot.hasLyrics) {
        // Echo the silhouette of the grooves without inventing lyrics or timestamps.
        const QPointF pos(width()*.5,height()*.5-37);
        painter.setBrush(fade(accent,.08));
        painter.setPen(Qt::NoPen);
        painter.drawEllipse(pos,39,39);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(fade(accent,.28),1.4,Qt::SolidLine,Qt::RoundCap));
        for (int r : {23,28,33}) {
            painter.drawArc(QRectF(pos.x()-r,pos.y()-r,r*2,r*2),45*16,101*16);
            painter.drawArc(QRectF(pos.x()-r,pos.y()-r,r*2,r*2),225*16,101*16);
        }
        painter.setPen(QPen(accent,2.8,Qt::SolidLine,Qt::RoundCap));
        for (int i=-2; i<=2; ++i) {
            const qreal h=10-std::abs(i)*3.6;
            painter.drawLine(pos+QPointF(i*5,-h),pos+QPointF(i*5,h));
        }
        QFont f=font();
        f.setPixelSize(18);
        painter.setFont(f);
        painter.setPen(primary);
        painter.drawText(QRectF(0,pos.y()+54,width(),32),Qt::AlignCenter,tr("当前歌曲暂无歌词"));
        f.setPixelSize(13);
        painter.setFont(f);
        painter.setPen(soft);
        painter.drawText(QRectF(0, pos.y() + 90, width(), 28), Qt::AlignCenter,
                         tr("可在歌曲旁放同名 .lrc 或 .yrc 文件"));
        return;
    }

    const auto* hover=m_mouseY<0?nullptr:lineAt(m_mouseY);
    const int left=width()<380?27:37;
    const int span = qMax(10,width()-left-12);
    const qreal edge=height()*.5;
    const qreal step=center(2)-center(1);
    const bool wordTimed = !m_snapshot.words.isEmpty();
    const qreal progress = wordTimed ? 0. : fraction();
    const auto cursor = wordTimed ? wordCursor(this) : LyricCursor{};
    const int strongSize=qBound(23,qMin(span/14,int(step*.52)),39);
    const qreal quietSize=qBound(15.,strongSize*.65,24.);
    for (const Line& row : m_lines) {
        const qreal index=slot(row), dist=std::abs(index);
        const qreal y=center(index);
        if (y<0 || y>height()) continue;
        if (y + step * .68 + 6 < event->rect().top() || y - step * .68 - 6 > event->rect().bottom())
            continue;
        const qreal power=std::pow(qMax(0.,1.-dist),1.3);
        const qreal outer=qBound(0.,(edge-std::abs(y-edge))/(step*.7),1.);
        const bool hot=hover==&row;
        const qreal alpha=opacity(row)*outer*(hot?1.:qBound(.16, .86-.17*dist+.14*power,1.));
        if (alpha<.008) continue;

        painter.save();
        painter.setOpacity(alpha);
        const QString core=row.text.section('\n',0,0);
        const QString translation=row.text.section('\n',1).simplified();
        QFont face=font();
        face.setHintingPreference(QFont::PreferNoHinting);
        // Measure with the wider face so that hovering or moving the emphasis
        // cannot shift the wrap point in the middle of the animation.
        face.setWeight(QFont::Bold);
        int pixels=strongSize;
        const int available=span;
        face.setPixelSize(pixels);
        const int naturalWidth = QFontMetrics(face).horizontalAdvance(core);
        if (naturalWidth>available) {
            const qreal ratio=available/qreal(naturalWidth);
            pixels=qMax(qRound(strongSize*.74),qFloor(strongSize*ratio));
            face.setPixelSize(pixels);
        }
        const auto pieces=wrapped(core,face,available);
        const int count=pieces.size();
        const qreal weight = qBound(0., (power-.2)/.55, 1.);
        QFont light = face;
        light.setWeight(QFont::Normal);
        QFont sub=font();
        QStringList translated;
        if (!translation.isEmpty()) {
            sub.setPixelSize(qBound(14,qRound(strongSize*.58),20));
            const int natural = QFontMetrics(sub).horizontalAdvance(translation);
            if (natural > span)
                sub.setPixelSize(qMax(qRound(sub.pixelSize()*.86), sub.pixelSize()*span/natural));
            translated = wrapped(translation, sub, span);
        }
        const qreal mainHeight = pixels * 1.28;
        const qreal subHeight = sub.pixelSize() * 1.34;
        const qreal block = mainHeight * count + (translated.isEmpty() ? 0. : subHeight * translated.size() + 3.);
        const qreal restScale = qMin(.82, quietSize / pixels);
        const qreal scale = qMin(restScale + (1. - restScale) * power,
                                 (step * (.89 + .36 * power)) / qMax(1., block));
        const bool showTime = hot && row.ms >= 0 && dist > .6 && width() >= 365
            && scale * available < available - 56;
        const bool current = !row.leaving && row.end == 0.;
        const QFontMetrics metrics(face);
        const int firstWidth = qMax(1, metrics.horizontalAdvance(pieces.front()));
        const int secondWidth = count == 1 ? 0 : qMax(1, metrics.horizontalAdvance(pieces.back()));
        const bool timed = current ? wordTimed : row.previousTimed;
        qreal fill = current ? progress : row.previousFill;
        if (current && wordTimed) {
            fill = highlightWidth(cursor, metrics, core, pieces, firstWidth) / (firstWidth + secondWidth);
            m_visibleFill = fill;
        }
        if (hot && row.ms>=0) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(fade(accent,.08));
            const qreal half=qMax(17.,block*scale*.5+4);
            painter.drawRoundedRect(QRectF(0,y-half,width(),half*2),11,11);
            painter.setBrush(accent);
            painter.drawPolygon(QPolygonF{{left*.5-3,y-6},{left*.5+6,y},{left*.5-3,y+6}});
            if (showTime) {
                QFont stamp("Consolas");
                stamp.setPixelSize(13);
                painter.setFont(stamp);
                painter.setPen(accent);
                painter.drawText(QRectF(width()-55,y-12,49,24),Qt::AlignCenter,timeLabel(row.ms));
            }
        } else if (power>.05) {
            painter.setPen(QPen(fade(accent,power),2.7,Qt::SolidLine,Qt::RoundCap));
            for (int j=-1;j<=1;++j) {
                const qreal rise=m_playing?std::sin(fill*18+j*2.1):0.;
                const qreal half=(j==0?8.:4.)+rise*2.2;
                const qreal x=left*.49+j*5;
                painter.drawLine(QPointF(x,y-half),QPointF(x,y+half));
            }
        }

        painter.translate(left,y-block*scale*.5);
        painter.scale(scale,scale);
        const QColor lit = blend(primary, accent, qMin(1., power * 1.2));
        for (int k=0;k<count;++k) {
            const QString& part=pieces[k];
            const QRectF area(0,k*mainHeight,available+2,mainHeight);
            if (power > 0. && (current || fill > 0.)) {
                const int used = k == 0 ? firstWidth : secondWidth;
                const qreal offset = fill * (firstWidth + secondWidth) - (k == 0 ? 0 : firstWidth);
                const qreal boundary = qBound(0., offset / used, 1.);
                painter.setPen(sweepPen(used, boundary, lit, primary, timed));
            } else painter.setPen(hot ? accent : primary);
            const auto draw = [&](const QFont& style, qreal amount) {
                if (amount <= 0.) return;
                painter.setOpacity(alpha * amount);
                painter.setFont(style);
                painter.drawText(area,Qt::AlignVCenter|Qt::AlignLeft|Qt::TextSingleLine,part);
            };
            draw(light,1. - weight);
            draw(face,weight);
        }
        if (!translated.isEmpty()) {
            painter.setOpacity(alpha);
            painter.setFont(sub);
            painter.setPen(fade(primary,.73));
            for (int k = 0; k < translated.size(); ++k) {
                const QRectF area(0, mainHeight*count + 3 + k*subHeight, available + 2, subHeight);
                painter.drawText(area, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, translated[k]);
            }
        }
        painter.restore();
    }
}

void ImmersiveLyricsView::mouseMoveEvent(QMouseEvent* event)
{
    m_mouseY=event->position().y();
    const auto* line=lineAt(m_mouseY);
    setCursor(line?Qt::PointingHandCursor:Qt::ArrowCursor);
    setToolTip(line?timeLabel(line->ms)+QStringLiteral("   ")+line->text:QString());
    update();
}

void ImmersiveLyricsView::leaveEvent(QEvent*)
{
    m_mouseY=-1;
    unsetCursor();
    update();
}

void ImmersiveLyricsView::mousePressEvent(QMouseEvent* event)
{
    if (event->button()==Qt::LeftButton) {
        if (const auto* row=lineAt(event->position().y())) {
            emit lineSeekRequested(row->ms);
            event->accept();
            return;
        }
    }
    ThemeAwareWidget::mousePressEvent(event);
}

#include "mvplayercontrols.h"

#include "widgets/libraryart.h"
#include "widgets/uimotion.h"

#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include <QToolTip>

namespace {
constexpr int margin = 8;
QColor fade(QColor color, int alpha)
{
    color.setAlpha(alpha);
    return color;
}

QFont type(QFont base, int size, QFont::Weight weight = QFont::Normal)
{
    base.setPixelSize(size);
    base.setWeight(weight);
    return base;
}

void triangle(QPainter& p, QPointF center, qreal radius, const QColor& color)
{
    p.save();
    p.translate(center);
    p.setBrush(color);
    p.setPen(QPen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolygon(QPolygonF{{-radius * .6, -radius}, {radius, 0.}, {-radius * .6, radius}});
    p.restore();
}
}

MvPoster::MvPoster(QWidget* parent) : QPushButton(parent)
{
    setObjectName(QStringLiteral("mvPoster"));
    setProperty("motionBoundary", true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(240, 135);
    setAutoDefault(false);
    m_emphasis.setDuration(340);
    m_emphasis.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_emphasis, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_amount = v.toReal();
        update();
    });
}

void MvPoster::present(Mode mode, const QString& heading, const QString& hint)
{
    if (m_mode == mode && m_heading == heading && m_hint == hint)
        return;
    m_heading = heading;
    m_hint = hint;
    m_mode = mode;
    switch (mode) {
    case Mode::Replay:
        setText(tr("重新播放"));
        break;
    case Mode::Retry:
        setText(tr("重试"));
        break;
    case Mode::Waiting:
        setText(tr("取消打开"));
        break;
    case Mode::Choose:
    case Mode::Unavailable:
        setText(tr("选择视频"));
        break;
    }
    setAccessibleName(text());
    setAccessibleDescription(heading + QStringLiteral("  ") + hint);
    setToolTip(mode == Mode::Unavailable || mode == Mode::Retry ? hint.toHtmlEscaped() : QString());
    update();
}

void MvPoster::setDropReady(bool ready)
{
    if (m_dropReady == ready)
        return;
    m_dropReady = ready;
    animateHover(ready || underMouse());
    update();
}

void MvPoster::animateHover(bool over)
{
    m_emphasis.stop();
    if (!UiMotion::enabled(this)) {
        m_amount = 0.;
        update();
        return;
    }
    m_emphasis.setStartValue(m_amount);
    m_emphasis.setEndValue(over ? 1. : 0.);
    m_emphasis.start();
}

void MvPoster::enterEvent(QEnterEvent* e)
{
    QPushButton::enterEvent(e);
    animateHover(true);
}
void MvPoster::leaveEvent(QEvent* e)
{
    QPushButton::leaveEvent(e);
    animateHover(m_dropReady);
}
void MvPoster::hideEvent(QHideEvent* e)
{
    m_emphasis.stop();
    m_dropReady = false;
    m_amount = 0.;
    QPushButton::hideEvent(e);
}

void MvPoster::paintEvent(QPaintEvent*)
{
    const auto scene = LibraryArt::image(palette().color(QPalette::Window),
                                         qApp->property("qtMusicTheme.scene.image").toString());
    if (scene != m_scene) {
        m_scene = scene;
        m_artwork = QPixmap(scene);
    }
    const bool tight = height() < 290 || width() < 650;
    const bool small = height() < 205 || width() < 475;
    const bool hot = m_dropReady || underMouse() || hasFocus();
    const QColor paper(255, 248, 233);
    const QColor ink(17, 32, 42);
    const QColor apricot(255, 186, 123);
    const qreal motion = UiMotion::enabled(this) ? m_amount : 0.;
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing);
    QPainterPath mask;
    const auto bounds = QRectF(rect()).adjusted(.5, .5, -.5, -.5);
    mask.addRoundedRect(bounds, tight ? 14 : 20, tight ? 14 : 20);
    p.setClipPath(mask);
    p.fillRect(rect(), ink);
    if (!m_artwork.isNull()) {
        // Pin the sun near the right third across wide and narrow viewports.
        const qreal scale = qMax(width() / qreal(m_artwork.width()), height() / qreal(m_artwork.height())) *
                            (1. + motion * .023);
        const QSizeF size = QSizeF(m_artwork.size()) * scale;
        const QRectF photo((width() - size.width()) * .69, (height() - size.height()) * .53, size.width(),
                           size.height());
        p.drawPixmap(photo, m_artwork, QRectF(m_artwork.rect()));
    }
    QLinearGradient shade(0, 0, width(), height() * .08);
    shade.setColorAt(0., fade(ink, 244));
    shade.setColorAt(.27, fade(ink, 212));
    shade.setColorAt(.48, fade(ink, tight ? 158 : 121));
    shade.setColorAt(.73, fade(ink, 9));
    shade.setColorAt(1., fade(ink, 21));
    p.fillRect(rect(), shade);

    const int inset = small ? 12 : tight ? 19 : 29;
    const int mark = small ? 13 : tight ? 19 : 25;
    p.setPen(QPen(fade(paper, m_dropReady ? 255 : 155), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    for (int x : {1, -1})
        for (int y : {1, -1}) {
            QPoint a(x > 0 ? inset : width() - inset, y > 0 ? inset : height() - inset);
            p.drawPolyline(QPolygonF{a + QPoint(0, y * mark), a, a + QPoint(x * mark, 0)});
        }
    const int left = qMax(inset + 15, qRound(width() * .072));
    const int titleSize = small ? 22 : tight ? 31 : qBound(36, width() / 24, 54);
    const int top = qRound(height() * .5) - (small ? 44 : tight ? 67 : 96);
    const int textWidth = qMax(125, qRound(width() * .52) - left);
    p.setPen(paper);
    p.setFont(type(font(), titleSize, QFont::DemiBold));
    auto title = m_dropReady ? tr("松开即可播放") : m_heading;
    p.drawText(QRect(left, top, textWidth, titleSize + 18), Qt::AlignVCenter | Qt::AlignLeft,
               p.fontMetrics().elidedText(title, Qt::ElideRight, textWidth));
    if (!small) {
        p.setPen(fade(paper, 232));
        p.setFont(type(font(), tight ? 13 : 16));
        p.drawText(QRect(left, top + titleSize + 18, textWidth, 28), Qt::AlignLeft | Qt::AlignVCenter,
                   p.fontMetrics().elidedText(m_hint, Qt::ElideRight, textWidth));
    }

    const int h = small ? 33 : tight ? 38 : 46;
    const int y = top + (small ? 53 : tight ? 97 : 144);
    p.setFont(type(font(), tight ? 14 : 16, QFont::DemiBold));
    const int w = p.fontMetrics().horizontalAdvance(text()) + (tight ? 56 : 70);
    const QRectF button(left, y + (isDown() ? 1 : -motion * 2), w, h);
    p.setPen(Qt::NoPen);
    p.setBrush(hot ? apricot : paper);
    p.drawRoundedRect(button, h * .5, h * .5);
    const QPointF symbol = button.center() + QPointF(-w * .5 + h * .63, 0);
    if (m_mode == Mode::Waiting) {
        p.setPen(QPen(ink, 2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(symbol + QPointF(-4, -4), symbol + QPointF(4, 4));
        p.drawLine(symbol + QPointF(-4, 4), symbol + QPointF(4, -4));
    } else
        triangle(p, symbol, tight ? 5. : 6.5, ink);
    p.setPen(ink);
    p.drawText(button.adjusted(tight ? 21 : 25, 0, 0, 0), Qt::AlignCenter, text());
    if (m_dropReady || hasFocus()) {
        p.setPen(QPen(apricot, 4.));
        p.setBrush(Qt::NoBrush);
        p.drawPath(mask);
    }
}

MvTransportButton::MvTransportButton(Glyph glyph, const QString& label, QWidget* parent)
    : QPushButton(parent), m_glyph(glyph)
{
    setProperty("motionBoundary", true);
    setFixedSize(sizeHint());
    setAutoDefault(false);
    setCursor(Qt::PointingHandCursor);
    setGlyph(glyph, label);
}

QSize MvTransportButton::sizeHint() const
{
    // Text belongs to accessibility and tooltips. Only the glyph is painted.
    const int side = m_glyph == Play || m_glyph == Pause ? 46 : 36;
    return QSize(side, side);
}

void MvTransportButton::setGlyph(Glyph glyph, const QString& label)
{
    m_glyph = glyph;
    setText(label);
    setAccessibleName(label);
    update();
}

void MvTransportButton::paintEvent(QPaintEvent*)
{
    const bool filled = m_glyph == Play || m_glyph == Pause;
    const bool hot = isEnabled() && (underMouse() || hasFocus());
    const QColor accent = palette().color(QPalette::Highlight);
    const QColor color = palette().color(QPalette::WindowText);
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    p.translate(width() * .5, height() * .5);
    if (!isEnabled())
        p.setOpacity(.4);
    if (isDown())
        p.scale(.91, .91);
    p.setPen(Qt::NoPen);
    if (filled || hot || isChecked()) {
        p.setBrush(filled ? (hot ? accent.lighter(112) : accent) : fade(accent, hot ? 37 : 25));
        const qreal r = width() * .5 - 2;
        p.drawEllipse(QPointF(), r, r);
    }
    if (hasFocus()) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(fade(accent, 168), 1.4));
        p.drawEllipse(QPointF(), width() * .5 - .8, height() * .5 - .8);
    }
    const auto ink = filled               ? palette().color(QPalette::HighlightedText)
                     : hot || isChecked() ? accent
                                          : color;
    p.setPen(QPen(ink, 1.85, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    switch (m_glyph) {
    case Play:
        triangle(p, {}, 7.8, ink);
        break;
    case Pause:
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        for (int x : {-6, 2})
            p.drawRoundedRect(x, -8, 4, 16, 1.5, 1.5);
        break;
    case Stop:
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        p.drawRoundedRect(-6, -6, 12, 12, 2, 2);
        break;
    case ForwardFive:
    case BackFive: {
        p.save();
        if (m_glyph == ForwardFive)
            p.scale(-1, 1);
        p.drawArc(QRectF(-8.5, -7., 17., 17.), 105 * 16, -305 * 16);
        p.drawPolyline(QPolygonF{{.8, -10.2}, {-2.8, -6.7}, {.8, -3.7}});
        p.restore();
        p.setFont(type(font(), 11, QFont::Bold));
        p.drawText(QRectF(-6, -5, 12, 15), Qt::AlignCenter, QStringLiteral("5"));
        break;
    }
    case Volume:
    case Muted:
        p.drawPolygon(QPolygonF{{-10, -3}, {-6, -3}, {-1, -7.5}, {-1, 7.5}, {-6, 3}, {-10, 3}});
        if (m_glyph == Volume) {
            for (int r : {5, 9})
                p.drawArc(QRectF(0. - r, -r, 2 * r, 2 * r), -45 * 16, 90 * 16);
        } else {
            p.drawLine(4, -3, 10, 3);
            p.drawLine(4, 3, 10, -3);
        }
        break;
    case Expand:
    case Collapse:
        for (int x : {-1, 1})
            for (int y : {-1, 1}) {
                const int corner = m_glyph == Expand ? 8 : 3;
                const int end = 11 - corner;
                p.drawPolyline(QPolygonF{QPoint(x * corner, y * end), QPoint(x * corner, y * corner),
                                         QPoint(x * end, y * corner)});
            }
        break;
    }
}

MvSlider::MvSlider(QWidget* parent) : QSlider(Qt::Horizontal, parent)
{
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(20);
    setMouseTracking(true);
    setTracking(true);
}

int MvSlider::valueAt(int x) const
{
    return QStyle::sliderValueFromPosition(minimum(), maximum(), x - margin, qMax(1, width() - margin * 2),
                                           invertedAppearance() != isRightToLeft());
}

void MvSlider::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled())
        p.setOpacity(.42);
    const int span = qMax(1, width() - margin * 2);
    const int offset = QStyle::sliderPositionFromValue(minimum(), maximum(), sliderPosition(), span);
    if (invertedAppearance() != isRightToLeft()) {
        p.translate(width(), 0);
        p.scale(-1., 1.);
    }
    p.translate(margin, height() * .5);
    const qreal thickness = isEnabled() && (underMouse() || isSliderDown()) ? 5 : 4;
    const QColor ink = palette().color(QPalette::WindowText);
    const QColor accent = palette().color(QPalette::Highlight);
    p.setPen(QPen(fade(ink, 46), thickness, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(0, 0, span, 0);
    if (offset > 0) {
        p.setPen(QPen(accent, thickness, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(0, 0, offset, 0);
    }
    if (isEnabled() && m_hover >= 0 && !isSliderDown()) {
        p.setPen(Qt::NoPen);
        p.setBrush(fade(ink, 113));
        p.drawEllipse(QPointF(QStyle::sliderPositionFromValue(minimum(), maximum(), m_hover, span), 0), 3.5,
                      3.5);
    }
    if (isEnabled()) {
        p.setPen(QPen(palette().color(QPalette::Window), 1.6));
        p.setBrush(accent);
        const int r = isSliderDown() || hasFocus() || underMouse() ? 7 : 5;
        p.drawEllipse(QPointF(offset, 0), r, r);
    }
}

void MvSlider::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) {
        e->ignore();
        return;
    }
    setSliderDown(true);
    setSliderPosition(valueAt(qRound(e->position().x())));
    e->accept();
}

void MvSlider::mouseMoveEvent(QMouseEvent* e)
{
    m_hover = valueAt(qRound(e->position().x()));
    if (isSliderDown())
        setSliderPosition(m_hover);
    if (m_duration > 0 && maximum() > 0) {
        const QPoint at = mapToGlobal(QPoint(qRound(e->position().x()), -20));
        QToolTip::showText(at, timeText(m_duration * m_hover / maximum()), this);
    }
    update();
}

void MvSlider::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton || !isSliderDown()) {
        e->ignore();
        return;
    }
    setSliderPosition(valueAt(qRound(e->position().x())));
    setSliderDown(false);
    e->accept();
}

void MvSlider::leaveEvent(QEvent* e)
{
    m_hover = -1;
    if (m_duration > 0)
        QToolTip::hideText();
    QSlider::leaveEvent(e);
    update();
}

void MvSlider::cancelDrag()
{
    const QSignalBlocker block(this);
    setSliderDown(false);
    m_hover = -1;
}

void MvSlider::hideEvent(QHideEvent* e)
{
    cancelDrag();
    QSlider::hideEvent(e);
}

QString MvSlider::timeText(qint64 milliseconds)
{
    const qint64 seconds = qMax(qint64(0), milliseconds) / 1000;
    if (seconds >= 3600)
        return QStringLiteral("%1:%2:%3")
            .arg(seconds / 3600)
            .arg(seconds / 60 % 60, 2, 10, QLatin1Char('0'))
            .arg(seconds % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2")
        .arg(seconds / 60, 2, 10, QLatin1Char('0'))
        .arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

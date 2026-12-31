#include "petcontrols.h"
#include "petpreview.h"
#include "widgets/libraryart.h"
#include "widgets/uimotion.h"

#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QResizeEvent>
#include <QTabBar>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

namespace DesktopPet {
namespace {
QColor translucent(QColor color, int alpha)
{
    color.setAlpha(alpha);
    return color;
}

void focusFrame(QPainter& p, const QWidget* w)
{
    if (!w->hasFocus()) return;
    p.setPen(QPen(w->palette().color(QPalette::Highlight), 1.2, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(w->rect().adjusted(1,1,-1,-1), 8, 8);
}

class MoodButton final : public QAbstractButton
{
public:
    MoodButton(Sticker mood, const QString& label, QWidget* parent)
        : QAbstractButton(parent), m_art(QStringLiteral(":/desktop_pet/stickers/%1.png").arg(stickerName(mood)))
    {
        setObjectName(QStringLiteral("petMood-") + stickerName(mood));
        setAccessibleName(QStringLiteral("送出%1表情").arg(label));
        setText(label);
        setToolTip(accessibleName());
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setMinimumSize(42, 54);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_pulse.setObjectName(QStringLiteral("petMoodBounce"));
        m_pulse.setDuration(1160);
        m_pulse.setLoopCount(-1);
        m_pulse.setStartValue(0.);
        m_pulse.setEndValue(1.);
        connect(&m_pulse, &QVariantAnimation::valueChanged, this, [this] {
            if (!UiMotion::enabled(this)) m_pulse.stop();
            update();
        });
    }
    QSize sizeHint() const override { return {102, 54}; }
protected:
    void enterEvent(QEnterEvent* event) override
    {
        QAbstractButton::enterEvent(event);
        if (UiMotion::enabled(this)) m_pulse.start();
        update();
    }
    void leaveEvent(QEvent* event) override
    {
        m_pulse.stop();
        update();
        QAbstractButton::leaveEvent(event);
    }
    void hideEvent(QHideEvent* event) override
    {
        m_pulse.stop();
        QAbstractButton::hideEvent(event);
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const bool moving = m_pulse.state() == QAbstractAnimation::Running;
        const bool highlight = moving || underMouse() || hasFocus() || isDown();
        const QColor accent = palette().color(QPalette::Highlight);
        if (highlight) {
            p.setPen(Qt::NoPen);
            p.setBrush(translucent(accent, isDown() ? 40 : 20));
            p.drawRoundedRect(rect().adjusted(1,2,-1,-2), 9, 9);
        }
        const int label = fontMetrics().horizontalAdvance(text());
        const bool withText = width() >= 58 + label;
        const qreal x = (width() - (withText ? label + 7 : 0)) / 2.;
        const qreal t = moving ? m_pulse.currentValue().toReal() * 6.28318530718 : 0;
        const qreal lift = (1. - std::cos(t)) * 1.65;
        const qreal side = isDown() ? 36 : 41 + lift;
        p.save();
        p.translate(x, height()/2. + 1 - lift);
        p.rotate(7 * std::sin(t));
        // Prefilter the 512px source once per display scale. Straight bilinear
        // sampling at tray size loses the eyelashes and thin outlines.
        const int pixels = qRound(84 * devicePixelRatioF());
        if (m_small.width() != pixels)
            m_small = m_art.scaled(pixels, pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        p.drawPixmap(QRectF(-side/2,-side/2,side,side),m_small,QRectF(m_small.rect()));
        p.restore();
        if (withText) {
            p.setPen(palette().color(QPalette::WindowText));
            p.drawText(QRectF(x+25, 0, label+2, height()), Qt::AlignLeft | Qt::AlignVCenter, text());
        }
        focusFrame(p, this);
    }
private:
    QPixmap m_art;
    QPixmap m_small;
    QVariantAnimation m_pulse{this};
};
}

QIcon danceThumbnail(const QString& file)
{
    // Sample a pose after the opening stance. No animated thumbnails or
    // background decoders are needed while choosing a dance.
    QImageReader reader(file.isEmpty() ? QStringLiteral(":/desktop_pet/anim/dance-loop.webp") : file);
    QImage pose;
    for (int i = 0; i < 4; ++i) {
        const auto frame = reader.read();
        if (frame.isNull()) break;
        pose = frame;
    }
    return QIcon(QPixmap::fromImage(pose.scaled(144,144,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
}

QWidget* reactionStrip(PetPreview* preview, QWidget* parent)
{
    auto* strip = new QWidget(parent);
    strip->setObjectName(QStringLiteral("petMoodStrip"));
    auto* row = new QHBoxLayout(strip);
    row->setContentsMargins(0,0,0,0);
    row->setSpacing(2);
    const QList<QPair<Sticker, QString>> moods{
        {Sticker::Happy, QStringLiteral("微笑")}, {Sticker::Joy, QStringLiteral("大笑")},
        {Sticker::Surprised, QStringLiteral("惊讶")}, {Sticker::Angry, QStringLiteral("生气")},
        {Sticker::Sad, QStringLiteral("难过")}, {Sticker::Cry, QStringLiteral("哭哭")}
    };
    for (const auto& mood : moods) {
        auto* button = new MoodButton(mood.first, mood.second, strip);
        QObject::connect(button, &QAbstractButton::clicked, preview,
                         [preview, sticker = mood.first] { preview->sendSticker(sticker); });
        row->addWidget(button, 1);
    }
    return strip;
}

void CompanionPage::resizeEvent(QResizeEvent* event)
{
    QScrollArea::resizeEvent(event);
    if (hero) hero->setFixedHeight(qBound(150, viewport()->height() - 328, 214));
}

PetTabs::PetTabs(QWidget* parent) : QTabWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(this, &QTabWidget::currentChanged, this, [this] {
        for (int i = 0; i < count(); ++i)
            widget(i)->setSizePolicy(QSizePolicy::Preferred,
                i == currentIndex() ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        updateGeometry();
    });
}

QSize PetTabs::sizeHint() const
{
    const auto base = QTabWidget::sizeHint();
    if (!currentWidget()) return base;
    const int header = qMax(tabBar()->sizeHint().height(), cornerWidget() ? cornerWidget()->sizeHint().height() : 0);
    return {base.width(), header + currentWidget()->sizeHint().height() + 4};
}

QSize PetTabs::minimumSizeHint() const
{
    return {QTabWidget::minimumSizeHint().width(), sizeHint().height()};
}

LakeScene::LakeScene(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("petHero"));
    setMinimumHeight(200);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void LakeScene::paintEvent(QPaintEvent*)
{
    const auto bg = palette().color(QPalette::Window);
    const auto scale = devicePixelRatioF();
    const QSize pixels = size() * scale;
    if (m_backdrop.size() != pixels || m_backdrop.devicePixelRatioF() != scale || m_background != bg) {
        m_background = bg;
        m_backdrop = QPixmap(pixels);
        m_backdrop.setDevicePixelRatio(scale);
        m_backdrop.fill(Qt::transparent);
        QPainter p(&m_backdrop);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath shape;
        shape.addRoundedRect(rect(), 15, 15);
        p.setClipPath(shape);
        const bool dark = bg.lightness() < 135;
        const QColor paper = dark ? QColor("#132637") : QColor("#fbebd5");
        p.fillRect(rect(), paper);
        const QPixmap lake(LibraryArt::image(bg, {}));
        if (!lake.isNull()) {
            // Leave the sun between the controls and the speech bubble. The
            // mountains give the character a quieter outline than the trees.
            const QSizeF target(width() * .71, height());
            const auto source = target.scaled(lake.size(), Qt::KeepAspectRatio);
            p.save();
            p.translate(width(),0);
            p.scale(-1,1);
            p.drawPixmap(QRectF(QPointF(),target), lake, QRectF((lake.width() - source.width())*.5,
                         (lake.height() - source.height())*.49, source.width(), source.height()));
            p.restore();
        }
        QLinearGradient wash(0,0,width(),0);
        wash.setColorAt(0.0, paper);
        wash.setColorAt(.30, paper);
        wash.setColorAt(.43, translucent(paper,120));
        wash.setColorAt(.55, translucent(paper,0));
        wash.setColorAt(1., translucent(paper,48));
        p.fillRect(rect(), wash);
    }
    QPainter p(this);
    p.drawPixmap(0,0,m_backdrop);
}

Switch::Switch(const QString& text, QWidget* parent) : QCheckBox(text, parent)
{
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_slide.setDuration(155);
    m_slide.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_slide, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(this, &QCheckBox::toggled, this, [this](bool on) {
        const qreal from = m_slide.state() == QAbstractAnimation::Running
            ? m_slide.currentValue().toReal() : (on ? 0. : 1.);
        m_slide.stop();
        if (UiMotion::enabled(this)) {
            m_slide.setStartValue(from);
            m_slide.setEndValue(on ? 1. : 0.);
            m_slide.start();
        }
        update();
    });
}

QSize Switch::sizeHint() const
{
    return {fontMetrics().horizontalAdvance(text()) + 59, qMax(38,fontMetrics().height()+14)};
}

void Switch::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto fg = palette().color(QPalette::WindowText);
    const auto accent = palette().color(QPalette::Highlight);
    const qreal y = height() / 2.;
    const qreal x = 7.;
    const bool animating = m_slide.state() == QAbstractAnimation::Running
                           && m_slide.endValue().toBool() == isChecked();
    const qreal progress = animating ? m_slide.currentValue().toReal() : isChecked() ? 1. : 0.;
    p.setPen(Qt::NoPen);
    if (underMouse() || isDown()) {
        p.setBrush(translucent(accent, isDown() ? 28 : 14));
        p.drawRoundedRect(rect(),7,7);
    }
    p.setBrush(isChecked() ? accent : translucent(fg, 78));
    p.drawRoundedRect(QRectF(x,y-9.5,34,19),9.5,9.5);
    p.setBrush(isChecked() ? palette().color(QPalette::HighlightedText) : Qt::white);
    p.drawEllipse(QPointF(x+9.5+15*progress,y),7.,7.);
    p.setPen(fg);
    p.drawText(QRect(52,0,width()-55,height()),Qt::AlignLeft | Qt::AlignVCenter,text());
    focusFrame(p,this);
}
}

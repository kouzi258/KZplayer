#include "playbackspeedplugin.h"
#include "qtmusic_tool_readme.h"
#include "interface/IPlaybackRate.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "widgets/pageinsets.h"
#include "widgets/uimotion.h"
#include <QGridLayout>
#include <QFrame>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <algorithm>
#include <array>

namespace {
constexpr std::array<double, 7> playbackRates{0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0};

// Keep the seven accessible preset buttons as the single source of input.
class RateRuler final : public QWidget
{
public:
    RateRuler(QButtonGroup* rates, QWidget* parent) : QWidget(parent), m_rates(rates)
    {
        setFixedHeight(66);
        setCursor(Qt::PointingHandCursor);
        m_travel.setObjectName(QStringLiteral("speedNeedleTravel"));
        m_travel.setDuration(265);
        m_travel.setEasingCurve(QEasingCurve::OutCubic);
        connect(&m_travel, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
            m_position = value.toReal();
            if (!UiMotion::enabled(this)) settle();
            update();
        });
        connect(rates, &QButtonGroup::idToggled, this, [this](int index, bool checked) {
            if (!checked) { update(); return; }
            if (m_position < 0 || !UiMotion::enabled(this)) {
                settle();
                return;
            }
            // Only the painted needle travels. The button, rate and backend
            // are updated synchronously, even during repeated selections.
            m_travel.stop();
            m_travel.setStartValue(m_position);
            m_travel.setEndValue(qreal(index));
            m_travel.start();
        });
    }

protected:
    void hideEvent(QHideEvent* event) override
    {
        settle();
        QWidget::hideEvent(event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto ink = palette().color(QPalette::WindowText);
        const auto accent = palette().color(QPalette::Highlight);
        const qreal step = width() / qreal(playbackRates.size());
        const int selected = m_rates->checkedId();
        for (int tick = -4; tick <= 64; ++tick) {
            const bool major = tick % 10 == 0;
            QColor color = ink;
            color.setAlpha(major ? 130 : 46);
            const qreal x = step * (0.5 + tick / 10.0);
            const qreal length = major ? 28 : tick % 5 == 0 ? 17 : 9;
            painter.setPen(QPen(color, major ? 2 : 1.5, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QPointF(x, 37 - length / 2), QPointF(x, 37 + length / 2));
        }
        if (selected >= 0) {
            const qreal x = step * (0.5 + (m_travel.state() == QAbstractAnimation::Running ? m_position : selected));
            painter.setPen(QPen(accent, 3.5, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QPointF(x, 17), QPointF(x, 57));
            painter.setBrush(accent);
            painter.setPen(Qt::NoPen);
            painter.drawPolygon(QPolygonF{{x - 5, 3}, {x + 5, 3}, {x, 10}});
        }
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton) return;
        const int index = qBound(0, int(event->position().x() * playbackRates.size() / width()),
                                 int(playbackRates.size()) - 1);
        if (auto* preset = m_rates->button(index)) preset->click();
    }
private:
    void settle()
    {
        m_travel.stop();
        m_position = m_rates->checkedId();
        update();
    }
    QButtonGroup* m_rates;
    QVariantAnimation m_travel{this};
    qreal m_position = -1;
};
}

QByteArray PlaybackSpeedPlugin::toolReadme() const { return QByteArray(qtMusicToolReadme); }
IPlaybackRate* PlaybackSpeedPlugin::backend() const { return qobject_cast<IPlaybackRate*>(m_backend.data()); }

bool PlaybackSpeedPlugin::initialize()
{
    auto* host = dynamic_cast<IHostCapabilityProvider*>(m_core);
    m_backend = host ? host->hostCapability(PluginCapabilities::PlaybackRate) : nullptr;
    if (!backend()) return false;
    if (m_page) return true;
    m_page = new QWidget;
    m_page->setObjectName("musicSpeedPage");
    m_page->setProperty("pluginPage", true);
    auto* layout = new QVBoxLayout(m_page);
    PageInsets::apply(m_page, 700);
    layout->addStretch(1);
    auto* title = new QLabel(widgetTitle(), m_page);
    title->setProperty("textRole", "title");
    title->setAlignment(Qt::AlignCenter);
    layout->addWidget(title);
    auto* card = new QFrame(m_page);
    card->setProperty("surfaceRole", "panel");
    auto* controls = new QVBoxLayout(card);
    controls->setContentsMargins(24, 24, 24, 26);
    controls->setSpacing(8);
    auto* caption = new QLabel(tr("当前播放速度"), card);
    caption->setProperty("textRole", "secondary");
    caption->setAlignment(Qt::AlignCenter);
    controls->addWidget(caption);
    m_value = new QLabel(card);
    m_value->setObjectName("musicSpeedValue");
    m_value->setAlignment(Qt::AlignCenter);
    m_value->setAccessibleName(caption->text());
    controls->addWidget(m_value);
    m_rates = new QButtonGroup(m_page);
    auto* ruler = new RateRuler(m_rates, card);
    ruler->setObjectName("musicSpeedRuler");
    controls->addWidget(ruler);
    auto* presets = new QGridLayout;
    presets->setSpacing(8);
    for (int index = 0; index < int(playbackRates.size()); ++index) {
        const auto rate = playbackRates[index];
        auto* choice = new QPushButton(QStringLiteral("%1×").arg(rate), card);
        choice->setAccessibleName(tr("%1 倍速").arg(rate));
        choice->setCheckable(true);
        choice->setMinimumHeight(36);
        choice->setCursor(Qt::PointingHandCursor);
        choice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        presets->addWidget(choice, 0, index);
        presets->setColumnStretch(index, 1);
        m_rates->addButton(choice, index);
    }
    controls->addLayout(presets);
    m_status = new QLabel(card);
    m_status->setWordWrap(true);
    m_status->setAlignment(Qt::AlignCenter);
    m_status->hide();
    controls->addWidget(m_status);
    layout->addWidget(card);
    auto* note = new QLabel(tr("选择 1× 可恢复原速。停用插件后也会自动恢复。"), m_page);
    note->setProperty("textRole", "secondary");
    note->setAlignment(Qt::AlignCenter);
    note->setWordWrap(true);
    layout->addWidget(note);
    layout->addStretch(2);
    connect(m_rates, &QButtonGroup::idClicked, this, [this](int index) {
        QString error;
        invokeTool(QStringLiteral("plugin.speed.set"), {{"rate", playbackRates[index]}}, &error);
        if (!error.isEmpty()) {
            updateSelection();
            m_status->setText(tr("当前无法设置播放速度"));
            m_status->show();
        }
    });
    return true;
}

bool PlaybackSpeedPlugin::startPlugin()
{
    m_running = backend() && m_page;
    m_quiescing = false;
    if (m_running) updateSelection();
    return m_running;
}

bool PlaybackSpeedPlugin::stopPlugin()
{
    if (m_running && !m_quiescing && backend()) backend()->setPlaybackRate(1.0);
    m_running = false;
    return true;
}

void PlaybackSpeedPlugin::cleanup()
{
    stopPlugin();
    delete m_page.data();
    m_backend.clear();
}

void PlaybackSpeedPlugin::updateSelection()
{
    if (!m_rates || !backend()) return;
    const double rate = backend()->playbackRate();
    m_value->setText(QStringLiteral("%1×").arg(rate));
    for (auto* choice : m_rates->buttons())
        choice->setChecked(qAbs(playbackRates[m_rates->id(choice)] - rate) < 0.001);
}

QJsonObject PlaybackSpeedPlugin::invokeTool(const QString& name, const QJsonObject& arguments, QString* error)
{
    if (!m_running || m_quiescing || !backend()) {
        *error = QStringLiteral("PLUGIN_TOOL_UNAVAILABLE");
        return {};
    }
    if (name == "plugin.speed.set" || name == "plugin.speed.adjust") {
        double rate = arguments.value("rate").toDouble(-1);
        if (name == "plugin.speed.adjust") {
            const int step = arguments.value("step").toInt();
            if (step != -1 && step != 1) {
                *error = QStringLiteral("INVALID_ARGUMENTS");
                return {};
            }
            const auto current = backend()->playbackRate();
            const auto first = playbackRates.begin(), last = playbackRates.end();
            if (step > 0) {
                const auto higher = std::upper_bound(first, last, current);
                rate = higher == last ? playbackRates.back() : *higher;
            } else {
                const auto lower = std::lower_bound(first, last, current);
                rate = lower == first ? playbackRates.front() : *(lower - 1);
            }
        } else if (!arguments.value("rate").isDouble() || std::find(playbackRates.begin(), playbackRates.end(), rate) == playbackRates.end()) {
            *error = QStringLiteral("INVALID_ARGUMENTS");
            return {};
        }
        if (!backend()->setPlaybackRate(rate)) {
            *error = QStringLiteral("RATE_UNAVAILABLE");
            return {};
        }
    } else if (name != "plugin.speed.get") {
        *error = QStringLiteral("UNKNOWN_COMMAND");
        return {};
    }
    const double actual = backend()->playbackRate();
    const QString message = tr("当前音乐播放速度为 %1 倍。").arg(actual);
    updateSelection();
    m_status->hide();
    return {{"rate", actual}, {"message", message}};
}

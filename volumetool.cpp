#include "volumetool.h"

#include "themediconbutton.h"
#include "interface/IAudioOutputService.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPalette>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QVariant>
#include <QVBoxLayout>

VolumeTool::VolumeTool(QWidget* parent)
    : ThemeAwareWidget(parent)
    , m_muteButton(new ThemedIconButton(this))
    , m_slider(new QSlider(Qt::Horizontal, this))
    , m_valueLabel(new QLabel(this))
    , m_deviceCombo(new QComboBox(this))
    , m_refreshButton(new ThemedIconButton(this))
    , m_deviceStateLabel(new QLabel(this))
    , m_autoFallbackCheck(new QCheckBox(this))
{
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setProperty("surfaceRole", QStringLiteral("elevated"));
    setAutoFillBackground(true);
    setFixedSize(380, 220);

    m_muteButton->setIconStem(QStringLiteral("volumn"));
    m_muteButton->setToolTip(QStringLiteral("静音"));
    m_muteButton->setFixedSize(36, 36);
    m_muteButton->setFlat(true);

    m_slider->setRange(0, 100);
    m_slider->setValue(20);
    m_slider->setSingleStep(1);
    m_slider->setPageStep(5);

    m_valueLabel->setFixedWidth(44);
    m_valueLabel->setAlignment(Qt::AlignCenter);
    m_valueLabel->setProperty("textRole", QStringLiteral("utility"));

    m_deviceCombo->setSizeAdjustPolicy(
        QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_deviceCombo->setMinimumContentsLength(24);
    m_deviceCombo->setFixedHeight(34);
    m_deviceCombo->setToolTip(QStringLiteral("音频输出设备"));

    m_refreshButton->setIconStem(QStringLiteral("rec"));
    m_refreshButton->setToolTip(QStringLiteral("刷新音频输出设备"));
    m_refreshButton->setFixedSize(34, 34);
    m_refreshButton->setFlat(true);

    m_deviceStateLabel->setProperty(
        "textRole",
        QStringLiteral("utility"));
    m_deviceStateLabel->setMinimumHeight(20);

    m_autoFallbackCheck->setText(
        QStringLiteral("设备断开时自动切换至默认输出"));
    m_autoFallbackCheck->setToolTip(
        QStringLiteral("关闭时，设备断开会暂停播放并等待选择"));

    auto* volumeLayout = new QHBoxLayout();
    volumeLayout->setContentsMargins(0, 0, 0, 0);
    volumeLayout->setSpacing(10);
    volumeLayout->addWidget(m_muteButton);
    volumeLayout->addWidget(m_slider, 1);
    volumeLayout->addWidget(m_valueLabel);

    auto* deviceLayout = new QHBoxLayout();
    deviceLayout->setContentsMargins(0, 0, 0, 0);
    deviceLayout->setSpacing(8);
    deviceLayout->addWidget(m_deviceCombo, 1);
    deviceLayout->addWidget(m_refreshButton);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(8);
    layout->addLayout(volumeLayout);
    layout->addLayout(deviceLayout);
    layout->addWidget(m_deviceStateLabel);
    layout->addWidget(m_autoFallbackCheck);
    auto* preferencesButton = new QPushButton(QStringLiteral("启动与播放偏好…"), this);
    preferencesButton->setObjectName(QStringLiteral("playbackPreferencesButton"));
    preferencesButton->setProperty("quietAction", true);
    layout->addWidget(preferencesButton, 0, Qt::AlignLeft);
    connect(preferencesButton, &QPushButton::clicked, this, [this] {
        hide();
        emit playbackPreferencesRequested();
    });

    connect(m_muteButton,
            &QPushButton::clicked,
            this,
            &VolumeTool::onSilenceBtnClicked);
    connect(m_slider, &QSlider::valueChanged, this, [this](int value) {
        updatePresentation();
        emit setMusicVolume(value);
    });
    connect(m_deviceCombo,
            qOverload<int>(&QComboBox::activated),
            this,
            [this](int index) {
        if (!m_audioOutputService || index < 0)
        {
            return;
        }
        const AudioOutputKey key =
            m_deviceCombo->itemData(index)
                .value<AudioOutputKey>();
        if (key.isValid())
        {
            m_audioOutputService->selectAudioOutput(key);
        }
    });
    connect(m_refreshButton,
            &QPushButton::clicked,
            this,
            [this]() {
        if (m_audioOutputService)
        {
            m_audioOutputService->refreshAudioOutputs();
        }
    });
    connect(m_autoFallbackCheck,
            &QCheckBox::toggled,
            this,
            [this](bool checked) {
        if (m_audioOutputService)
        {
            m_audioOutputService->setAutomaticFallback(checked);
        }
    });

    updatePresentation();
    onThemeChanged();
}

VolumeTool::~VolumeTool() = default;

void VolumeTool::renderPlaybackVolume(int volume, bool muted)
{
    const QSignalBlocker blocker(m_slider);
    m_slider->setValue(qBound(0, volume, 100));
    m_isMuted = muted;
    updatePresentation();
}

void VolumeTool::calcVolume()
{
    emit setMusicVolume(m_slider->value());
}

void VolumeTool::onSilenceBtnClicked()
{
    m_isMuted = !m_isMuted;
    updatePresentation();
    emit setMusicMuted(m_isMuted);
}

void VolumeTool::setAudioOutputService(
    IAudioOutputService* service)
{
    if (m_audioOutputService == service)
    {
        return;
    }
    if (m_audioOutputService)
    {
        disconnect(m_audioOutputConnection);
    }
    m_audioOutputService = service;
    if (!m_audioOutputService)
    {
        m_deviceCombo->clear();
        m_deviceCombo->setEnabled(false);
        m_refreshButton->setEnabled(false);
        m_autoFallbackCheck->setEnabled(false);
        m_deviceStateLabel->setText(
            QStringLiteral("音频输出服务不可用"));
        return;
    }

    m_audioOutputConnection =
        m_audioOutputService->observeAudioOutput(
            this,
            [this](const AudioOutputSnapshot& snapshot) {
        renderAudioOutputSnapshot(snapshot);
    });
    renderAudioOutputSnapshot(
        m_audioOutputService->audioOutputSnapshot());
}

void VolumeTool::onThemeChanged()
{
    QPalette popupPalette = palette();
    const QColor elevated = themeColor(
        QStringLiteral("color.elevatedBg"),
        popupPalette.color(QPalette::AlternateBase));
    const QColor text = themeColor(
        QStringLiteral("color.textPrimary"),
        popupPalette.color(QPalette::WindowText));
    popupPalette.setColor(QPalette::Window, elevated);
    popupPalette.setColor(QPalette::Button, elevated);
    popupPalette.setColor(QPalette::WindowText, text);
    popupPalette.setColor(QPalette::ButtonText, text);
    setPalette(popupPalette);
    m_muteButton->setPalette(popupPalette);
    m_slider->setPalette(popupPalette);
    m_valueLabel->setPalette(popupPalette);
    m_deviceCombo->setPalette(popupPalette);
    m_refreshButton->setPalette(popupPalette);
    m_deviceStateLabel->setPalette(popupPalette);
    m_autoFallbackCheck->setPalette(popupPalette);
}

void VolumeTool::showEvent(QShowEvent* event)
{
    ThemeAwareWidget::showEvent(event);
    if (m_audioOutputService)
    {
        m_audioOutputService->refreshAudioOutputs();
    }
}

void VolumeTool::updatePresentation()
{
    m_valueLabel->setText(QStringLiteral("%1%").arg(m_slider->value()));
    m_muteButton->setIconStem(
        m_isMuted
            ? QStringLiteral("silent")
            : QStringLiteral("volumn"));
    m_muteButton->setToolTip(
        m_isMuted ? QStringLiteral("取消静音") : QStringLiteral("静音"));
}

void VolumeTool::renderAudioOutputSnapshot(
    const AudioOutputSnapshot& snapshot)
{
    const QSignalBlocker comboBlocker(m_deviceCombo);
    const QSignalBlocker fallbackBlocker(m_autoFallbackCheck);
    m_deviceCombo->clear();

    const AudioOutputKey visibleSelection =
        snapshot.desired.isValid()
            ? snapshot.desired
            : snapshot.applied;
    int selectedIndex = -1;
    for (const AudioOutputDevice& device : snapshot.devices)
    {
        m_deviceCombo->addItem(device.displayName,
                               QVariant::fromValue(device.key));
        const int index = m_deviceCombo->count() - 1;
        m_deviceCombo->setItemData(
            index,
            QStringLiteral("%1%2%3")
                .arg(device.moduleDisplayName,
                     device.moduleDisplayName.isEmpty()
                         ? QString()
                         : QStringLiteral(" - "),
                     device.displayName),
            Qt::ToolTipRole);
        if (device.key == visibleSelection)
        {
            selectedIndex = index;
        }
    }
    if (selectedIndex >= 0)
    {
        m_deviceCombo->setCurrentIndex(selectedIndex);
    }

    const bool applying =
        snapshot.state == AudioOutputState::Applying;
    m_deviceCombo->setEnabled(!applying
                              && !snapshot.devices.isEmpty());
    m_refreshButton->setEnabled(!applying);
    m_autoFallbackCheck->setEnabled(true);
    m_autoFallbackCheck->setChecked(snapshot.autoFallback);
    m_deviceStateLabel->setText(stateText(snapshot));
}

QString VolumeTool::stateText(
    const AudioOutputSnapshot& snapshot) const
{
    if (!snapshot.errorText.isEmpty())
    {
        return snapshot.errorText;
    }
    switch (snapshot.state)
    {
    case AudioOutputState::Idle:
        return QStringLiteral("等待检测音频输出");
    case AudioOutputState::Refreshing:
        return QStringLiteral("正在刷新音频输出...");
    case AudioOutputState::Ready:
        return snapshot.catalogStale
                   ? QStringLiteral("设备列表可能已过期")
                   : QStringLiteral("音频输出已就绪");
    case AudioOutputState::Applying:
        return QStringLiteral("正在切换音频输出...");
    case AudioOutputState::Unavailable:
        return QStringLiteral("当前设备已断开，请重新选择");
    case AudioOutputState::NoDevice:
        return QStringLiteral("未检测到可用音频输出");
    case AudioOutputState::Failed:
        return QStringLiteral("音频输出操作失败");
    }
    return {};
}

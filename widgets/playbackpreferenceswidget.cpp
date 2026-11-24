#include "playbackpreferenceswidget.h"
#include <QCheckBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

PlaybackPreferencesWidget::PlaybackPreferencesWidget(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(16);
    m_rememberVolume = new QCheckBox(tr("记住上次退出时的音量"), this);
    m_rememberVolume->setObjectName("rememberPlaybackVolume");
    layout->addWidget(m_rememberVolume);
    auto* form = new QFormLayout;
    m_startupVolume = new QSpinBox(this);
    m_startupVolume->setObjectName("startupPlaybackVolume");
    m_startupVolume->setRange(0, 100);
    m_startupVolume->setMaximumWidth(160);
    m_startupVolume->setSuffix(tr(" %"));
    form->addRow(tr("固定启动音量"), m_startupVolume);
    layout->addLayout(form);
    m_restoreQueue = new QCheckBox(tr("记住上次的歌曲和播放队列"), this);
    m_restoreQueue->setObjectName("restorePlaybackQueue");
    m_restorePosition = new QCheckBox(tr("从上次退出的进度继续"), this);
    m_restorePosition->setObjectName("restorePlaybackPosition");
    m_autoPlay = new QCheckBox(tr("上次退出时正在播放，下次启动后自动续播"), this);
    m_autoPlay->setObjectName("autoResumePlayback");
    m_autoPlay->setToolTip(tr("默认关闭。关闭时恢复歌曲和进度，点击播放后再继续。"));
    for (auto* box : {m_rememberVolume, m_restoreQueue, m_restorePosition, m_autoPlay})
        connect(box, &QCheckBox::toggled, this, [this] {
            updateDependencies();
            if (!m_loading) emit edited();
        });
    connect(m_startupVolume, &QSpinBox::valueChanged, this, [this] { if (!m_loading) emit edited(); });
    layout->addWidget(m_restoreQueue);
    layout->addWidget(m_restorePosition);
    layout->addWidget(m_autoPlay);
    auto* hint = new QLabel(tr("启动偏好在下次启动时生效。关闭队列记忆并保存后，会清除已保存的歌曲与进度。"), this);
    hint->setWordWrap(true);
    hint->setProperty("textRole", "secondary");
    layout->addWidget(hint);
    setPreferences({});
}

void PlaybackPreferencesWidget::updateDependencies()
{
    m_startupVolume->setEnabled(!m_rememberVolume->isChecked());
    m_restorePosition->setEnabled(m_restoreQueue->isChecked());
    m_autoPlay->setEnabled(m_restoreQueue->isChecked());
}

void PlaybackPreferencesWidget::setPreferences(const PlaybackPreferences& p)
{
    m_loading = true;
    m_rememberVolume->setChecked(p.rememberVolume);
    m_startupVolume->setValue(p.startupVolume);
    m_restoreQueue->setChecked(p.restoreQueue);
    m_restorePosition->setChecked(p.restorePosition);
    m_autoPlay->setChecked(p.autoPlay);
    updateDependencies();
    m_loading = false;
}

PlaybackPreferences PlaybackPreferencesWidget::preferences() const
{
    return {m_rememberVolume->isChecked(), m_startupVolume->value(), m_restoreQueue->isChecked(),
            m_restorePosition->isChecked(), m_autoPlay->isChecked()};
}

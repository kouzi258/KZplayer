#include "playbackpreferencesdialog.h"
#include "playbackpreferenceswidget.h"
#include "pagetransitioncontroller.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

PlaybackPreferencesDialog::PlaybackPreferencesDialog(const PlaybackPreferences& preferences,
                                                     bool writable, QWidget* parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("playbackPreferencesDialog"));
    setWindowTitle(QStringLiteral("启动与播放偏好"));
    resize(480, 390);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(14);
    auto* title = new QLabel(QStringLiteral("让音乐接着上次的节奏"), this);
    title->setProperty("textRole", QStringLiteral("title"));
    layout->addWidget(title);
    auto* note = new QLabel(writable
        ? QStringLiteral("偏好会自动保存在此设备。以下选项在下次启动时生效。")
        : QStringLiteral("当前无法保存偏好，请检查数据目录或只读恢复状态。"), this);
    note->setWordWrap(true);
    note->setProperty("textRole", QStringLiteral("secondary"));
    layout->addWidget(note);

    m_editor = new PlaybackPreferencesWidget(this);
    m_editor->setPreferences(preferences);
    m_editor->setEnabled(writable);
    layout->addWidget(m_editor);
    layout->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("保存偏好"));
    buttons->button(QDialogButtonBox::Save)->setProperty("primary", true);
    buttons->button(QDialogButtonBox::Save)->setEnabled(writable);
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("返回"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    PageTransitionController::watch(this);
}

PlaybackPreferences PlaybackPreferencesDialog::preferences() const
{
    return m_editor->preferences();
}

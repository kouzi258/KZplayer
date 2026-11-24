import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SheetDialog {
    id: root
    required property var player
    title: "播放偏好"
    errorText: player.state.error
    onOpened: {
        const prefs = player.state.preferences
        remember.checked = prefs.rememberVolume
        startup.value = prefs.startupVolume
        queueRestore.checked = prefs.restoreQueue
        positionRestore.checked = prefs.restorePosition
        quality.currentIndex = prefs.quality === "original" ? 2 : prefs.quality === "data-saver" ? 1 : 0
    }
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 12
        Label { text: "音质"; font.weight: Font.Medium }
        ComboBox {
            id: quality
            model: ["自动 · 流畅优先", "省流量", "原始音质"]
            Layout.fillWidth: true
            implicitHeight: 48
            Accessible.name: "播放音质"
        }
        Label {
            text: "音质选择在下次加载新音频时生效。网络不稳时，建议使用自动或省流量。"
            color: root.colors.textSecondary
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Switch { id: remember; text: "记住上次音量"; Layout.fillWidth: true }
        Label { text: "开始音量 · " + Math.round(startup.value) + "%" }
        Slider {
            id: startup
            from: 0; to: 100; stepSize: 1
            enabled: !remember.checked
            Layout.fillWidth: true
            implicitHeight: 48
            Accessible.name: "开始音量"
        }
        Switch { id: queueRestore; text: "恢复上次播放队列"; Layout.fillWidth: true }
        Switch { id: positionRestore; text: "恢复上次播放位置"; enabled: queueRestore.checked; Layout.fillWidth: true }
        Label {
            text: "恢复后保持暂停，由你决定何时继续。"
            color: root.colors.textSecondary
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        ActionButton {
            colors: root.colors; text: "保存"; primary: true; Layout.fillWidth: true
            enabled: root.player.state.ready
            onClicked: {
                root.player.savePreferences({rememberVolume: remember.checked, startupVolume: Math.round(startup.value),
                    restoreQueue: queueRestore.checked, restorePosition: positionRestore.checked,
                    quality: quality.currentIndex === 2 ? "original" : quality.currentIndex === 1 ? "data-saver" : "auto"})
                root.close()
            }
        }
        ActionButton { colors: root.colors; text: "取消"; Layout.fillWidth: true; onClicked: root.close() }
    }
}

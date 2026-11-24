pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SheetDialog {
    id: root
    required property var player
    title: "此刻在听"
    errorText: player.state.error
    function timeText(milliseconds) {
        const seconds = Math.max(0, Math.floor(milliseconds / 1000))
        return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0")
    }
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 14
        Label {
            text: root.player.state.current.title || "还没有播放音乐"
            textFormat: Text.PlainText
            font.pixelSize: 26
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Label {
            text: root.player.state.current.artist || "从曲库选择一首喜欢的歌"
            textFormat: Text.PlainText
            color: root.colors.textSecondary
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Label {
            visible: root.player.state.buffering || root.player.state.emergency
            text: root.player.state.buffering ? "正在准备音频…" : "当前使用更低码率，优先保持流畅"
            color: root.colors.accent
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Slider {
            id: progress
            from: 0; to: Math.max(1, root.player.state.duration)
            Layout.fillWidth: true
            implicitHeight: 48
            enabled: root.player.state.ready && root.player.state.duration > 0
            Binding { target: progress; property: "value"; value: root.player.state.position; when: !progress.pressed }
            onPressedChanged: { if (!pressed && enabled) root.player.seek(Math.round(value)) }
            Accessible.name: "播放进度"
        }
        RowLayout {
            Label { text: root.timeText(progress.value); color: root.colors.textSecondary; Layout.fillWidth: true }
            Label { text: root.timeText(root.player.state.duration); color: root.colors.textSecondary }
        }
        RowLayout {
            ActionButton { colors: root.colors; text: "上一首"; enabled: queue.count > 1; Layout.fillWidth: true; onClicked: root.player.previous() }
            ActionButton {
                colors: root.colors; primary: true; Layout.fillWidth: true
                text: root.player.state.error ? "重试" : root.player.state.wantsPlay && !root.player.state.ended ? "暂停" : "播放"
                enabled: root.player.state.ready && queue.count > 0
                onClicked: root.player.toggle()
            }
            ActionButton { colors: root.colors; text: "下一首"; enabled: queue.count > 1; Layout.fillWidth: true; onClicked: root.player.next() }
        }
        RowLayout {
            Label { text: "音量" }
            Slider {
                id: volume
                from: 0; to: 100; stepSize: 1; implicitHeight: 48
                enabled: root.player.state.ready
                Layout.fillWidth: true
                Binding { target: volume; property: "value"; value: root.player.state.volume; when: !volume.pressed }
                onPressedChanged: { if (!pressed && enabled) root.player.setVolume(Math.round(value)) }
                Accessible.name: "播放器音量"
            }
            Label { text: Math.round(volume.value) + "%"; Layout.preferredWidth: 44 }
        }
        RowLayout {
            ActionButton {
                colors: root.colors; Layout.fillWidth: true
                text: root.player.state.mode === "shuffle" ? "随机播放" : root.player.state.mode === "repeat" ? "单曲循环" : "列表循环"
                enabled: root.player.state.ready
                onClicked: root.player.setMode(root.player.state.mode === "sequence" ? "repeat" : root.player.state.mode === "repeat" ? "shuffle" : "sequence")
            }
            ActionButton { colors: root.colors; text: "播放偏好"; Layout.fillWidth: true; onClicked: preferences.open() }
        }
        RowLayout {
            Label { text: "播放队列 · " + queue.count; font.weight: Font.Medium; Layout.fillWidth: true }
            ActionButton { colors: root.colors; text: "清空…"; enabled: queue.count > 0; onClicked: confirmClear.open() }
        }
        ListView {
            id: queue
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(240, Math.max(72, count * 72))
            model: root.player.queue
            reuseItems: true
            clip: true
            ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                id: row
                required property var entry
                required property int index
                width: queue.width
                implicitHeight: 72
                onClicked: root.player.select(index, entry.id)
                background: Rectangle { radius: 10; color: row.index === root.player.state.index ? root.colors.elevated : root.colors.panel }
                contentItem: RowLayout {
                    Label {
                        text: row.entry.title
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    ActionButton {
                        colors: root.colors; text: "移除"; leftPadding: 10; rightPadding: 10
                        Accessible.name: "从队列移除 " + row.entry.title
                        onClicked: root.player.remove(row.index, row.entry.id)
                    }
                }
            }
        }
        ActionButton { colors: root.colors; text: "收起播放器"; Layout.fillWidth: true; onClicked: root.close() }
    }
    PlaybackSettings { id: preferences; colors: root.colors; player: root.player; reduceMotion: root.reduceMotion }
    SheetDialog {
        id: confirmClear
        colors: root.colors
        reduceMotion: root.reduceMotion
        title: "清空播放队列？"
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 12
            Label { text: "当前播放会停止，收藏和歌单会保留。"; wrapMode: Text.Wrap; Layout.fillWidth: true }
            ActionButton { colors: root.colors; text: "清空队列"; Layout.fillWidth: true; onClicked: { root.player.clear(); confirmClear.close() } }
            ActionButton { colors: root.colors; text: "继续听"; primary: true; Layout.fillWidth: true; onClicked: confirmClear.close() }
        }
    }
    Connections {
        target: root.player
        function onScopeChanged() { preferences.close(); confirmClear.close(); root.close() }
    }
}

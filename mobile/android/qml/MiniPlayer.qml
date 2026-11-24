import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    required property var player
    required property var colors
    signal expand()
    implicitHeight: 76
    color: colors.panel
    Rectangle { height: 1; width: parent.width; color: root.colors.divider }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 10
        ItemDelegate {
            id: open
            Layout.fillWidth: true
            Layout.fillHeight: true
            padding: 0
            Accessible.name: "打开正在播放"
            onClicked: root.expand()
            contentItem: ColumnLayout {
                spacing: 4
                Label {
                    text: root.player.state.current.title || "播放服务"
                    textFormat: Text.PlainText
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Label {
                    text: root.player.state.error || (root.player.state.buffering ? "正在缓冲…" : root.player.state.current.artist || "点击查看播放队列")
                    textFormat: Text.PlainText
                    font.pixelSize: 12
                    color: root.player.state.error ? root.colors.dangerText : root.colors.textSecondary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }
        ActionButton {
            colors: root.colors
            primary: true
            text: root.player.state.error ? "重试" : root.player.state.wantsPlay && !root.player.state.ended ? "暂停" : "播放"
            enabled: root.player.state.ready && !!root.player.state.current.id
            onClicked: root.player.toggle()
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        height: 2
        width: root.player.state.duration > 0 ? parent.width * Math.min(1, root.player.state.position / root.player.state.duration) : 0
        color: root.colors.accent
    }
}

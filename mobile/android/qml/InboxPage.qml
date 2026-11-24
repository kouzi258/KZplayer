pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    required property var library
    required property var colors
    property bool reduceMotion: false
    property string selectedId: ""
    property var selected: ({})
    Connections {
        target: root.library
        function onScopeChanged() {
            reader.close(); confirmDelete.close()
            root.selectedId = ""
            root.selected = ({})
        }
        function onChanged() {
            if (root.selectedId.length === 0) return
            root.selected = root.library.messageDetails(root.selectedId)
            if (!root.selected.id) { reader.close(); confirmDelete.close(); root.selectedId = "" }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 14
        RowLayout {
            Label { text: "给你的消息"; font.pixelSize: 28; font.weight: Font.DemiBold; Layout.fillWidth: true }
            ActionButton {
                colors: root.colors
                text: "刷新"
                enabled: root.library.state.signedIn && !root.library.state.busy
                onClicked: root.library.synchronize()
            }
        }
        RowLayout {
            ActionButton {
                colors: root.colors; text: "收件箱"; primary: !root.library.archived; Layout.fillWidth: true
                onClicked: root.library.archived = false
            }
            ActionButton {
                colors: root.colors; text: "已归档"; primary: root.library.archived; Layout.fillWidth: true
                onClicked: root.library.archived = true
            }
        }
        ActionButton {
            colors: root.colors
            text: "全部标为已读 · " + root.library.state.unread
            enabled: root.library.state.canEdit && root.library.state.unread > 0
            visible: !root.library.archived
            Layout.fillWidth: true
            onClicked: root.library.markAllRead()
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: messages
                anchors.fill: parent
                clip: true
                reuseItems: true
                model: root.library.inbox
                spacing: 10
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    id: row
                    required property var entry
                    width: messages.width
                    implicitHeight: 124
                    padding: 16
                    Accessible.name: (entry.read ? "已读，" : "未读，") + entry.title
                    onClicked: {
                        root.selectedId = entry.id
                        root.selected = root.library.messageDetails(entry.id)
                        if (!root.selected.id) return
                        reader.open()
                        if (!root.selected.read) root.library.markRead(root.selectedId)
                    }
                    background: Rectangle {
                        radius: 14
                        color: row.down ? root.colors.elevated : root.colors.panel
                        border.color: row.visualFocus || !row.entry.read ? root.colors.accent : root.colors.border
                    }
                    contentItem: ColumnLayout {
                        spacing: 8
                        Label {
                            text: (row.entry.read ? "" : "●  ") + row.entry.title
                            textFormat: Text.PlainText
                            font.pixelSize: 17
                            font.weight: row.entry.read ? Font.Normal : Font.DemiBold
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            text: row.entry.preview
                            textFormat: Text.PlainText
                            color: root.colors.textSecondary
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            text: (row.entry.sender || "系统消息") + " · " + row.entry.receivedAt
                            textFormat: Text.PlainText
                            color: root.colors.textSecondary
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }
            }
            EmptyState {
                anchors.centerIn: parent
                width: Math.min(parent.width, 360)
                colors: root.colors
                visible: messages.count === 0
                title: root.library.state.signedIn ? "这里安安静静的" : "登录后查看消息"
                explanation: root.library.state.signedIn ? (root.library.archived ? "归档的消息会保留在这里。" : "有新消息时，会在这里提醒你。") : "站内信跟随账户同步。"
            }
        }
    }
    SheetDialog {
        id: reader
        colors: root.colors
        reduceMotion: root.reduceMotion
        title: root.selected.title || "消息"
        errorText: root.library.state.error
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 12
            Label {
                text: root.selected.sender || "系统消息"
                textFormat: Text.PlainText
                color: root.colors.textSecondary
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(280, root.height * 0.35)
                clip: true
                contentWidth: availableWidth
                TextArea {
                    text: root.selected.body || ""
                    textFormat: TextEdit.PlainText
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    color: root.colors.textPrimary
                    background: null
                    padding: 0
                    Accessible.name: "消息正文"
                }
            }
            ActionButton {
                colors: root.colors; text: root.selected.archived ? "恢复到收件箱" : "归档消息"; Layout.fillWidth: true
                onClicked: {
                    const ok = root.selected.archived ? root.library.restoreMessage(root.selectedId) : root.library.archiveMessage(root.selectedId)
                    if (ok) reader.close()
                }
            }
            ActionButton {
                colors: root.colors; text: "删除消息…"; Layout.fillWidth: true
                onClicked: { reader.close(); confirmDelete.open() }
            }
            ActionButton { colors: root.colors; text: "关闭"; Layout.fillWidth: true; onClicked: reader.close() }
        }
    }
    SheetDialog {
        id: confirmDelete
        colors: root.colors
        reduceMotion: root.reduceMotion
        title: "删除这条消息？"
        errorText: root.library.state.error
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 12
            Label { text: "删除会同步到账户，之后无法从归档中恢复。"; wrapMode: Text.Wrap; Layout.fillWidth: true }
            ActionButton {
                colors: root.colors; text: "确认删除"; Layout.fillWidth: true
                onClicked: { if (root.library.deleteMessage(root.selectedId)) confirmDelete.close() }
            }
            ActionButton { colors: root.colors; text: "保留消息"; primary: true; Layout.fillWidth: true; onClicked: confirmDelete.close() }
        }
    }
}

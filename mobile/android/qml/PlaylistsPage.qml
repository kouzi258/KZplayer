pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    required property var library
    required property var colors
    property bool reduceMotion: false
    property var selected: ({})
    property bool renaming: false
    signal openPlaylist(string playlistId)
    Connections {
        target: root.library
        function onScopeChanged() {
            edit.close(); actions.close(); confirmDelete.close()
            root.selected = ({})
            nameField.clear(); descriptionField.clear()
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 16
        RowLayout {
            Label { text: "收藏成章"; font.pixelSize: 28; font.weight: Font.DemiBold; Layout.fillWidth: true }
            ActionButton {
                colors: root.colors
                text: "新建"
                primary: true
                enabled: root.library.state.canEdit
                onClicked: { root.renaming = false; nameField.clear(); descriptionField.clear(); edit.open() }
            }
        }
        Label {
            text: "为不同的心情，留一张歌单。"
            color: root.colors.textSecondary
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: list
                anchors.fill: parent
                model: root.library.playlists
                clip: true
                reuseItems: true
                spacing: 10
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    id: row
                    required property var entry
                    width: list.width
                    implicitHeight: 94
                    padding: 16
                    Accessible.name: entry.name + "，歌单操作"
                    onClicked: { root.selected = entry; actions.open() }
                    background: Rectangle { radius: 14; color: row.down ? root.colors.elevated : root.colors.panel; border.color: row.visualFocus ? root.colors.accent : root.colors.border }
                    contentItem: ColumnLayout {
                        spacing: 8
                        Label {
                            text: row.entry.name
                            textFormat: Text.PlainText
                            font.pixelSize: 18
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            text: row.entry.description || "打开歌单，留住喜欢的音乐"
                            textFormat: Text.PlainText
                            color: root.colors.textSecondary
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
                visible: list.count === 0
                title: root.library.state.signedIn ? "第一张歌单，属于你" : "登录后，歌单随你而来"
                explanation: root.library.state.signedIn ? "点右上角新建，再从曲库加入音乐。" : "在「我的」中连接服务器并登录账户。"
            }
        }
    }
    SheetDialog {
        id: actions
        colors: root.colors
        reduceMotion: root.reduceMotion
        title: root.selected.name || "歌单"
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10
            ActionButton {
                colors: root.colors; text: "查看歌曲"; primary: true; Layout.fillWidth: true
                onClicked: { actions.close(); root.openPlaylist(root.selected.id) }
            }
            ActionButton {
                colors: root.colors; text: "重命名"; Layout.fillWidth: true
                onClicked: { actions.close(); root.renaming = true; nameField.text = root.selected.name; edit.open() }
            }
            ActionButton {
                colors: root.colors; text: "删除歌单…"; Layout.fillWidth: true
                onClicked: { actions.close(); confirmDelete.open() }
            }
            ActionButton { colors: root.colors; text: "关闭"; Layout.fillWidth: true; onClicked: actions.close() }
        }
    }
    SheetDialog {
        id: edit
        colors: root.colors
        reduceMotion: root.reduceMotion
        title: root.renaming ? "给歌单换个名字" : "新建歌单"
        errorText: root.library.state.error
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 12
            InputField {
                id: nameField
                colors: root.colors
                placeholderText: "歌单名称"
                maximumLength: 128
                Layout.fillWidth: true
                Accessible.name: "歌单名称"
            }
            InputField {
                id: descriptionField
                colors: root.colors
                visible: !root.renaming
                placeholderText: "一句话描述（可选）"
                maximumLength: 2000
                Layout.fillWidth: true
                Accessible.name: "歌单描述"
            }
            ActionButton {
                colors: root.colors
                text: "保存"
                primary: true
                enabled: nameField.text.trim().length > 0 && root.library.state.canEdit
                Layout.fillWidth: true
                onClicked: {
                    const ok = root.renaming ? root.library.renamePlaylist(root.selected.id, nameField.text)
                        : root.library.createPlaylist(nameField.text, descriptionField.text)
                    if (ok) edit.close()
                }
            }
            ActionButton { colors: root.colors; text: "取消"; Layout.fillWidth: true; onClicked: edit.close() }
        }
    }
    SheetDialog {
        id: confirmDelete
        colors: root.colors
        reduceMotion: root.reduceMotion
        title: "删除这张歌单？"
        errorText: root.library.state.error
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 12
            Label { text: "歌单及其歌曲列表会从账户中删除，音乐文件会保留。"; wrapMode: Text.Wrap; Layout.fillWidth: true }
            ActionButton {
                colors: root.colors; text: "删除歌单"; Layout.fillWidth: true
                onClicked: { if (root.library.deletePlaylist(root.selected.id)) confirmDelete.close() }
            }
            ActionButton { colors: root.colors; text: "保留歌单"; primary: true; Layout.fillWidth: true; onClicked: confirmDelete.close() }
        }
    }
}

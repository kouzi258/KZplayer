pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    required property var library
    required property var session
    required property var colors
    property bool reduceMotion: false
    property var selectedTrack: ({})
    signal managePlaylists()
    signal openPlayer()
    function goBack() {
        if (library.playlistId.length > 0) { library.playlistId = ""; return true }
        return false
    }
    Connections {
        target: root.library
        function onScopeChanged() {
            searchDelay.stop()
            trackActions.close()
            choosePlaylist.close()
            root.selectedTrack = ({})
        }
        function onFiltersChanged() { search.text = root.library.query }
    }
    Timer {
        id: searchDelay
        interval: 180
        onTriggered: root.library.query = search.text
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.height < 450 ? 12 : 20
        spacing: root.height < 450 ? 8 : 14
        Item {
            id: heading
            readonly property bool scenic: root.height >= 530 && width >= 270
            Layout.fillWidth: true
            Layout.preferredHeight: scenic ? 118 : 48
            Image {
                anchors.fill: parent
                visible: heading.scenic
                source: !visible ? "" : root.session.dark ? "qrc:/scenes/lake-nocturne.png" : "qrc:/scenes/lake-sunset.png"
                fillMode: Image.PreserveAspectCrop
                horizontalAlignment: Image.AlignRight
                clip: true
                asynchronous: true
                sourceSize.width: Math.ceil(width * Screen.devicePixelRatio * 1.5)
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: root.colors.window }
                        GradientStop { position: 0.28; color: Qt.alpha(root.colors.window, 0.93) }
                        GradientStop { position: 0.64; color: Qt.alpha(root.colors.window, 0) }
                    }
                }
            }
            PageHeading {
                text: root.library.playlistId.length > 0 ? root.library.state.playlistName : "你的音乐"
                elide: Text.ElideRight
                width: heading.scenic ? parent.width * 0.48 : parent.width - refresh.width - 8
                y: heading.scenic ? 12 : (parent.height - height) / 2
                color: root.colors.textPrimary
            }
            ActionButton {
                id: refresh
                x: heading.scenic ? 0 : parent.width - width
                y: heading.scenic ? parent.height - height - 8 : 0
                colors: root.colors
                text: root.library.playlistId.length > 0 ? "返回曲库" : "刷新"
                enabled: !root.library.state.busy
                onClicked: {
                    if (!root.goBack()) root.library.synchronize()
                }
            }
        }
        InputField {
            id: search
            colors: root.colors
            Layout.fillWidth: true
            placeholderText: "搜索歌曲、歌手或专辑"
            text: root.library.query
            maximumLength: 256
            onTextEdited: searchDelay.restart()
            onAccepted: { searchDelay.stop(); root.library.query = text }
            Accessible.name: "搜索当前曲库"
        }
        RowLayout {
            visible: root.library.playlistId.length === 0
            ActionButton {
                colors: root.colors
                text: "全部音乐"
                primary: !root.library.favoritesOnly
                Layout.fillWidth: true
                onClicked: root.library.favoritesOnly = false
            }
            ActionButton {
                colors: root.colors
                text: "我的收藏"
                primary: root.library.favoritesOnly
                enabled: root.library.state.signedIn
                Layout.fillWidth: true
                onClicked: root.library.favoritesOnly = true
            }
        }
        Label {
            text: root.library.state.status
            textFormat: Text.PlainText
            color: root.colors.textSecondary
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        ActionButton {
            colors: root.colors
            text: "播放当前列表"
            visible: root.session.player.supported && tracks.count > 0
            enabled: root.library.state.online && tracks.count > 0 && !root.session.account.busy
            Layout.fillWidth: true
            onClicked: { root.session.playVisible(); root.openPlayer() }
        }
        ProgressBar {
            visible: root.library.state.busy
            indeterminate: true
            Layout.fillWidth: true
            implicitHeight: 3
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: tracks
                anchors.fill: parent
                clip: true
                reuseItems: true
                spacing: 6
                model: root.library.tracks
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    id: trackRow
                    required property var entry
                    required property int index
                    width: tracks.width
                    implicitHeight: 82
                    padding: 12
                    Accessible.name: entry.title + "，" + entry.artist + (entry.favorite ? "，已收藏" : "")
                    onClicked: { root.selectedTrack = entry; trackActions.open() }
                    background: Rectangle {
                        color: trackRow.down ? root.colors.elevated : root.colors.panel
                        radius: 12
                        border.width: trackRow.visualFocus ? 2 : 0
                        border.color: root.colors.accent
                    }
                    contentItem: RowLayout {
                        spacing: 12
                        Label {
                            text: String(trackRow.index + 1).padStart(2, "0")
                            color: root.colors.textSecondary
                            font.pixelSize: 12
                            Layout.preferredWidth: 26
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 5
                            Label {
                                text: trackRow.entry.title || "未命名歌曲"
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.pixelSize: 16
                                font.weight: Font.Medium
                                Layout.fillWidth: true
                            }
                            Label {
                                text: (trackRow.entry.artist || "未知歌手") + " · "
                                    + (trackRow.entry.available ? trackRow.entry.duration : "暂不可用")
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: root.colors.textSecondary
                                font.pixelSize: 13
                                Layout.fillWidth: true
                            }
                        }
                        Label { text: trackRow.entry.favorite ? "♥" : "···"; color: root.colors.accent }
                    }
                }
            }
            EmptyState {
                anchors.centerIn: parent
                width: Math.min(parent.width, 360)
                colors: root.colors
                visible: tracks.count === 0 && !root.library.state.busy
                title: root.library.query.length > 0 ? "没有找到这首音乐" : "让音乐慢慢填满这里"
                explanation: !root.library.state.ready ? "先在「我的」中绑定音乐服务器。"
                    : root.library.query.length > 0 ? "换一个歌名、歌手或专辑试试。"
                    : root.library.playlistId.length > 0 ? "从曲库打开歌曲操作，即可加入这张歌单。"
                    : root.library.favoritesOnly ? "在歌曲操作中点一下收藏。" : "点击刷新，从服务器获取曲库。"
            }
        }
    }
    SheetDialog {
        id: trackActions
        colors: root.colors
        reduceMotion: root.reduceMotion
        title: root.selectedTrack.title || "歌曲"
        errorText: root.library.state.error
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10
            Label {
                text: (root.selectedTrack.artist || "未知歌手") + " · " + (root.selectedTrack.album || "未知专辑")
                textFormat: Text.PlainText
                color: root.colors.textSecondary
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Label {
                visible: !root.library.state.canEdit
                text: "登录后可收藏和管理歌单。"
                color: root.colors.textSecondary
                Layout.fillWidth: true
            }
            ActionButton {
                colors: root.colors
                text: "现在播放"
                primary: true
                visible: root.session.player.supported
                enabled: !!root.selectedTrack.available && !root.session.account.busy
                Layout.fillWidth: true
                onClicked: { root.session.playTrack(root.selectedTrack.id, false); trackActions.close(); root.openPlayer() }
            }
            ActionButton {
                colors: root.colors
                text: "加入播放队列"
                visible: root.session.player.supported
                enabled: !!root.selectedTrack.available && !root.session.account.busy
                Layout.fillWidth: true
                onClicked: { root.session.playTrack(root.selectedTrack.id, true); trackActions.close() }
            }
            ActionButton {
                colors: root.colors
                text: root.selectedTrack.favorite ? "取消收藏" : "收藏这首歌"
                enabled: root.library.state.canEdit && !!root.selectedTrack.known
                Layout.fillWidth: true
                onClicked: {
                    if (root.library.setFavorite(root.selectedTrack.id, !root.selectedTrack.favorite)) trackActions.close()
                }
            }
            ActionButton {
                colors: root.colors
                text: "加入歌单"
                enabled: root.library.state.canEdit && !!root.selectedTrack.known
                Layout.fillWidth: true
                onClicked: { trackActions.close(); choosePlaylist.open() }
            }
            ActionButton {
                colors: root.colors
                text: "从这张歌单移除"
                visible: root.library.playlistId.length > 0
                enabled: root.library.state.canEdit
                Layout.fillWidth: true
                onClicked: {
                    if (root.library.removeFromPlaylist(root.library.playlistId, root.selectedTrack.id)) trackActions.close()
                }
            }
            ActionButton { colors: root.colors; text: "关闭"; Layout.fillWidth: true; onClicked: trackActions.close() }
        }
    }
    SheetDialog {
        id: choosePlaylist
        colors: root.colors
        reduceMotion: root.reduceMotion
        title: "加入歌单"
        errorText: root.library.state.error
        ColumnLayout {
            Layout.fillWidth: true
            ListView {
                id: choices
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(280, root.height * 0.4)
                clip: true
                model: root.library.playlists
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    id: choice
                    required property var entry
                    width: choices.width
                    implicitHeight: 52
                    contentItem: Label { text: choice.entry.name; textFormat: Text.PlainText; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter }
                    onClicked: { if (root.library.addToPlaylist(entry.id, root.selectedTrack.id)) choosePlaylist.close() }
                }
            }
            Label {
                visible: choices.count === 0
                text: "还没有歌单，先创建一张。"
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            ActionButton {
                colors: root.colors
                text: "管理歌单"
                Layout.fillWidth: true
                onClicked: { choosePlaylist.close(); root.managePlaylists() }
            }
            ActionButton { colors: root.colors; text: "取消"; Layout.fillWidth: true; onClicked: choosePlaylist.close() }
        }
    }
}

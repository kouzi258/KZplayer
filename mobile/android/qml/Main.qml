import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    required property var session
    readonly property var colors: session.colors
    readonly property var library: session.library
    readonly property var player: session.player
    width: 420
    height: 840
    minimumWidth: 320
    minimumHeight: 400
    visible: true
    title: "QtMusic"
    color: colors.window
    font.pixelSize: 15
    palette.window: colors.window
    palette.base: colors.panel
    palette.button: colors.panel
    palette.text: colors.textPrimary
    palette.windowText: colors.textPrimary
    palette.buttonText: colors.textPrimary
    palette.highlight: colors.accent
    palette.highlightedText: colors.onAccent
    onClosing: close => {
        if (playerSheet.opened) {
            playerSheet.close()
            close.accepted = false
        } else if (navigation.currentIndex === 0 && libraryPage.goBack()) {
            close.accepted = false
        } else if (navigation.currentIndex === 3 && settingsPage.goBack()) {
            close.accepted = false
        } else if (navigation.currentIndex !== 0) {
            navigation.currentIndex = 0
            close.accepted = false
        } else if (window.player.supported) {
            window.player.background()
            close.accepted = false
        }
    }

    header: ToolBar {
        leftPadding: 20
        rightPadding: 20
        topPadding: 16
        bottomPadding: 8
        background: Rectangle { color: window.colors.window }
        contentItem: RowLayout {
            spacing: 8
            Rectangle {
                implicitWidth: 26; implicitHeight: 26; radius: 13
                color: window.colors.textPrimary
                Rectangle {
                    anchors.centerIn: parent
                    width: 18; height: 18; radius: 9
                    color: "transparent"
                    border.color: window.colors.textSecondary
                    Rectangle {
                        anchors.centerIn: parent
                        width: 9; height: 9; radius: 5
                        color: window.colors.accent
                    }
                }
            }
            Label {
                text: "QtMusic"
                font.family: Qt.platform.os === "windows" ? "Georgia" : "serif"
                font.pixelSize: 22
                Layout.fillWidth: true
            }
            Label {
                text: window.library.state.pending > 0 ? window.library.state.pending + " 项待同步"
                    : window.session.account.signedIn ? window.session.account.name : ""
                textFormat: Text.PlainText
                color: window.colors.textSecondary
                elide: Text.ElideRight
                Layout.maximumWidth: window.width * 0.5
            }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Label {
            visible: text.length > 0
            text: window.session.message
            textFormat: Text.PlainText
            color: window.colors.dangerText
            wrapMode: Text.Wrap
            padding: 16
            Layout.fillWidth: true
            Accessible.role: Accessible.AlertMessage
        }
        Label {
            visible: navigation.currentIndex < 3 && text.length > 0
            text: window.library.state.error
            textFormat: Text.PlainText
            color: window.colors.dangerText
            wrapMode: Text.Wrap
            padding: 16
            Layout.fillWidth: true
            Accessible.role: Accessible.AlertMessage
        }
        StackLayout {
            id: pages
            currentIndex: navigation.currentIndex
            Layout.fillWidth: true
            Layout.fillHeight: true
            onCurrentIndexChanged: {
                if (!window.session.reduceMotion) pageTransition.restart()
            }
            LibraryPage {
                id: libraryPage
                session: window.session
                library: window.library; colors: window.colors; reduceMotion: window.session.reduceMotion
                onManagePlaylists: navigation.currentIndex = 1
                onOpenPlayer: playerSheet.open()
            }
            PlaylistsPage {
                library: window.library; colors: window.colors; reduceMotion: window.session.reduceMotion
                onOpenPlaylist: playlistId => {
                    window.library.playlistId = playlistId
                    navigation.currentIndex = 0
                }
            }
            InboxPage { library: window.library; colors: window.colors; reduceMotion: window.session.reduceMotion }
            SettingsPage { id: settingsPage; session: window.session; colors: window.colors }
        }
    }
    NumberAnimation {
        id: pageTransition
        target: pages
        property: "opacity"
        from: 0.75
        to: 1
        duration: 140
        easing.type: Easing.OutCubic
    }
    component NavigationTab: TabButton {
        id: tab
        required property var colors
        implicitHeight: 52
        contentItem: Label {
            text: tab.text
            color: tab.checked ? tab.colors.accent : tab.colors.textSecondary
            font.pixelSize: 14
            font.weight: tab.checked ? Font.DemiBold : Font.Normal
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 8
            color: tab.down ? tab.colors.elevated : tab.colors.panel
            border.width: tab.activeFocus ? 1 : 0
            border.color: tab.colors.accent
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 3
                width: 20; height: 3; radius: 1.5
                visible: tab.checked
                color: tab.colors.accent
            }
        }
    }
    PlayerSheet { id: playerSheet; colors: window.colors; player: window.player; reduceMotion: window.session.reduceMotion }
    footer: ColumnLayout {
        spacing: 0
        MiniPlayer {
            player: window.player
            colors: window.colors
            Layout.fillWidth: true
            visible: window.player.supported && (!!window.player.state.current.id || window.player.state.error.length > 0)
            onExpand: playerSheet.open()
        }
        TabBar {
            id: navigation
            objectName: "mobileNavigation"
            Layout.fillWidth: true
            padding: 8
            spacing: 8
            background: Rectangle {
                color: window.colors.panel
                Rectangle { width: parent.width; height: 1; color: window.colors.divider }
            }
            NavigationTab { text: "曲库"; colors: window.colors }
            NavigationTab { text: "歌单"; colors: window.colors }
            NavigationTab { text: "消息" + (window.library.state.unread > 0 ? " · " + Math.min(window.library.state.unread, 99) : ""); colors: window.colors }
            NavigationTab { text: "我的"; colors: window.colors }
        }
    }
}

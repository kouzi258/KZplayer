import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var session
    required property var colors
    spacing: 0
    function goBack() {
        if (sections.currentIndex !== 0) { sections.currentIndex = 0; return true }
        return false
    }
    TabBar {
        id: sections
        Layout.fillWidth: true
        Layout.leftMargin: 20
        Layout.rightMargin: 20
        TabButton { text: "账户"; implicitHeight: 48 }
        TabButton { text: "服务器"; implicitHeight: 48 }
        TabButton { text: "外观"; implicitHeight: 48 }
    }
    StackLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        currentIndex: sections.currentIndex
        AccountPage { session: root.session; colors: root.colors }
        ServerPage { session: root.session; colors: root.colors }
        ScrollView {
            id: appearance
            contentWidth: availableWidth
            padding: 24
            ColumnLayout {
                width: appearance.availableWidth
                spacing: 18
                Label { text: "让界面合你心意"; font.pixelSize: 24; wrapMode: Text.Wrap; Layout.fillWidth: true }
                Switch {
                    text: "深色主题"
                    checked: root.session.dark
                    onToggled: root.session.dark = checked
                    Layout.fillWidth: true
                }
                Switch {
                    text: "减少动态效果"
                    checked: root.session.reduceMotion
                    onToggled: root.session.reduceMotion = checked
                    Layout.fillWidth: true
                }
                Label {
                    text: "外观偏好会保存在这台设备上。"
                    color: root.colors.textSecondary
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }
    }
}

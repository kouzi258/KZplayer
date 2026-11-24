import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    required property string message
    width: 420
    height: 720
    visible: true
    title: "QtMusic"
    color: "#F4F1EA"
    ScrollView {
        id: scroll
        anchors.fill: parent
        padding: 28
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: 20
            Label { text: "暂时无法打开资料库"; font.pixelSize: 26; color: "#272725"; wrapMode: Text.Wrap; Layout.fillWidth: true }
            Label { text: window.message; textFormat: Text.PlainText; color: "#625E55"; wrapMode: Text.Wrap; Layout.fillWidth: true }
            Label { text: "现有数据已保留。请退出应用后重试；如果问题持续，请保留应用数据以便恢复。"; color: "#625E55"; wrapMode: Text.Wrap; Layout.fillWidth: true }
            Button { text: "退出"; implicitHeight: 48; Layout.fillWidth: true; onClicked: window.close() }
        }
    }
}

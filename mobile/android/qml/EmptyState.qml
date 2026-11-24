import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var colors
    required property string title
    property string explanation: ""
    spacing: 10
    Label {
        text: root.title
        textFormat: Text.PlainText
        color: root.colors.textPrimary
        font.pixelSize: 20
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    Label {
        text: root.explanation
        textFormat: Text.PlainText
        color: root.colors.textSecondary
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
}

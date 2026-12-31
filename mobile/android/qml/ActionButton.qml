import QtQuick
import QtQuick.Controls

Button {
    id: control
    required property var colors
    property bool primary: false
    implicitHeight: 48
    leftPadding: 18
    rightPadding: 18
    font.pixelSize: 15
    opacity: enabled ? 1 : 0.5
    contentItem: Text {
        text: control.text
        font: control.font
        color: control.primary ? control.colors.onAccent : control.colors.textPrimary
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: 8
        color: control.primary ? (control.down ? Qt.darker(control.colors.accent, 1.12) : control.colors.accent)
                               : control.down ? control.colors.elevated : control.colors.panel
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus || control.primary ? control.colors.accent : control.colors.border
    }
}

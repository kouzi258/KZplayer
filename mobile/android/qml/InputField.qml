import QtQuick
import QtQuick.Controls

TextField {
    id: control
    required property var colors
    implicitHeight: 52
    font.pixelSize: 16
    leftPadding: 14
    rightPadding: 14
    color: colors.textPrimary
    placeholderTextColor: colors.textSecondary
    selectionColor: colors.accent
    selectedTextColor: colors.onAccent
    background: Rectangle {
        radius: 12
        color: control.colors.panel
        border.color: control.activeFocus ? control.colors.accent : control.colors.border
        border.width: control.activeFocus ? 2 : 1
    }
}

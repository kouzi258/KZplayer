import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: control
    required property var colors
    property bool reduceMotion: false
    property string errorText: ""
    default property alias body: bodyLayout.data
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(480, parent ? parent.width - 32 : 320)
    height: Math.min(implicitHeight, parent ? parent.height - 32 : implicitHeight)
    modal: true
    padding: 20
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    contentItem: ScrollView {
        id: scroll
        clip: true
        contentWidth: availableWidth
        contentHeight: bodyLayout.implicitHeight
        implicitHeight: bodyLayout.implicitHeight
        ColumnLayout {
            id: bodyLayout
            width: scroll.availableWidth
            spacing: 0
        }
    }
    header: Label {
        text: control.title
        textFormat: Text.PlainText
        font.pixelSize: 22
        font.weight: Font.DemiBold
        color: control.colors.textPrimary
        padding: 20
        bottomPadding: 8
        wrapMode: Text.Wrap
    }
    footer: Label {
        visible: control.errorText.length > 0
        text: control.errorText
        textFormat: Text.PlainText
        color: control.colors.dangerText
        wrapMode: Text.Wrap
        padding: visible ? 20 : 0
    }
    background: Rectangle {
        radius: 18
        color: control.colors.panel
        border.color: control.colors.border
    }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: control.reduceMotion ? 0 : 140 }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: control.reduceMotion ? 0 : 100 }
    }
}

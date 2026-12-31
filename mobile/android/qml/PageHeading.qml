import QtQuick
import QtQuick.Controls

Label {
    font.family: Qt.platform.os === "windows" ? "SimSun" : "serif"
    font.pixelSize: 29
    font.weight: Font.Normal
    textFormat: Text.PlainText
}

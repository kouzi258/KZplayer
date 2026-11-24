import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: page
    required property var session
    required property var colors
    readonly property var connectionInfo: session.connection
    property string acceptedFingerprint: ""
    padding: 24
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    Connections {
        target: page.session
        function onChanged() {
            if (page.acceptedFingerprint !== page.connectionInfo.fingerprint) {
                trust.checked = false
                code.clear()
                page.acceptedFingerprint = ""
            }
        }
    }
    ColumnLayout {
        width: Math.min(page.availableWidth, 640)
        x: (page.availableWidth - width) / 2
        spacing: 18
        Label { text: "连接你的音乐"; font.pixelSize: 28; Layout.fillWidth: true; wrapMode: Text.Wrap }
        Label {
            text: "添加自己的音乐服务器，绑定这台设备后即可注册或登录账户。"
            color: page.colors.textSecondary
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Label { text: "服务器地址"; font.weight: Font.DemiBold }
        InputField {
            id: address
            colors: page.colors
            placeholderText: "https://192.168.1.10:9001"
            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
            Layout.fillWidth: true
            Accessible.name: "音乐服务器 HTTPS 地址"
            onAccepted: { if (add.enabled) page.session.addServer(address.text) }
        }
        ActionButton {
            id: add
            colors: page.colors
            text: "添加服务器"
            enabled: address.text.trim().length > 0 && !page.session.account.signedIn && !page.session.account.busy
            Layout.fillWidth: true
            onClicked: page.session.addServer(address.text)
        }
        ComboBox {
            id: servers
            visible: count > 0
            model: page.session.servers
            textRole: "name"
            valueRole: "serverId"
            implicitHeight: 48
            Layout.fillWidth: true
            enabled: !page.session.account.signedIn && !page.session.account.busy
            Accessible.name: "已添加的服务器"
            currentIndex: {
                for (let i = 0; i < count; ++i)
                    if (model[i].serverId === page.session.selectedServerId) return i
                return -1
            }
            onActivated: index => page.session.selectServer(model[index].serverId)
        }
        Label {
            text: page.connectionInfo.address
            visible: text.length > 0
            color: page.colors.textSecondary
            wrapMode: Text.WrapAnywhere
            Layout.fillWidth: true
        }
        Label { text: page.connectionInfo.status; wrapMode: Text.Wrap; Layout.fillWidth: true }
        ActionButton {
            colors: page.colors
            primary: true
            text: page.connectionInfo.busy ? "正在连接…" : "连接服务器"
            enabled: page.session.selectedServerId.length > 0 && !page.connectionInfo.busy && !page.session.account.busy
            Layout.fillWidth: true
            onClicked: page.session.connectSelected()
        }
        Label {
            text: "请与服务器端显示的指纹核对一致后再绑定。"
            visible: page.connectionInfo.needsPairing
            color: page.colors.textSecondary
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Label {
            text: page.connectionInfo.fingerprint
            visible: page.connectionInfo.needsPairing
            font.pixelSize: 13
            wrapMode: Text.WrapAnywhere
            Layout.fillWidth: true
            Accessible.name: "服务器证书 SHA-256 指纹"
        }
        CheckBox {
            id: trust
            text: "我已核对服务器指纹"
            visible: page.connectionInfo.needsPairing
            implicitHeight: 48
            onToggled: page.acceptedFingerprint = checked ? page.connectionInfo.fingerprint : ""
        }
        InputField {
            id: code
            colors: page.colors
            visible: page.connectionInfo.needsPairing
            placeholderText: "六位配对码"
            maximumLength: 6
            inputMethodHints: Qt.ImhDigitsOnly
            validator: RegularExpressionValidator { regularExpression: /[0-9]{6}/ }
            Layout.fillWidth: true
            Accessible.name: "服务器六位配对码"
        }
        ActionButton {
            colors: page.colors
            text: "绑定这台设备"
            primary: true
            visible: page.connectionInfo.needsPairing
            enabled: trust.checked && code.acceptableInput && !page.connectionInfo.busy
            Layout.fillWidth: true
            onClicked: {
                page.session.pairSelected(code.text, trust.checked)
                code.clear()
            }
        }
        ActionButton {
            colors: page.colors
            text: "移除设备绑定"
            visible: page.session.selectedServerId.length > 0
            enabled: !page.session.account.signedIn && !page.session.account.busy && !page.connectionInfo.busy
            Layout.fillWidth: true
            onClicked: forget.open()
        }
    }
    Dialog {
        id: forget
        title: "移除设备绑定？"
        modal: true
        anchors.centerIn: parent
        width: Math.min(page.width - 32, 360)
        standardButtons: Dialog.Ok | Dialog.Cancel
        contentItem: Label {
            text: "此设备需要重新配对才能连接该服务器。服务器上的音乐和账户仍会保留。"
            wrapMode: Text.Wrap
        }
        onAccepted: page.session.forgetSelected()
    }
}

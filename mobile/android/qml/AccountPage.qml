import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: page
    required property var session
    required property var colors
    property bool registering: false
    readonly property var profile: session.account
    padding: 24
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    Connections {
        target: page.session
        function onChanged() {
            if (!page.session.connection.bound || page.profile.signedIn) page.registering = false
            if (page.profile.signedIn) {
                password.clear()
                confirmation.clear()
            }
        }
    }
    ColumnLayout {
        width: Math.min(page.availableWidth, 640)
        x: (page.availableWidth - width) / 2
        spacing: 18
        Label {
            text: page.profile.signedIn ? "你的账户" : page.registering ? "创建账户" : "欢迎回来"
            font.pixelSize: 28
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Label {
            text: page.session.connection.bound ? "账户属于当前绑定的音乐服务器。" : "请先到服务器页面完成设备绑定，再登录或注册。"
            color: page.colors.textSecondary
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Label { text: page.profile.name; visible: page.profile.signedIn; font.pixelSize: 22; Layout.fillWidth: true; wrapMode: Text.Wrap }
        Label {
            text: page.profile.isAdmin ? "管理员账户" : "普通账户"
            visible: page.profile.signedIn
            color: page.colors.textSecondary
        }
        Label {
            text: page.profile.error
            visible: text.length > 0
            color: page.colors.dangerText
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        InputField {
            id: username
            colors: page.colors
            placeholderText: "用户名"
            visible: !page.profile.signedIn
            enabled: !page.profile.busy
            maximumLength: 128
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            Layout.fillWidth: true
            Accessible.name: "用户名"
        }
        InputField {
            id: displayName
            colors: page.colors
            placeholderText: "显示名称（可选）"
            visible: page.registering && !page.profile.signedIn
            enabled: !page.profile.busy
            maximumLength: 128
            Layout.fillWidth: true
            Accessible.name: "显示名称"
        }
        InputField {
            id: password
            colors: page.colors
            placeholderText: page.registering ? "密码，至少 10 个字符" : "密码"
            visible: !page.profile.signedIn
            enabled: !page.profile.busy
            maximumLength: 1024
            echoMode: TextInput.Password
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
            Layout.fillWidth: true
            Accessible.name: "密码"
        }
        InputField {
            id: confirmation
            colors: page.colors
            placeholderText: "再次输入密码"
            visible: page.registering && !page.profile.signedIn
            enabled: !page.profile.busy
            maximumLength: 1024
            echoMode: TextInput.Password
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
            Layout.fillWidth: true
            Accessible.name: "确认密码"
        }
        CheckBox {
            id: remember
            text: "记住登录状态"
            checked: page.session.persistentCredentials
            enabled: page.session.persistentCredentials && !page.profile.busy
            visible: !page.profile.signedIn
            implicitHeight: 48
        }
        ActionButton {
            colors: page.colors
            primary: true
            text: page.profile.busy ? "请稍候…" : page.registering ? "注册并登录" : "登录"
            visible: !page.profile.signedIn
            enabled: page.session.connection.bound && !page.profile.busy && username.text.trim().length > 0
                && password.text.length > 0 && (!page.registering || (username.text.trim().length >= 3
                    && password.text.length >= 10 && password.text === confirmation.text))
            Layout.fillWidth: true
            onClicked: {
                if (page.registering)
                    page.session.registerAccount(username.text, displayName.text, password.text, confirmation.text, remember.checked)
                else
                    page.session.login(username.text, password.text, remember.checked)
                password.clear()
                confirmation.clear()
            }
        }
        ActionButton {
            colors: page.colors
            text: page.registering ? "已有账户，返回登录" : "创建新账户"
            visible: !page.profile.signedIn && page.profile.canRegister
            enabled: !page.profile.busy
            Layout.fillWidth: true
            onClicked: {
                page.registering = !page.registering
                password.clear()
                confirmation.clear()
            }
        }
        ActionButton {
            colors: page.colors
            text: "重试连接"
            visible: page.profile.signedIn && page.profile.error.length > 0
            enabled: !page.profile.busy && page.session.connection.bound
            Layout.fillWidth: true
            onClicked: page.session.retrySession()
        }
        ActionButton {
            colors: page.colors
            text: "退出登录"
            visible: page.profile.signedIn
            enabled: !page.profile.busy
            Layout.fillWidth: true
            onClicked: page.session.logout()
        }
    }
}

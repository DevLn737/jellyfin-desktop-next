pragma ComponentBehavior: Bound

import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// "Sign in another device": the code a TV or phone shows on its Quick
// Connect screen signs it in as this user, without typing the password
// there (POST QuickConnect/Authorize).
RoutePage {
    id: page

    property bool busy: false
    property bool succeeded: false
    property string message

    function authorize() {
        const code = codeField.text.trim()
        if (code.length === 0 || page.busy || !Library.signIn)
            return
        page.busy = true
        page.message = ""
        Library.signIn.authorizeDevice(code)
    }

    title: qsTr("Sign in another device")

    Connections {
        target: Library.signIn
        function onDeviceAuthorized(ok, message) {
            page.busy = false
            page.succeeded = ok
            page.message = message
            if (ok)
                codeField.text = ""
        }
    }

    Column {
        x: Theme.pageMargin
        y: Theme.spacingLarge
        width: Math.min(560, page.width - 2 * Theme.pageMargin)
        spacing: Theme.spacingLarge

        Heading {
            text: page.title
        }

        Text {
            width: parent.width
            text: qsTr("On the TV or phone, choose Quick Connect on its sign-in screen and type the code it shows here. It signs in as you, without your password.")
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSizeBody
            wrapMode: Text.Wrap
        }

        InputField {
            id: codeField
            objectName: "quickConnectCode"
            width: Math.min(280, parent.width)
            label: qsTr("Code")
            placeholderText: "123456"
            inputMethodHints: Qt.ImhDigitsOnly
            focus: true
            onAccepted: page.authorize()
        }

        ActionButton {
            objectName: "quickConnectAuthorize"
            primary: true
            text: page.busy ? qsTr("Signing in…") : qsTr("Sign in")
            enabled: !page.busy && codeField.text.trim().length > 0
            onClicked: page.authorize()
        }

        Text {
            objectName: "quickConnectMessage"
            width: parent.width
            visible: page.message.length > 0
            text: page.message
            color: page.succeeded ? Theme.text : Theme.error
            font.pixelSize: Theme.fontSizeBody
            wrapMode: Text.Wrap
        }
    }
}

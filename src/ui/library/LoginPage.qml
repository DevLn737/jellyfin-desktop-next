pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// Sign-in: pick a server (found on the network, saved, or typed), then a
// password or Quick Connect. The application opens the home page once
// signed in. Back goes a step back (from the code to the password, from the
// password to the servers). In TV mode Quick Connect, which needs no
// typing, comes first and has the focus; the fields open the on-screen
// keyboard.
RoutePage {
    id: page

    readonly property SignIn signIn: Library.signIn
    readonly property int step: signIn ? signIn.step : SignIn.ChooseServer

    title: qsTr("Sign in")

    // TV mode or a connected gamepad: Quick Connect leads the password form
    // (a code is quicker than typing a password with a pad). Not the last
    // input: the form must not change under a key just pressed.
    readonly property bool quickConnectFirst: (Theme.tvMode || GamepadStatus.connected) && signIn !== null && signIn.quickConnectAvailable

    // Back: one step back; on the first step the shell's Back.
    function stepBack() {
        if (!signIn)
            return false
        if (step === SignIn.QuickConnect)
            signIn.cancelQuickConnect()
        else if (step === SignIn.Credentials)
            signIn.back()
        else
            return false
        return true
    }
    Keys.onEscapePressed: (event) => { event.accepted = page.stepBack() }
    Keys.onBackPressed: (event) => { event.accepted = page.stepBack() }

    // The network is searched once the server choice shows: at once, or
    // after a saved sign-in turned out to have no token.
    property bool discoveryStarted: false
    function discoverOnce() {
        if (discoveryStarted || !signIn || step !== SignIn.ChooseServer)
            return
        discoveryStarted = true
        signIn.discover()
    }
    Component.onCompleted: discoverOnce()
    onStepChanged: discoverOnce()

    // A dark gradient lit by two soft glows in the accent's colours.
    Canvas {
        id: glow
        anchors.fill: parent
        readonly property color first: Theme.accent
        readonly property color second: Qt.hsla((Theme.accent.hslHue + 0.25) % 1, 0.5, 0.5, 1)
        onFirstChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const spots = [[0.22, 0.25, first], [0.8, 0.8, second]]
            for (const spot of spots) {
                const x = width * spot[0], y = height * spot[1], r = Math.max(width, height) * 0.55
                const g = ctx.createRadialGradient(x, y, 0, x, y, r)
                g.addColorStop(0, Qt.alpha(spot[2], 0.16))
                g.addColorStop(1, Qt.alpha(spot[2], 0))
                ctx.fillStyle = g
                ctx.fillRect(0, 0, width, height)
            }
        }
    }

    Flickable {
        SmoothWheel {}
        anchors.fill: parent
        contentHeight: Math.max(height, column.implicitHeight + 2 * Theme.spacingHuge + 2 * cardPadding)
        readonly property int cardPadding: Theme.tvMode ? 48 : 40
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        // The glass card around the form.
        Rectangle {
            objectName: "loginCard"
            x: column.x - parent.parent.cardPadding
            y: column.y - parent.parent.cardPadding
            width: column.width + 2 * parent.parent.cardPadding
            height: column.implicitHeight + 2 * parent.parent.cardPadding
            radius: Theme.radiusLarge + 10
            color: Theme.panelFill
            border.width: 1
            border.color: Theme.glassBorder
        }

        Column {
            id: column
            objectName: "loginColumn"
            width: Math.min(parent.width - 2 * Theme.spacingHuge - 2 * parent.parent.cardPadding, Theme.tvMode ? 760 : 420)
            x: (parent.width - width) / 2
            // A third of the way down for a card of the usual height, the
            // same on every step (the card grows downwards, it does not
            // jump); never in a TV's outer 5 %.
            y: Math.max(Theme.spacingHuge, Math.round(page.height * Theme.safeMargin),
                        Math.round((page.height - (Theme.tvMode ? 720 : 520)) / 3))
            spacing: Theme.spacingLarge

            // The app's mark, as in the top bar.
            AppLogo {
                objectName: "loginLogo"
                anchors.horizontalCenter: parent.horizontalCenter
                size: Theme.tvMode ? 72 : 56
            }

            Heading {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: Theme.fontSizeHeadline
                wrapMode: Text.Wrap
                text: page.step === SignIn.ChooseServer ? qsTr("Connect to a server")
                    : page.step === SignIn.QuickConnect ? qsTr("Quick Connect")
                    : page.step === SignIn.Restoring ? qsTr("Signing in")
                    : qsTr("Who's watching?")
            }

            Loader {
                width: parent.width
                sourceComponent: page.step === SignIn.ChooseServer ? chooseServer
                    : page.step === SignIn.Credentials ? credentials
                    : page.step === SignIn.QuickConnect ? quickConnect
                    : waiting
                focus: true
            }
        }
    }

    // A server's address as people say it: the host, without "https://",
    // the port or a trailing slash.
    function hostOf(address) {
        const text = String(address || "")
        const match = text.match(/^[a-z]+:\/\/(\[[^\]]+\]|[^\/:]+)/i)
        return match ? match[1] : text
    }

    // The sign-in's error, under the field it is about.
    component FieldError: Text {
        objectName: "loginError"
        width: parent ? parent.width : 0
        visible: text.length > 0
        text: page.signIn ? page.signIn.errorText : ""
        color: Theme.error
        font.pixelSize: Theme.fontSizeSmall
        wrapMode: Text.Wrap
    }

    Component {
        id: waiting
        Item {
            implicitHeight: Theme.controlHeight * 2
            LoadingIndicator { anchors.centerIn: parent }
        }
    }

    Component {
        id: chooseServer
        FocusScope {
            id: chooser
            implicitHeight: serverColumn.implicitHeight
            // The Loader passes its focus on only to an item that asks.
            focus: true

            function connect() {
                if (address.text.trim().length > 0)
                    page.signIn.connectToServer(address.text.trim())
            }

            Column {
                id: serverColumn
                width: parent.width
                spacing: Theme.spacing

                SectionHeader {
                    visible: saved.count > 0
                    text: qsTr("Your servers")
                }
                Repeater {
                    id: saved
                    model: page.signIn ? page.signIn.savedServers : []
                    ListItem {
                        id: savedServer
                        required property var modelData
                        width: serverColumn.width
                        text: modelData.name
                        subtitle: modelData.userName ? modelData.userName + " · " + page.hostOf(modelData.address) : page.hostOf(modelData.address)
                        iconSource: Icons.library
                        onClicked: page.signIn.chooseSavedServer(modelData.id)
                        IconButton {
                            anchors.right: parent.right
                            anchors.rightMargin: Theme.spacingSmall
                            anchors.verticalCenter: parent.verticalCenter
                            iconSource: Icons.close
                            toolTipText: qsTr("Forget this server")
                            onClicked: page.signIn.forgetServer(savedServer.modelData.id)
                        }
                    }
                }

                SectionHeader {
                    visible: found.count > 0 || (page.signIn && page.signIn.discovering)
                    text: qsTr("On this network")
                }
                LoadingIndicator {
                    visible: page.signIn && page.signIn.discovering && found.count === 0
                }
                Repeater {
                    id: found
                    model: page.signIn ? page.signIn.discoveredServers : []
                    ListItem {
                        required property var modelData
                        width: serverColumn.width
                        text: modelData.name
                        subtitle: page.hostOf(modelData.address)
                        iconSource: Icons.search
                        onClicked: page.signIn.connectToServer(modelData.address)
                    }
                }

                InputField {
                    id: address
                    objectName: "serverAddress"
                    width: parent.width
                    focus: true
                    label: qsTr("Server address")
                    placeholderText: "http://192.168.1.10:8096"
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                    errorText: page.signIn ? page.signIn.errorText : ""
                    onAccepted: chooser.connect()
                }
                // The main action across the card; searching again a quiet
                // link under it.
                ActionButton {
                    objectName: "connectButton"
                    width: parent.width
                    primary: true
                    text: qsTr("Connect")
                    enabled: address.text.trim().length > 0
                    onClicked: chooser.connect()
                }
                QuietLink {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Search again")
                    enabled: page.signIn && !page.signIn.discovering
                    onClicked: page.signIn.discover()
                }
            }
        }
    }

    Component {
        id: credentials
        FocusScope {
            id: form
            implicitHeight: credentialColumn.implicitHeight
            focus: true

            // With the server's users: nothing to type until one is picked
            // ("user": the password only; "other": the name and password).
            readonly property bool hasUsers: usersRepeater.count > 0
            property string picked: ""
            readonly property bool showName: !hasUsers || picked === "other"
            readonly property bool showPassword: !hasUsers || picked !== ""

            // Always sent: an empty name gets "Enter a user name." back.
            function submit() {
                page.signIn.signIn(user.text, password.text)
            }

            // Focus goes to the password only when the name is already known
            // (a saved server); it is decided once, never from the text, so
            // typing a name keeps the cursor in the name field. In TV mode
            // Quick Connect has it.
            Component.onCompleted: {
                // A saved name: that user (or "Other" when not listed).
                if (user.text.length > 0 && hasUsers) {
                    const listed = page.signIn.publicUsers.some((u) => u.name === user.text)
                    picked = listed ? "user" : "other"
                }
                if (page.quickConnectFirst)
                    quickConnectFirstButton.forceActiveFocus()
                else if (showPassword)
                    (user.text.length > 0 ? password : user).forceActiveFocus()
            }

            Column {
                id: credentialColumn
                width: parent.width
                spacing: Theme.spacing

                // The server, and the way to another.
                Rectangle {
                    objectName: "loginServer"
                    width: parent.width
                    height: Theme.controlHeight + 8
                    radius: Theme.radius + 2
                    color: Qt.alpha(Theme.text, 0.05)
                    Rectangle {
                        id: serverDot
                        x: Theme.spacing
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8
                        height: 8
                        radius: 4
                        color: Theme.success
                    }
                    Text {
                        anchors.left: serverDot.right
                        anchors.leftMargin: Theme.spacingSmall
                        anchors.right: changeServer.left
                        anchors.rightMargin: Theme.spacingSmall
                        anchors.verticalCenter: parent.verticalCenter
                        text: page.signIn ? [page.signIn.serverName, page.hostOf(page.signIn.serverAddress)].filter((t) => t.length > 0).join(" · ") : ""
                        color: Theme.text
                        font.pixelSize: Theme.fontSizeSmall
                        font.weight: Theme.fontWeightBold
                        elide: Text.ElideMiddle
                    }
                    T.AbstractButton {
                        id: changeServer
                        objectName: "changeServer"
                        anchors.right: parent.right
                        anchors.rightMargin: Theme.spacingSmall
                        anchors.verticalCenter: parent.verticalCenter
                        implicitWidth: implicitContentWidth + leftPadding + rightPadding
                        implicitHeight: Theme.controlHeight
                        padding: Theme.spacingSmall
                        focusPolicy: Qt.StrongFocus
                        hoverEnabled: true
                        text: qsTr("Change")
                        Accessible.name: qsTr("Choose another server")
                        Keys.onReturnPressed: changeServer.clicked()
                        Keys.onEnterPressed: changeServer.clicked()
                        onClicked: page.signIn.back()
                        contentItem: Text {
                            text: changeServer.text
                            color: Theme.link
                            font.pixelSize: Theme.fontSizeSmall
                            font.weight: Theme.fontWeightHeavy
                            font.underline: changeServer.hovered
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: FocusFrame { shown: changeServer.visualFocus }
                    }
                }

                // TV mode: Quick Connect first, one large button; the
                // password after a quiet "or".
                Column {
                    width: parent.width
                    visible: page.quickConnectFirst
                    spacing: Theme.spacingLarge
                    bottomPadding: Theme.spacingSmall

                    ActionButton {
                        id: quickConnectFirstButton
                        objectName: "quickConnectTvButton"
                        width: parent.width
                        primary: true
                        text: qsTr("Sign in with Quick Connect")
                        onClicked: page.signIn.startQuickConnect()
                    }
                    Item {
                        objectName: "loginOr"
                        width: parent.width
                        height: orText.implicitHeight
                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: orText.left
                            anchors.rightMargin: Theme.spacing
                            anchors.verticalCenter: parent.verticalCenter
                            height: 1
                            color: Theme.divider
                        }
                        Text {
                            id: orText
                            anchors.centerIn: parent
                            text: qsTr("or")
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontSizeSmall
                        }
                        Rectangle {
                            anchors.left: orText.right
                            anchors.leftMargin: Theme.spacing
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            height: 1
                            color: Theme.divider
                        }
                    }
                }

                // The server's users: a click fills the name and asks for the
                // password; "Other" types another name.
                Flow {
                    objectName: "loginUsers"
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width, usersRepeater.count * 88 + 88)
                    visible: usersRepeater.count > 0
                    spacing: 0
                    topPadding: Theme.spacingSmall
                    bottomPadding: Theme.spacingSmall
                    Repeater {
                        id: usersRepeater
                        model: page.signIn ? page.signIn.publicUsers : []
                        UserChoice {
                            required property var modelData
                            objectName: "loginUser_" + modelData.name
                            name: modelData.name
                            selected: form.picked === "user" && user.text === modelData.name
                            onClicked: {
                                form.picked = "user"
                                user.text = modelData.name
                                password.text = ""
                                // No password: in at once.
                                if (modelData.hasPassword === false)
                                    form.submit()
                                else
                                    password.forceActiveFocus()
                            }
                        }
                    }
                    UserChoice {
                        objectName: "loginUserOther"
                        name: qsTr("Other")
                        other: true
                        selected: form.picked === "other"
                        onClicked: {
                            form.picked = "other"
                            user.text = ""
                            password.text = ""
                            user.forceActiveFocus()
                        }
                    }
                }

                InputField {
                    id: user
                    objectName: "userName"
                    width: parent.width
                    visible: form.showName
                    label: qsTr("User name")
                    text: page.signIn ? page.signIn.userName : ""
                    inputMethodHints: Qt.ImhNoAutoUppercase
                    onAccepted: password.forceActiveFocus()
                }
                InputField {
                    id: password
                    objectName: "password"
                    width: parent.width
                    label: qsTr("Password")
                    password: true
                    visible: form.showPassword
                    errorText: page.signIn ? page.signIn.errorText : ""
                    onAccepted: form.submit()
                }
                // Without the password field the error has no field to
                // colour: written under the users.
                FieldError { visible: !form.showPassword && text.length > 0 }
                // The main action across the card; Quick Connect a quiet
                // link under it.
                ActionButton {
                    objectName: "signInButton"
                    width: parent.width
                    visible: form.showPassword
                    // TV: Quick Connect comes first, until a password is
                    // typed: then signing in is the main action.
                    primary: !page.quickConnectFirst || password.text.length > 0
                    text: qsTr("Sign in")
                    onClicked: form.submit()
                }
                QuietLink {
                    objectName: "quickConnectButton"
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: page.signIn !== null && page.signIn.quickConnectAvailable && !page.quickConnectFirst
                    text: qsTr("Quick Connect")
                    onClicked: page.signIn.startQuickConnect()
                }
            }
        }
    }

    // A secondary action as quiet text under the main button.
    component QuietLink: T.AbstractButton {
        id: link
        implicitWidth: implicitContentWidth + leftPadding + rightPadding
        implicitHeight: Theme.controlHeight
        padding: Theme.spacingSmall
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Keys.onReturnPressed: link.clicked()
        Keys.onEnterPressed: link.clicked()
        contentItem: Text {
            text: link.text
            color: link.hovered ? Theme.text : Theme.textSecondary
            opacity: link.enabled ? 1 : 0.45
            font.pixelSize: Theme.fontSizeBody
            font.weight: Theme.fontWeightBold
            font.underline: link.hovered
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: FocusFrame { shown: link.visualFocus }
    }

    // A user of the server: a round initial and the name under it.
    component UserChoice: T.AbstractButton {
        id: choice
        property string name
        property bool selected: false
        property bool other: false
        implicitWidth: 88
        implicitHeight: avatar.height + label.implicitHeight + 14
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Accessible.name: name
        Keys.onReturnPressed: choice.clicked()
        Keys.onEnterPressed: choice.clicked()
        Rectangle {
            id: avatar
            anchors.horizontalCenter: parent.horizontalCenter
            y: 2
            width: 60
            height: 60
            radius: 30
            color: choice.other ? Qt.alpha(Theme.text, 0.08) : "transparent"
            gradient: choice.other ? null : fill
            border.width: choice.selected ? 3 : 0
            border.color: Theme.text
            scale: choice.hovered ? 1.05 : 1
            Behavior on scale { NumberAnimation { duration: 120 } }
            FocusFrame {
                shown: choice.visualFocus
                radius: avatar.radius - inset
            }
            Gradient {
                id: fill
                // The person's colour, the same in the top bar and in rooms.
                GradientStop { position: 0; color: Qt.lighter(Theme.avatarColor(choice.name), 1.12) }
                GradientStop { position: 1; color: Qt.darker(Theme.avatarColor(choice.name), 1.12) }
            }
            Text {
                anchors.centerIn: parent
                text: choice.other ? "+" : choice.name.charAt(0).toUpperCase()
                color: choice.other ? Theme.textSecondary : "white"
                font.pixelSize: Theme.fontSizeTitle
                font.weight: Theme.fontWeightBold
            }
        }
        Text {
            id: label
            anchors.top: avatar.bottom
            anchors.topMargin: 8
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: choice.name
            color: choice.selected ? Theme.text : Theme.textSecondary
            font.pixelSize: Theme.fontSizeSmall
            font.weight: Theme.fontWeightBold
            elide: Text.ElideRight
        }
    }

    Component {
        id: quickConnect
        FocusScope {
            implicitHeight: codeColumn.implicitHeight
            focus: true

            // All centred: the short instruction, the code large, a sign
            // that the app waits for it, and Cancel.
            Column {
                id: codeColumn
                width: parent.width
                spacing: Theme.spacingLarge

                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Enter this code on a signed-in device")
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSizeBody
                    wrapMode: Text.Wrap
                }
                Text {
                    objectName: "quickConnectCode"
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: page.signIn ? page.signIn.quickConnectCode : ""
                    color: Theme.text
                    font.pixelSize: Theme.fontSizeHero
                    font.weight: Theme.fontWeightHeavy
                    font.letterSpacing: 4
                }
                LoadingIndicator {
                    objectName: "quickConnectWaiting"
                    anchors.horizontalCenter: parent.horizontalCenter
                    running: true
                }
                ActionButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    focus: true
                    text: qsTr("Cancel")
                    onClicked: page.signIn.cancelQuickConnect()
                }
            }
        }
    }
}

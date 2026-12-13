import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Group

// The rooms on the server, outside a room (GroupPage shows it while not in
// one): the live list of RoomCards, each with its members and Join (a
// click, Enter or Select on the card joins), and Create room for users who
// may create. The list is asked for while this page shows in the active
// window (RoomsSession.active), at once and then every 5 s.
//
// Keys: arrows, Tab and Enter as everywhere (TV mode: arrows, Select and
// Back only; the room's name from the on-screen keyboard).
FocusScope {
    id: root

    readonly property var rooms: RoomsSession
    readonly property var group: GroupSession
    readonly property bool online: rooms.online
    readonly property bool inGroup: group.inGroup

    function focusFirst() {
        if (createButton.visible)
            nameField.forceActiveFocus(Qt.TabFocusReason)
        else if (roomList.count > 0)
            roomList.itemAt(0).forceActiveFocus(Qt.TabFocusReason)
        else
            refreshButton.forceActiveFocus(Qt.TabFocusReason)
    }

    // Left to the page's own nearest control first (the room to the
    // left): the page stack's KeyNavigation.left would otherwise take every
    // Left to the sidebar. Nothing to the left: on to the sidebar as on
    // every page.
    Keys.onLeftPressed: (event) => { event.accepted = root.SpatialNavigation.move(SpatialNavigation.Left) }

    // Poll only while the page shows and the window is the active one.
    Binding {
        target: root.rooms
        property: "active"
        value: root.visible && root.Window.active
    }
    Component.onDestruction: root.rooms.active = false

    // A Flickable, not a ScrollView: ScrollView takes the arrow keys to
    // scroll, so they would never reach the shell's SpatialNavigation.
    Flickable {
        SmoothWheel {}
        anchors.fill: parent
        contentHeight: content.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        Column {
            id: content
            x: Theme.pageMargin
            width: parent.width - 2 * Theme.pageMargin
            topPadding: Theme.spacingLarge
            bottomPadding: Theme.spacingHuge
            spacing: Theme.spacingLarge

            Column {
                width: parent.width
                spacing: Theme.spacingTiny
                Heading {
                    width: parent.width
                    text: qsTr("Watch together")
                }
                Text {
                    width: parent.width
                    text: qsTr("Rooms are seen by everyone on this server. The video plays in step for everyone in the room.")
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSizeBody
                    wrapMode: Text.Wrap
                }
            }

            Text {
                objectName: "errorText"
                width: Math.min(parent.width, 720)
                visible: text.length > 0
                text: root.group.errorText
                color: Theme.error
                font.pixelSize: Theme.fontSizeBody
                wrapMode: Text.Wrap
            }

            StateMessage {
                objectName: "roomsOffline"
                width: Math.min(parent.width, 720)
                visible: !root.online
                kind: "offline"
                description: qsTr("Rooms show up again when the server can be reached.")
                retryVisible: false
            }

            StateMessage {
                objectName: "roomsUnavailable"
                width: Math.min(parent.width, 720)
                visible: root.online && !root.rooms.available
                kind: "empty"
                title: qsTr("Watching together is turned off for your account")
                retryVisible: false
            }

            // ---- The list ------------------------------------------------

            Row {
                visible: root.online && root.rooms.canCreate
                width: Math.min(parent.width, 720)
                spacing: Theme.spacing

                InputField {
                    id: nameField
                    objectName: "roomNameField"
                    width: parent.width - createButton.width - parent.spacing
                    label: qsTr("New room")
                    placeholderText: qsTr("Watching together")
                    focus: true
                    onAccepted: createButton.clicked()
                }
                ActionButton {
                    id: createButton
                    objectName: "createButton"
                    anchors.bottom: parent.bottom
                    primary: true
                    text: qsTr("Create room")
                    enabled: !root.group.busy
                    onClicked: root.rooms.create(nameField.text)
                }
            }

            Row {
                visible: root.online && root.rooms.available
                spacing: Theme.spacing

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Rooms on this server")
                    color: Theme.text
                    font.pixelSize: Theme.fontSizeLarge + 2
                    font.weight: Font.ExtraBold
                }
                LoadingIndicator {
                    anchors.verticalCenter: parent.verticalCenter
                    running: root.rooms.loading && !root.rooms.loaded
                    visible: running
                }
                ActionButton {
                    id: refreshButton
                    objectName: "refreshButton"
                    text: qsTr("Refresh")
                    // Not disabled while a poll is in flight (refresh() then
                    // does nothing): a disabled button would drop the focus
                    // and leave the Tab chain every few seconds.
                    onClicked: root.rooms.refresh()
                }
            }

            Flow {
                id: list
                objectName: "roomList"
                visible: root.online && root.rooms.available
                width: parent.width
                spacing: Theme.spacing

                Repeater {
                    id: roomList
                    model: root.rooms
                    // A changed room updates its card in place; one that did
                    // not change keeps it as it is (RoomsModel compares).
                    RoomCard {
                        required property var model
                        objectName: "room_" + model.roomId
                        text: model.name
                        roomState: model.roomState
                        participants: model.participants
                        // Without the right to join, or while joining, the
                        // card stays where the focus can reach it.
                        canJoin: root.rooms.canJoin && !root.group.busy
                        onClicked: if (canJoin) root.rooms.join(model.roomId)
                    }
                }
            }

            StateMessage {
                objectName: "roomsEmpty"
                width: Math.min(parent.width, 720)
                visible: root.online && root.rooms.available && root.rooms.loaded
                         && root.rooms.count === 0 && !root.rooms.failed
                kind: "empty"
                title: qsTr("No rooms right now")
                // Not "the server has none": rooms playing what this user
                // may not see are not listed to them.
                description: root.rooms.canCreate
                             ? qsTr("Rooms you can join show up here. Create one above, then press Play on any film or episode.")
                             : qsTr("Rooms you can join show up here when someone creates one.")
            }

            StateMessage {
                objectName: "roomsFailed"
                width: Math.min(parent.width, 720)
                visible: root.online && root.rooms.available && root.rooms.failed
                         && root.rooms.count === 0
                kind: "error"
                description: qsTr("Could not load the rooms.")
                onRetry: root.rooms.refresh()
            }
        }
    }
}

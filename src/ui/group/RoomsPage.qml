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

    // The name field of a new room is open.
    property bool creating: false

    function focusFirst() {
        if (roomList.count > 0)
            roomList.itemAt(0).forceActiveFocus(Qt.TabFocusReason)
        else if (createButton.visible)
            createButton.forceActiveFocus(Qt.TabFocusReason)
        else
            root.forceActiveFocus(Qt.TabFocusReason)
    }

    function startCreating() {
        nameField.text = ""
        creating = true
        nameField.forceActiveFocus(Qt.TabFocusReason)
    }

    function stopCreating() {
        creating = false
        createButton.forceActiveFocus(Qt.TabFocusReason)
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
    // A message (no rooms, offline, failed) sits in the middle of the page,
    // not under the title's left edge.
    readonly property real stateHeight: Math.max(240, flick.height * 0.6)

    Flickable {
        id: flick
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

            // The title, and Create room on its right: the name field
            // opens below it on a press (Esc or Cancel closes it again).
            Item {
                width: parent.width
                height: Math.max(heading.implicitHeight, createButton.implicitHeight)

                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.spacing
                    Heading {
                        id: heading
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Rooms")
                    }
                    LoadingIndicator {
                        anchors.verticalCenter: parent.verticalCenter
                        running: root.online && root.rooms.available && root.rooms.loading && !root.rooms.loaded
                        visible: running
                    }
                }
                ActionButton {
                    id: createButton
                    objectName: "createButton"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: root.online && root.rooms.canCreate && !root.creating
                    iconSource: Icons.add
                    text: qsTr("Create room")
                    onClicked: root.startCreating()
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
                width: parent.width
                height: root.stateHeight
                visible: !root.online
                kind: "offline"
                description: qsTr("Rooms show up again when the server can be reached.")
                retryVisible: false
            }

            StateMessage {
                objectName: "roomsUnavailable"
                width: parent.width
                height: root.stateHeight
                visible: root.online && !root.rooms.available
                kind: "empty"
                iconSource: Icons.group
                title: qsTr("Watching together is turned off for your account")
                retryVisible: false
            }

            Row {
                objectName: "createRow"
                visible: root.online && root.rooms.canCreate && root.creating
                width: Math.min(parent.width, 720)
                spacing: Theme.spacing

                InputField {
                    id: nameField
                    objectName: "roomNameField"
                    width: parent.width - confirmButton.width - cancelButton.width - 2 * parent.spacing
                    placeholderText: qsTr("Room name")
                    onAccepted: confirmButton.clicked()
                    Keys.onEscapePressed: (event) => {
                        root.stopCreating()
                        event.accepted = true
                    }
                }
                ActionButton {
                    id: confirmButton
                    objectName: "createConfirm"
                    anchors.bottom: parent.bottom
                    primary: true
                    text: qsTr("Create")
                    enabled: !root.group.busy
                    onClicked: {
                        root.rooms.create(nameField.text)
                        root.creating = false
                    }
                }
                ActionButton {
                    id: cancelButton
                    objectName: "createCancel"
                    anchors.bottom: parent.bottom
                    text: qsTr("Cancel")
                    onClicked: root.stopCreating()
                }
            }

            // Cards share the width: as many columns as fit cards of at
            // least their own width, each stretched to fill its column.
            Flow {
                id: list
                objectName: "roomList"
                visible: root.online && root.rooms.available
                width: parent.width
                spacing: Theme.spacing
                readonly property real minCard: Theme.tvMode ? 540 : 400
                // No more columns than rooms (two at least): a couple of rooms
                // share the row instead of leaving most of it empty.
                readonly property int columns: Math.max(1, Math.min(Math.floor((width + spacing) / (minCard + spacing)),
                                                                     Math.max(2, roomList.count)))
                readonly property real cardWidth: Math.floor((width - (columns - 1) * spacing) / columns)

                Repeater {
                    id: roomList
                    model: root.rooms
                    // A changed room updates its card in place; one that did
                    // not change keeps it as it is (RoomsModel compares).
                    RoomCard {
                        required property var model
                        width: list.cardWidth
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
                width: parent.width
                height: root.stateHeight
                visible: root.online && root.rooms.available && root.rooms.loaded
                         && root.rooms.count === 0 && !root.rooms.failed
                kind: "empty"
                iconSource: Icons.group
                title: qsTr("No rooms right now")
                // Not "the server has none": rooms playing what this user
                // may not see are not listed to them.
                // Whoever may create one gets the button right here.
                retryVisible: root.rooms.canCreate && !root.creating
                actionText: qsTr("Create room")
                onRetry: root.startCreating()
            }

            StateMessage {
                objectName: "roomsFailed"
                width: parent.width
                height: root.stateHeight
                visible: root.online && root.rooms.available && root.rooms.failed
                         && root.rooms.count === 0
                kind: "error"
                description: qsTr("Could not load the rooms.")
                onRetry: root.rooms.refresh()
            }
        }
    }
}

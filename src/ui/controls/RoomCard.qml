import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme

// A room of watching together (a SyncPlay group) in the rooms list: its
// name, what it is doing and who is in it. `roomState` is "idle",
// "waiting", "paused" or "playing"; `participants` the members' names (one
// per session, as the server lists them). Join sits on the card: Enter, a
// click or Select on it joins (clicked()); without `canJoin` Join is dimmed.
//
// Stock Jellyfin 12.2 tells nothing more about a room; marks for a limit,
// a password or an invitation come with the rooms extension of the server
// fork (package 3.9, steps 3 and 4), not before.
T.ItemDelegate {
    id: card
    // Colours of the nearest colour scope (the video player has its own).
    readonly property var colors: Theme.colorsFor(card)

    property string roomState: "idle"
    property var participants: []
    property bool canJoin: true

    readonly property string stateText: roomState === "playing" ? qsTr("Playing")
                                      : roomState === "paused" ? qsTr("Paused")
                                      : roomState === "waiting" ? qsTr("Waiting for everyone")
                                      : qsTr("Nothing playing")
    // The tile's hue, from the name.
    readonly property real hue: text.split("").reduce((h, c) => (h * 31 + c.charCodeAt(0)) % 360, 7) / 360
    readonly property int memberCount: participants ? participants.length : 0
    readonly property string memberText: memberCount > 0 ? participants.join(", ") : qsTr("Nobody here")

    implicitWidth: Theme.tvMode ? 540 : 440
    implicitHeight: Math.max(content.implicitHeight, tile.height) + topPadding + bottomPadding
    padding: Theme.spacing
    leftPadding: Theme.spacing + tile.width + Theme.spacing
    rightPadding: Theme.spacing + join.width + Theme.spacing
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Join %1").arg(text) + ", " + stateText + ", " + memberText

    Keys.onReturnPressed: card.clicked()
    Keys.onEnterPressed: card.clicked()

    // A tile in the room's own colour (the server shares no picture).
    Rectangle {
        id: tile
        x: Theme.spacing
        anchors.verticalCenter: parent.verticalCenter
        width: Theme.tvMode ? 96 : 76
        height: width
        radius: Theme.radius + 2
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.hsla(card.hue, 0.45, 0.42, 1) }
            GradientStop { position: 1; color: Qt.hsla((card.hue + 0.11) % 1, 0.5, 0.22, 1) }
        }
        Icon {
            anchors.centerIn: parent
            source: Icons.group
            size: Math.round(parent.width * 0.4)
            color: "white"
        }
    }

    // Join: what pressing the card does. The main colour only on the card
    // under the pointer or the focus; the others a plain button, so a list
    // of rooms is not a row of equally loud buttons.
    Rectangle {
        id: join
        objectName: "roomCardJoin"
        readonly property bool lit: card.hovered || card.visualFocus || card.down
        anchors.right: parent.right
        anchors.rightMargin: Theme.spacing
        anchors.verticalCenter: parent.verticalCenter
        width: joinText.implicitWidth + 2 * Theme.spacingLarge
        height: Theme.controlHeight
        radius: Theme.radius
        readonly property color fill: card.colors.primary !== undefined ? card.colors.primary : card.colors.accent
        color: !lit ? "transparent" : card.down ? Qt.darker(fill, 1.1) : fill
        border.width: lit ? 0 : 1
        border.color: Qt.alpha(card.colors.text, 0.25)
        opacity: card.canJoin ? 1 : 0.45
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }
        Text {
            id: joinText
            anchors.centerIn: parent
            text: qsTr("Join")
            color: !join.lit ? card.colors.text
                : card.colors.primaryText !== undefined ? card.colors.primaryText : card.colors.accentText
            font.pixelSize: Theme.fontSizeBody
            font.weight: Theme.fontWeightBold
        }
    }

    contentItem: Column {
        id: content
        spacing: Theme.spacingTiny

        Row {
            width: parent.width
            spacing: Theme.spacingSmall

            Text {
                objectName: "roomCardTitle"
                width: parent.width - count.width - parent.spacing
                text: card.text
                color: card.colors.text
                font.pixelSize: Theme.fontSizeLarge
                font.weight: Theme.fontWeightBold
                elide: Text.ElideRight
            }
            // The number of members, with the members' icon.
            Row {
                id: count
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.spacingTiny
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    source: Icons.group
                    size: Math.round(Theme.iconSize * 0.8)
                    color: card.colors.textSecondary
                }
                Text {
                    objectName: "roomCardCount"
                    anchors.verticalCenter: parent.verticalCenter
                    text: card.memberCount.toString()
                    color: card.colors.textSecondary
                    font.pixelSize: Theme.fontSizeBody
                }
            }
        }
        Text {
            objectName: "roomCardState"
            width: parent.width
            text: card.stateText
            // Playing in the accent's place would fail contrast on the
            // raised surface in the light theme: the plain text colour.
            color: card.roomState === "playing" ? card.colors.text : card.colors.textSecondary
            font.pixelSize: Theme.fontSizeBody
            font.weight: card.roomState === "playing" ? Theme.fontWeightBold : Theme.fontWeightNormal
            elide: Text.ElideRight
        }
        Text {
            objectName: "roomCardMembers"
            width: parent.width
            text: card.memberText
            color: card.colors.textSecondary
            font.pixelSize: Theme.fontSizeSmall
            elide: Text.ElideRight
        }
    }

    background: Rectangle {
        objectName: "roomCardBackground"
        radius: Theme.radiusLarge + 2
        color: card.down || card.hovered ? card.colors.surfaceHover : card.colors.surfaceRaised
        FocusFrame { shown: card.visualFocus }
    }
}

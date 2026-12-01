import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell

// The strip at the bottom of every page while we are in a room but away
// from its playback (Back from the player leaves the playback, not the
// room): the room plays on without us, and Return opens the player where
// the room is now, without pausing anyone. It sits under the mini player.
Item {
    id: bar

    readonly property var group: GroupSession
    readonly property bool shown: group !== null && group.inGroup && group.canReturn
        && Navigator.currentName !== "player"
    // The room's current item, from its queue.
    readonly property string title: {
        const queue = group ? group.queue : []
        for (let i = 0; i < queue.length; ++i) {
            if (queue[i].current)
                return queue[i].name
        }
        return ""
    }

    anchors.left: parent ? parent.left : undefined
    anchors.right: parent ? parent.right : undefined
    // Below whatever else the strip holds (the mini player is at its top).
    y: parent ? parent.height - height : 0
    height: shown ? pill.height + 2 * Theme.spacingSmall : 0
    visible: shown

    Rectangle {
        id: pill
        objectName: "roomBar"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(parent.width - 2 * Theme.spacing, 1180)
        height: Math.max(56, returnButton.implicitHeight + Theme.spacing)
        radius: 20
        color: Qt.alpha(Theme.surface, 0.97)
        border.width: 1
        border.color: Theme.border

        Rectangle {
            id: dot
            anchors.left: parent.left
            anchors.leftMargin: Theme.spacing + 4
            anchors.verticalCenter: parent.verticalCenter
            width: 10
            height: 10
            radius: 5
            color: bar.group && bar.group.state === "playing" ? Theme.success : Theme.textSecondary
        }

        Column {
            anchors.left: dot.right
            anchors.leftMargin: Theme.spacing
            anchors.right: returnButton.left
            anchors.rightMargin: Theme.spacing
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                objectName: "roomBarText"
                width: parent.width
                text: bar.group ? (bar.group.state === "playing"
                                   ? qsTr("Room «%1» is watching without you").arg(bar.group.groupName)
                                   : qsTr("Room «%1»: the playback is paused").arg(bar.group.groupName))
                                : ""
                color: Theme.text
                font.pixelSize: Theme.fontSizeBody
                font.weight: Font.Bold
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                visible: bar.title.length > 0
                text: bar.title
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall
                elide: Text.ElideRight
            }
        }

        ActionButton {
            id: returnButton
            objectName: "roomBarReturn"
            anchors.right: parent.right
            anchors.rightMargin: Theme.spacingSmall + 4
            anchors.verticalCenter: parent.verticalCenter
            primary: true
            iconSource: Icons.play
            text: qsTr("Return to the playback")
            onClicked: bar.group.returnToWatching()
        }
    }
}

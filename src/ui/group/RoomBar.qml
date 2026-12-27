import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell

// The room's entry in the navigation rail (the shell's roomSlot), above the
// account, while we are in a room but away from its playback (Back from the
// player leaves the playback, not the room): the room plays on without us.
// The group icon with a dot (green while it plays, grey paused), the room's name under
// it. A press opens a small menu: the room's state and current title, Watch
// (opens the player where the room is now, without pausing anyone) and the
// room's page. It is a rail entry, so Up and Down along the rail reach it.
T.AbstractButton {
    id: entry

    readonly property bool railEntry: true
    readonly property var group: GroupSession
    readonly property bool shown: group !== null && group.inGroup && group.canReturn
        && Navigator.currentName !== "player"
    readonly property bool playing: group !== null && group.state === "playing"
    // The room's current item, from its queue.
    readonly property string title: {
        const queue = group ? group.queue : []
        for (let i = 0; i < queue.length; ++i) {
            if (queue[i].current)
                return queue[i].name
        }
        return ""
    }
    readonly property string stateText: playing ? qsTr("Playing") : qsTr("Paused")
    readonly property alias menu: menu

    objectName: "roomBar"
    width: parent ? parent.width : implicitWidth
    implicitHeight: shown ? Math.max(Theme.tvMode ? 84 : 58, label.y + label.height + (Theme.tvMode ? 10 : 7)) : 0
    visible: shown
    text: group ? group.groupName : ""
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: text + ", " + stateText
    Keys.onReturnPressed: entry.clicked()
    Keys.onEnterPressed: entry.clicked()
    onClicked: menu.open()

    background: Rectangle {
        x: Theme.tvMode ? 10 : 7
        width: parent.width - 2 * x
        height: parent.height
        radius: Theme.radius
        color: menu.visible ? Qt.alpha(Theme.text, 0.11)
             : entry.hovered || entry.down ? Qt.alpha(Theme.text, 0.06) : "transparent"
        FocusFrame { shown: entry.visualFocus; inset: 0 }
    }

    contentItem: Item {
        Icon {
            id: icon
            anchors.horizontalCenter: parent.horizontalCenter
            y: Theme.tvMode ? 12 : 9
            source: Icons.group
            size: Theme.tvMode ? 32 : 22
            color: Theme.text
        }
        // Playing or paused, without words.
        Rectangle {
            objectName: "roomBarDot"
            x: icon.x + icon.width - width / 2
            y: icon.y - 2
            width: Theme.tvMode ? 12 : 9
            height: width
            radius: width / 2
            color: entry.playing ? Theme.success : Theme.textSecondary
            border.width: 2
            border.color: Theme.surface
        }
        Text {
            id: label
            objectName: "roomBarText"
            anchors.horizontalCenter: parent.horizontalCenter
            y: icon.y + icon.height + (Theme.tvMode ? 6 : 4)
            width: entry.width - (Theme.tvMode ? 20 : 12)
            text: entry.text
            color: Theme.text
            font.pixelSize: Theme.fontSizeSmall
            font.weight: Theme.fontWeightBold
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            lineHeight: 0.95
        }
    }

    ToolTipLabel {
        shown: entry.hovered && !menu.visible
        text: entry.text + " · " + entry.stateText
    }

    PopupMenu {
        id: menu
        objectName: "roomBarMenu"
        anchorItem: entry
        minimumWidth: 260
        title: entry.text + " · " + entry.stateText
        subtitle: entry.title
        entries: [qsTr("Watch"), qsTr("Open room")]
        icons: [Icons.play, Icons.group]
        onActivated: (index) => {
            if (index === 0)
                entry.group.returnToWatching()
            else
                Navigator.navigate("group")
        }
    }
}

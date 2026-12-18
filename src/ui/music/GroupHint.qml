import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls

// Shown where music would play while the viewer is in a SyncPlay group,
// which has no music: the group's icon, saying why on hover.
Item {
    id: hint
    visible: !MusicSession.available
    implicitWidth: 24
    implicitHeight: 24
    Accessible.name: tip.text
    Icon {
        anchors.centerIn: parent
        source: Icons.group
        size: 20
        color: Theme.textSecondary
    }
    HoverHandler { id: hover }
    ToolTipLabel {
        id: tip
        objectName: "groupHintTip"
        text: qsTr("Leave the room to play music")
        shown: hover.hovered
    }
}

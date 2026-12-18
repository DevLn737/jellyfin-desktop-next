import QtQuick
import Jfd.Ui.Controls

// The speaker before a volume slider: a click mutes, another brings the
// volume back to where it was.
IconButton {
    id: button
    // The volume before the mute (a muted start comes back at half).
    property int restoreTo: 50
    readonly property bool muted: MusicSession.volume === 0
    iconSource: muted ? MusicIcons.volumeOff : MusicIcons.volume
    toolTipText: muted ? qsTr("Unmute") : qsTr("Mute")
    onClicked: {
        if (muted) {
            MusicSession.volume = restoreTo > 0 ? restoreTo : 50
        } else {
            restoreTo = MusicSession.volume
            MusicSession.volume = 0
        }
    }
}

import QtQuick
import Jfd.Ui.Controls
import "MuteMemory.js" as MuteMemory

// The speaker before a volume slider: a click mutes, another brings the
// volume back to where it was (wherever it was muted). The wheel over it
// changes the volume.
IconButton {
    id: button
    readonly property bool muted: MusicSession.volume === 0
    iconSource: muted ? MusicIcons.volumeOff : MusicIcons.volume
    toolTipText: muted ? qsTr("Unmute") : qsTr("Mute")
    onClicked: {
        if (muted) {
            MusicSession.volume = MuteMemory.restoreTo > 0 ? MuteMemory.restoreTo : 50
        } else {
            MuteMemory.restoreTo = MusicSession.volume
            MusicSession.volume = 0
        }
    }
    VolumeWheel {}
}

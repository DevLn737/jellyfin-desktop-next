import QtQuick
import Jfd.Ui.Controls

// The wheel over a music volume control: 5 % per notch, as in the video
// player.
WheelStepper {
    onStepped: (steps) => MusicSession.volume = Math.max(0, Math.min(100, MusicSession.volume + 5 * steps))
}

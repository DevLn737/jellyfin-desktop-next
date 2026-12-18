pragma Singleton
import QtQuick

// The music screens' icons (Keyline, light, 24×24 viewBox, with dark twins
// in icons-dark for light buttons and themes). Play, pause and skip are the
// filled glyphs; the ones the controls ship (check, close) come from
// Jfd.Ui.Controls Icons.
QtObject {
    readonly property url music: Qt.resolvedUrl("icons/music.svg")
    readonly property url play: Qt.resolvedUrl("icons/play.svg")
    readonly property url pause: Qt.resolvedUrl("icons/pause.svg")
    readonly property url next: Qt.resolvedUrl("icons/next.svg")
    readonly property url previous: Qt.resolvedUrl("icons/previous.svg")
    readonly property url shuffle: Qt.resolvedUrl("icons/shuffle.svg")
    readonly property url repeat: Qt.resolvedUrl("icons/repeat.svg")
    readonly property url repeatOne: Qt.resolvedUrl("icons/repeatOne.svg")
    readonly property url queue: Qt.resolvedUrl("icons/queue.svg")
    readonly property url more: Qt.resolvedUrl("icons/more.svg")
    readonly property url volume: Qt.resolvedUrl("icons/volume.svg")
    readonly property url volumeOff: Qt.resolvedUrl("icons/volumeOff.svg")
}

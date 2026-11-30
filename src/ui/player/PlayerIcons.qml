pragma Singleton
import QtQuick

// The player's own icons (white, 24×24 viewBox).
QtObject {
    readonly property url pause: Qt.resolvedUrl("icons/pause.svg")
    readonly property url replay: Qt.resolvedUrl("icons/replay.svg")
    readonly property url forward: Qt.resolvedUrl("icons/forward.svg")
    readonly property url next: Qt.resolvedUrl("icons/next.svg")
    readonly property url previous: Qt.resolvedUrl("icons/previous.svg")
    readonly property url subtitles: Qt.resolvedUrl("icons/subtitles.svg")
    readonly property url audio: Qt.resolvedUrl("icons/audio.svg")
    readonly property url fullscreen: Qt.resolvedUrl("icons/fullscreen.svg")
    readonly property url fullscreenExit: Qt.resolvedUrl("icons/fullscreenExit.svg")
    readonly property url tune: Qt.resolvedUrl("icons/tune.svg")
    readonly property url episodes: Qt.resolvedUrl("icons/episodes.svg")
    readonly property url chapters: Qt.resolvedUrl("icons/chapters.svg")
    readonly property url segments: Qt.resolvedUrl("icons/segments.svg")
    readonly property url speed: Qt.resolvedUrl("icons/speed.svg")
    // The speedometer's rim alone: the speed is written inside it.
    readonly property url speedGauge: Qt.resolvedUrl("icons/speedGauge.svg")
    readonly property url pip: Qt.resolvedUrl("icons/pip.svg")
    readonly property url volume: Qt.resolvedUrl("icons/volume.svg")
    readonly property url volumeOff: Qt.resolvedUrl("icons/volumeOff.svg")
}

pragma Singleton
import QtQuick

// The player's own icons (Keyline, light, 24×24 viewBox, each with a dark
// twin in icons-dark/ for a light button). Play, pause and skip are the
// filled glyphs.
QtObject {
    readonly property url play: Qt.resolvedUrl("icons/play.svg")
    readonly property url pause: Qt.resolvedUrl("icons/pause.svg")
    readonly property url next: Qt.resolvedUrl("icons/next.svg")
    readonly property url previous: Qt.resolvedUrl("icons/previous.svg")
    readonly property url subtitles: Qt.resolvedUrl("icons/subtitles.svg")
    readonly property url audio: Qt.resolvedUrl("icons/audio.svg")
    readonly property url fullscreen: Qt.resolvedUrl("icons/fullscreen.svg")
    readonly property url fullscreenExit: Qt.resolvedUrl("icons/fullscreenExit.svg")
    readonly property url tune: Qt.resolvedUrl("icons/tune.svg")
    readonly property url episodes: Qt.resolvedUrl("icons/episodes.svg")
    readonly property url chapters: Qt.resolvedUrl("icons/chapters.svg")
    // The step back and forward: a round arrow, the seconds written inside.
    readonly property url stepBack: Qt.resolvedUrl("icons/stepBack.svg")
    readonly property url stepForward: Qt.resolvedUrl("icons/stepForward.svg")
    readonly property url speed: Qt.resolvedUrl("icons/speed.svg")
    readonly property url pip: Qt.resolvedUrl("icons/pip.svg")
    readonly property url volume: Qt.resolvedUrl("icons/volume.svg")
    readonly property url volumeOff: Qt.resolvedUrl("icons/volumeOff.svg")
    readonly property url pipExit: Qt.resolvedUrl("icons/pipExit.svg")
    readonly property url quality: Qt.resolvedUrl("icons/quality.svg")
    readonly property url subtitleStyle: Qt.resolvedUrl("icons/subtitleStyle.svg")
    readonly property url audioDelay: Qt.resolvedUrl("icons/audioDelay.svg")
    readonly property url skipIntro: Qt.resolvedUrl("icons/skipIntro.svg")
    readonly property url stats: Qt.resolvedUrl("icons/stats.svg")
}

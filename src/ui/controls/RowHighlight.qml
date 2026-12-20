import QtQuick
import Jfd.Ui.Theme

// The focus of a row in a list or menu: an accent fill with a bar at the
// start. Buttons, fields and cards show the ring (FocusFrame) instead;
// these are the only two focus styles. Put it as the row's background (or
// inside it) and bind `lit` to the row's keyboard or gamepad focus.
Rectangle {
    id: highlight
    // Colours of the nearest colour scope (the video player has its own).
    readonly property var colors: Theme.colorsFor(highlight)
    property bool lit: false
    property bool pressed: false
    // The fill when not lit: hover, for example.
    property color restColor: "transparent"
    // How strong the lit fill is, and its outline: a selected row (chosen
    // with the mouse) is a softer version of the focused one.
    property real litAlpha: 0.28
    property bool outlined: true

    radius: Theme.radius
    color: pressed ? Qt.alpha(colors.accent, 0.42) : lit ? Qt.alpha(colors.accent, litAlpha) : restColor
    border.width: lit && outlined ? 1 : 0
    border.color: Qt.alpha(colors.accent, 0.7)

    Rectangle {
        objectName: "rowHighlightBar"
        visible: highlight.lit || highlight.pressed
        x: 0
        anchors.verticalCenter: parent.verticalCenter
        width: 3
        height: Math.max(0, parent.height - 2 * Theme.spacingSmall)
        radius: 1.5
        color: highlight.colors.accent
    }
}

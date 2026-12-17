import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme

// An on/off switch. Space and Enter toggle it.
T.Switch {
    id: control
    // Colours of the nearest colour scope (the video player has its own).
    readonly property var colors: Theme.colorsFor(control)

    // As a click: the switch flips and says so (toggled).
    function flip() {
        control.toggle()
        control.toggled()
    }
    Keys.onReturnPressed: flip()
    Keys.onEnterPressed: flip()

    implicitWidth: Theme.tvMode ? Theme.minHitSize : 44
    implicitHeight: Theme.controlHeight
    focusPolicy: Qt.StrongFocus
    padding: 0

    indicator: Rectangle {
        x: control.leftPadding
        anchors.verticalCenter: parent.verticalCenter
        width: 44
        height: 24
        radius: height / 2
        // Off: a grey of the text colour, seen on a highlighted row too.
        color: control.checked ? colors.accent : Qt.alpha(colors.text, 0.28)
        opacity: control.enabled ? 1 : 0.45
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }

        Rectangle {
            x: control.checked ? parent.width - width - 3 : 3
            anchors.verticalCenter: parent.verticalCenter
            width: 18
            height: 18
            radius: 9
            // White in every theme: a dark knob reads as "off".
            color: "#ffffff"
            Behavior on x { NumberAnimation { duration: Theme.durationFast; easing.type: Theme.easing } }
        }

        FocusFrame { shown: control.visualFocus; radius: height / 2 + Theme.focusRingWidth }
    }

    contentItem: Item {}
}

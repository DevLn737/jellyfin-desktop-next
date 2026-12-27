import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme

// A square button with only an icon that shows an on/off state (favorite,
// watched): a hairline edge when off, filled with the accent when on (as the
// quick buttons on the cards). `round` makes it a circle (beside a pill
// button).
// `toolTipText` is also the accessible name; `on` is the state to show (the
// owner flips it when the action has been done).
T.Button {
    id: control
    readonly property var colors: Theme.colorsFor(control)

    property url iconSource
    property string toolTipText
    property bool on: false
    property bool round: false

    implicitWidth: Theme.controlHeight
    implicitHeight: Theme.controlHeight
    focusPolicy: Qt.StrongFocus
    Accessible.name: toolTipText
    Accessible.role: Accessible.CheckBox
    Accessible.checkable: true
    Accessible.checked: on

    Keys.onReturnPressed: control.clicked()
    Keys.onEnterPressed: control.clicked()

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            source: control.iconSource
            size: Theme.iconSize - 2
            color: control.on ? colors.accentText : colors.text
            opacity: control.enabled ? 1 : 0.45
        }
    }

    background: Rectangle {
        radius: control.round ? width / 2 : Theme.radius
        color: control.on ? (control.down || control.hovered ? colors.accentHover : colors.accent)
             : control.down || control.hovered ? colors.surfaceHover : colors.surfaceRaised
        border.width: control.on ? 0 : 1
        border.color: colors.glassBorder !== undefined ? colors.glassBorder : colors.border
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }

        FocusFrame { shown: control.visualFocus; radius: control.round ? width / 2 + Theme.focusRingWidth : Theme.radius + Theme.focusRingWidth }
    }

    ToolTipLabel {
        text: control.toolTipText
        shown: control.hovered && !control.down && control.toolTipText.length > 0
    }
}

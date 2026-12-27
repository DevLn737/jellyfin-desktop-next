import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme

// A round button with only an icon. `toolTipText` is also the accessible name.
// `square` draws it as a square with a hairline edge instead (a page's top
// bar); `filled` keeps it round but gives it that fill and edge (beside a
// pill button).
T.Button {
    id: control
    // Colours of the nearest colour scope (the video player has its own).
    readonly property var colors: Theme.colorsFor(control)

    property url iconSource
    property string toolTipText
    // Hides the tooltip, for example while the menu the button opened shows.
    property bool toolTipSuppressed: false
    property bool square: false
    property bool filled: false
    // A mode that is on (shuffle, repeat): a tint of the accent behind the
    // icon and a dot under it, so the state does not rest on brightness alone.
    property bool active: false
    // The main control of a row (play): a filled circle in the text colour
    // (light on the dark themes), the icon in the page's.
    property bool primary: false
    property int iconSize: Theme.iconSize

    implicitWidth: Theme.controlHeight
    implicitHeight: Theme.controlHeight
    focusPolicy: Qt.StrongFocus
    Accessible.name: toolTipText

    Keys.onReturnPressed: control.clicked()
    Keys.onEnterPressed: control.clicked()

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            source: control.iconSource
            size: control.iconSize
            color: control.primary ? colors.background : colors.text
            opacity: control.enabled ? 1 : 0.45
        }
        Rectangle {
            objectName: "activeDot"
            visible: control.active && !control.primary
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 2
            width: 4
            height: 4
            radius: 2
            color: colors.accent
        }
    }

    background: Rectangle {
        radius: control.square ? Theme.radius : width / 2
        color: control.primary ? (control.down ? Qt.darker(colors.text, 1.12) : control.hovered ? Qt.lighter(colors.text, 1.06) : colors.text)
             : control.active ? Qt.alpha(colors.accent, control.hovered ? 0.34 : 0.24)
             : control.down || control.hovered || control.highlighted ? colors.surfaceHover
             : control.square || control.filled ? colors.surfaceRaised : "transparent"
        opacity: control.primary && !control.enabled ? 0.4 : 1
        border.width: control.square || control.filled ? 1 : 0
        border.color: colors.glassBorder !== undefined ? colors.glassBorder : colors.border
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }

        FocusFrame { shown: control.visualFocus; radius: control.square ? Theme.radius + Theme.focusRingWidth : width / 2 }
    }

    ToolTipLabel {
        text: control.toolTipText
        shown: control.hovered && !control.down && !control.toolTipSuppressed && control.toolTipText.length > 0
    }
}

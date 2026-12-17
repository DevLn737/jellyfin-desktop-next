import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls

// The player bar's speed button. For the speeds the speed menu offers it is
// the dial with the speed drawn in it ("1.25×"), as narrow as the icon
// buttons around it; any other speed (one a room set) stands beside the
// plain dial in the bar's own type size.
T.Button {
    id: control
    readonly property var colors: Theme.colorsFor(control)

    property string toolTipText
    property bool changed: false
    property url iconSource
    // The dial with the speed in it; empty for a speed it has no drawing for.
    property url valueIconSource
    readonly property bool written: valueIconSource.toString().length === 0 && changed
    // Hides the tooltip while the speed menu shows.
    property bool toolTipSuppressed: false

    implicitWidth: written ? Math.max(Theme.controlHeight, contentItem.implicitWidth + leftPadding + rightPadding)
                           : Theme.controlHeight
    implicitHeight: Theme.controlHeight
    leftPadding: written ? Theme.spacingSmall + 2 : 0
    rightPadding: written ? Theme.spacing - 2 : 0
    focusPolicy: Qt.StrongFocus
    Accessible.name: text.length > 0 ? toolTipText + " " + text : toolTipText

    Keys.onReturnPressed: control.clicked()
    Keys.onEnterPressed: control.clicked()

    contentItem: Item {
        implicitWidth: row.implicitWidth
        Row {
            id: row
            anchors.centerIn: parent
            spacing: Theme.spacingTiny
            Icon {
                objectName: "speedIcon"
                anchors.verticalCenter: parent.verticalCenter
                source: control.written ? control.iconSource : control.valueIconSource
                // The speed in the drawing needs the room.
                size: control.written ? Theme.iconSize : Theme.iconSize + 6
            }
            Text {
                objectName: "speedValue"
                anchors.verticalCenter: parent.verticalCenter
                visible: control.written
                text: control.text
                color: control.colors.text
                font.pixelSize: Theme.fontSizeBody
                font.weight: Theme.fontWeightBold
                font.features: { "tnum": 1 }
            }
        }
    }

    background: Rectangle {
        radius: height / 2
        color: control.down || control.hovered || control.highlighted ? control.colors.surfaceHover : "transparent"
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }
        FocusFrame { shown: control.visualFocus; radius: height / 2 }
    }

    ToolTipLabel {
        text: control.text.length > 0 ? control.toolTipText + " " + control.text : control.toolTipText
        shown: control.hovered && !control.down && !control.toolTipSuppressed && control.toolTipText.length > 0
    }
}

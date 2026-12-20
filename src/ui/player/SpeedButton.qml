import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls

// The player bar's speed button: the plain dial at 1×, any other speed
// written beside it in the bar's own type size ("1.25×"), so a changed
// speed reads at a glance.
T.Button {
    id: control
    readonly property var colors: Theme.colorsFor(control)

    property string toolTipText
    property bool changed: false
    property url iconSource
    readonly property bool written: changed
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
                source: control.iconSource
                size: Theme.iconSize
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

import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls

// The player bar's speed button. At normal speed it is the speed dial alone,
// as small as the icon buttons around it; at another speed the speed itself
// ("1.25×") stands beside the dial in the bar's own type size.
T.Button {
    id: control
    readonly property var colors: Theme.colorsFor(control)

    property string toolTipText
    property bool changed: false
    property url iconSource
    // Hides the tooltip while the speed menu shows.
    property bool toolTipSuppressed: false

    implicitWidth: changed ? Math.max(Theme.controlHeight, contentItem.implicitWidth + leftPadding + rightPadding)
                           : Theme.controlHeight
    implicitHeight: Theme.controlHeight
    leftPadding: changed ? Theme.spacingSmall + 2 : 0
    rightPadding: changed ? Theme.spacing - 2 : 0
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
                anchors.verticalCenter: parent.verticalCenter
                source: control.iconSource
            }
            Text {
                objectName: "speedValue"
                anchors.verticalCenter: parent.verticalCenter
                visible: control.changed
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

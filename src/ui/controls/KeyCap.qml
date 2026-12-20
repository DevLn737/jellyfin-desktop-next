import QtQuick
import Jfd.Ui.Theme

// A keyboard key or gamepad button named beside an action ("I", "Ctrl K",
// "LB"): a small outlined chip, never mistaken for a value.
Rectangle {
    id: cap
    readonly property var colors: Theme.colorsFor(cap)
    property alias text: capText.text

    implicitWidth: Math.max(implicitHeight, capText.implicitWidth + 12)
    implicitHeight: capText.implicitHeight + 4
    radius: 5
    color: "transparent"
    border.width: 1
    border.color: colors.glassBorder !== undefined ? colors.glassBorder : colors.border

    Text {
        id: capText
        anchors.centerIn: parent
        color: cap.colors.textSecondary
        font.pixelSize: Theme.fontSizeSmall
        font.weight: Theme.fontWeightBold
    }
}

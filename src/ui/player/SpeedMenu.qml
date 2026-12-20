pragma ComponentBehavior: Bound

import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls

// The speed button's own menu: the speeds in a column, a check on the one
// in use. A choice applies at once (in a room, for everyone: the session
// asks the group) and closes the menu.
Rectangle {
    id: menu

    property real rate: 1
    property var speeds: [0.5, 0.75, 1, 1.25, 1.5, 1.75, 2]

    signal chosen(real rate)

    // Keys, TV mode or a gamepad: the speed in use first.
    function focusFirst() {
        for (let i = 0; i < rows.count; ++i) {
            const row = rows.itemAt(i)
            if (row && row.selected) {
                row.forceActiveFocus(Qt.TabFocusReason)
                return
            }
        }
        if (rows.count > 0) rows.itemAt(0).forceActiveFocus(Qt.TabFocusReason)
    }

    objectName: "speedMenu"
    width: 160
    height: column.implicitHeight + 2 * Theme.spacingSmall
    radius: Theme.radiusLarge
    color: Overlay.surface
    border.color: Overlay.border

    Column {
        id: column
        anchors.fill: parent
        anchors.margins: Theme.spacingSmall
        spacing: 2
        Repeater {
            id: rows
            model: menu.speeds
            ListItem {
                required property real modelData
                readonly property bool selected: Math.abs(menu.rate - modelData) < 0.001
                objectName: "speed" + modelData
                width: column.width
                // The settings menu's row height.
                implicitHeight: Theme.controlHeight + Theme.spacingTiny
                text: Theme.speedText(modelData)
                iconSource: selected ? Icons.check : ""
                reserveIcon: true
                highlighted: selected
                onClicked: menu.chosen(modelData)
            }
        }
    }
}

import QtQuick
import Jfd.Ui.Theme

// The mark of the track playing now, in its row's number column: three
// accent bars that bounce while it plays and stand still while it is
// paused.
Item {
    id: bars

    property bool playing: false
    property color color: Theme.accent

    implicitWidth: 14
    implicitHeight: 14

    Row {
        anchors.centerIn: parent
        height: bars.height
        spacing: 2
        Repeater {
            // The bars' heights at rest (a share of the item's height).
            model: [0.55, 1.0, 0.75]
            Rectangle {
                id: bar
                required property real modelData
                required property int index
                property real level: modelData
                y: bars.height - height
                width: Math.max(2, Math.round((bars.width - 4) / 3))
                height: Math.max(2, Math.round(bars.height * level))
                radius: 1
                color: bars.color

                SequentialAnimation on level {
                    running: bars.playing && bars.visible
                    loops: Animation.Infinite
                    // Each bar its own pace, so they do not move as one.
                    NumberAnimation { to: 0.25; duration: 300 + bar.index * 70; easing.type: Easing.InOutSine }
                    NumberAnimation { to: 1.0; duration: 260 + bar.index * 90; easing.type: Easing.InOutSine }
                    NumberAnimation { to: bar.modelData; duration: 220 + bar.index * 50; easing.type: Easing.InOutSine }
                    onRunningChanged: if (!running) bar.level = bar.modelData
                }
            }
        }
    }
}

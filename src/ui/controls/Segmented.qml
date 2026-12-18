import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme

// A row of choices, one of them chosen: a filter (the watched state) or
// tabs (a person's films and series, the downloads' queue and files).
// `model` is a list of { value, label }, each may add `count` (a number
// after the label, in a quieter colour) and `name` (its objectName);
// `activated(value)` says which was pressed. The one component for tabs
// and view switches across the app.
FocusScope {
    id: segmented
    property var model: []
    property var currentValue
    readonly property int currentIndex: {
        for (let i = 0; i < model.length; ++i)
            if (model[i].value === currentValue) return i
        return -1
    }
    signal activated(var value)

    implicitWidth: segmentRow.implicitWidth + 2 * frame.padding
    implicitHeight: Theme.controlHeight
    activeFocusOnTab: true

    Rectangle {
        id: frame
        readonly property int padding: 3
        anchors.fill: parent
        radius: Theme.radius + 2
        color: Qt.alpha(Theme.text, 0.04)
        border.width: 1
        border.color: Theme.glassBorder
    }
    function focusSegment(index) {
        const item = segmentRepeater.itemAt(index)
        if (item) item.forceActiveFocus(Qt.TabFocusReason)
        return item !== null
    }

    Row {
        id: segmentRow
        x: frame.padding
        y: frame.padding
        spacing: 2
        Repeater {
            id: segmentRepeater
            model: segmented.model
            T.AbstractButton {
                id: segment
                required property var modelData
                required property int index
                readonly property bool chosen: index === segmented.currentIndex
                objectName: modelData.name !== undefined ? modelData.name : segmented.objectName + "_" + index
                // Shared out evenly when the control is wider than its
                // labels (the filters panel).
                width: Math.max(implicitWidth, (segmented.width - 2 * frame.padding - (segmented.model.length - 1) * segmentRow.spacing) / segmented.model.length)
                implicitWidth: segmentContent.implicitWidth + 2 * Theme.spacing
                height: segmented.height - 2 * frame.padding
                focus: chosen
                focusPolicy: Qt.StrongFocus
                hoverEnabled: true
                Accessible.role: Accessible.RadioButton
                Accessible.checked: chosen
                Accessible.name: modelData.label
                // Left and Right walk the segments; past the ends they go on
                // to whatever is beside the control.
                Keys.onLeftPressed: (event) => { event.accepted = segmented.focusSegment(index - 1) }
                Keys.onRightPressed: (event) => { event.accepted = segmented.focusSegment(index + 1) }
                Keys.onReturnPressed: segment.clicked()
                Keys.onEnterPressed: segment.clicked()
                onClicked: segmented.activated(modelData.value)
                readonly property bool hasCount: modelData.count !== undefined && String(modelData.count).length > 0
                contentItem: Item {
                    implicitWidth: segmentContent.implicitWidth
                    Row {
                        id: segmentContent
                        anchors.centerIn: parent
                        spacing: Theme.spacingSmall
                        Text {
                            id: segmentText
                            anchors.verticalCenter: parent.verticalCenter
                            text: segment.modelData.label
                            color: segment.chosen || segment.hovered ? Theme.text : Theme.textSecondary
                            font.pixelSize: Theme.fontSizeBody
                            font.weight: Theme.fontWeightBold
                        }
                        Text {
                            id: countText
                            objectName: segmented.objectName + "Count_" + segment.index
                            anchors.verticalCenter: parent.verticalCenter
                            visible: segment.hasCount
                            text: segment.hasCount ? String(segment.modelData.count) : ""
                            color: Theme.textDisabled
                            font.pixelSize: Theme.fontSizeSmall
                            font.weight: Theme.fontWeightBold
                        }
                    }
                }
                background: Rectangle {
                    radius: Theme.radius
                    color: segment.chosen ? Qt.alpha(Theme.text, 0.12)
                         : segment.hovered ? Qt.alpha(Theme.text, 0.05) : "transparent"
                    FocusFrame { shown: segment.visualFocus; inset: 0 }
                }
            }
        }
    }
}

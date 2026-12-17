import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme

// A row in a vertical list: optional icon, title, subtitle and text on the
// right (an episode, a group member, a server).
T.ItemDelegate {
    id: item
    // Colours of the nearest colour scope (the video player has its own).
    readonly property var colors: Theme.colorsFor(item)

    property string subtitle
    property string trailingText
    // A check on the right (the chosen entry of a menu).
    property bool checkMark: false
    property url iconSource
    // Keeps the icon's room without an icon, so rows of a list where only
    // some have one (the playing episode's check) line up.
    property bool reserveIcon: false
    // A title too long for the row takes more lines instead of being cut.
    property bool wrapText: false
    readonly property bool iconShown: iconSource.toString().length > 0 || reserveIcon

    implicitWidth: 400
    implicitHeight: Math.max(Theme.controlHeight + Theme.spacingSmall, content.implicitHeight + 2 * Theme.spacingSmall)
    leftPadding: Theme.spacing
    rightPadding: Theme.spacing
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.name: text

    Keys.onReturnPressed: item.clicked()
    Keys.onEnterPressed: item.clicked()

    contentItem: Item {
        implicitHeight: content.implicitHeight

        Row {
            id: content
            anchors.left: parent.left
            anchors.right: trailing.left
            anchors.rightMargin: Theme.spacing
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.spacing

            Icon {
                visible: item.iconShown
                source: item.iconSource
                anchors.verticalCenter: parent.verticalCenter
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: content.width - (item.iconShown ? Theme.iconSize + content.spacing : 0)
                Text {
                    width: parent.width
                    text: item.text
                    color: item.enabled ? colors.text : colors.textDisabled
                    font.pixelSize: Theme.fontSizeBody
                    wrapMode: item.wrapText ? Text.Wrap : Text.NoWrap
                    elide: item.wrapText ? Text.ElideNone : Text.ElideRight
                }
                Text {
                    width: parent.width
                    visible: item.subtitle.length > 0
                    text: item.subtitle
                    color: colors.textSecondary
                    font.pixelSize: Theme.fontSizeSmall
                    elide: Text.ElideRight
                }
            }
        }
        Row {
            id: trailing
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.spacingSmall
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: text.length > 0
                text: item.trailingText
                color: colors.textSecondary
                font.pixelSize: Theme.fontSizeSmall
            }
            Icon {
                objectName: "checkMark"
                anchors.verticalCenter: parent.verticalCenter
                visible: item.checkMark
                source: Icons.check
                size: Theme.tvMode ? 28 : 18
                color: colors.text
            }
        }
    }

    background: Rectangle {
        radius: Theme.radius
        color: item.down ? colors.surfaceHover : item.hovered || item.highlighted ? colors.surfaceRaised : "transparent"
        FocusFrame { shown: item.visualFocus; inset: 0 }
    }
}

import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme

// A text button, optionally with an icon. `primary` is the main action of a
// screen (filled with the accent colour). Enter and Space activate it.
T.Button {
    id: control
    // Colours of the nearest colour scope (the video player has its own).
    readonly property var colors: Theme.colorsFor(control)

    property bool primary: false
    // A primary button that deletes or ends something: the error colour.
    property bool destructive: false
    // The error colour as a fill under white text: darkened when it is too
    // light for that (the dark palettes' error is a light red).
    readonly property color dangerFill: {
        const linear = (c) => c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4)
        const e = colors.error
        const luminance = 0.2126 * linear(e.r) + 0.7152 * linear(e.g) + 0.0722 * linear(e.b)
        return luminance > 0.18 ? Qt.darker(e, 1.25) : e
    }
    // The main action's colours: the palette's own (a pale button in the
    // "Depth" look), otherwise the accent; red when destructive.
    readonly property color primaryFill: destructive ? dangerFill
        : colors.primary !== undefined ? colors.primary : colors.accent
    readonly property color primaryHoverFill: destructive ? Qt.lighter(dangerFill, 1.12)
        : colors.primary !== undefined ? Qt.darker(colors.primary, 1.1) : colors.accentHover
    readonly property color primaryOn: destructive ? "#ffffff"
        : colors.primaryText !== undefined ? colors.primaryText : colors.accentText
    property url iconSource
    // A quieter second part after the label ("Play  S1:E3"): what the
    // action applies to, in the label's colour but lighter and dimmer, so
    // the verb leads and the details follow.
    property string detail: ""
    // Fully rounded ends (the main action of a page's header).
    property bool pill: false
    // Label colour of a plain (non-primary) button: a destructive one keeps
    // its red in the text instead of a red fill (quiet but clear).
    readonly property color labelColor: destructive && !primary ? colors.error : colors.text
    // A plain button's fill: a tone lighter than a text field's (which also
    // has a border), so a form's button never reads as one more field.
    readonly property color secondaryFill: Qt.tint(colors.surfaceRaised, Qt.alpha(colors.text, 0.07))
    // The part already watched, as a line along the bottom edge (0 to 1);
    // below 0 there is none.
    property real progress: -1

    implicitWidth: Math.max(implicitBackgroundWidth, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Theme.controlHeight
    leftPadding: Theme.spacingLarge
    rightPadding: Theme.spacingLarge
    spacing: Theme.spacingSmall
    focusPolicy: Qt.StrongFocus
    font.pixelSize: Theme.fontSizeBody
    font.weight: Theme.fontWeightBold

    Keys.onReturnPressed: control.clicked()
    Keys.onEnterPressed: control.clicked()

    // Icon and text centred: a button wider than its label (a minimum
    // width, a full-width form button) keeps the label in its middle.
    // The row's width comes from its children and the label's width from
    // this box, never from the row itself: a loop there laid the row out
    // before its label had a width, so the label started at the centre.
    contentItem: Item {
        id: contentBox
        // From the natural sizes: the row's own width follows the label's
        // width, which follows this box.
        implicitWidth: (buttonIcon.visible ? buttonIcon.width + contentRow.spacing : 0) + buttonLabel.implicitWidth
            + detailWidth
        // The room the detail takes, its gap included (0 without one).
        readonly property real detailWidth: buttonDetail.visible ? buttonDetail.implicitWidth + contentRow.spacing : 0
        implicitHeight: Math.max(buttonIcon.visible ? buttonIcon.height : 0, buttonLabel.implicitHeight)
        opacity: control.enabled ? 1 : 0.45

        Row {
            id: contentRow
            anchors.centerIn: parent
            spacing: control.spacing

            Icon {
                id: buttonIcon
                visible: control.iconSource.toString().length > 0
                source: control.iconSource
                color: control.primary && control.enabled ? control.primaryOn : control.labelColor
                size: Theme.iconSize - 2  // 20 px: thin Keyline lines blur below
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                id: buttonLabel
                objectName: "buttonLabel"
                text: control.text
                font: control.font
                color: control.primary && control.enabled ? control.primaryOn : control.labelColor
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, Math.min(implicitWidth, contentBox.width - contentBox.detailWidth - (buttonIcon.visible ? buttonIcon.width + contentRow.spacing : 0)))
                elide: Text.ElideRight
            }
            Text {
                id: buttonDetail
                objectName: "buttonDetail"
                visible: control.detail.length > 0
                text: control.detail
                font.family: control.font.family
                font.pixelSize: control.font.pixelSize
                font.weight: Theme.fontWeightNormal
                color: buttonLabel.color
                opacity: 0.72
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    background: Rectangle {
        implicitWidth: 96
        radius: control.pill ? height / 2 : Theme.radius
        // A main action that cannot be done yet is plain, not the accent.
        color: control.primary && !control.enabled ? colors.surfaceRaised
            : control.primary
            ? (control.down || control.hovered ? control.primaryHoverFill : control.primaryFill)
            : (control.down || control.hovered || control.highlighted ? Qt.tint(colors.surfaceHover, Qt.alpha(colors.text, 0.07)) : control.secondaryFill)
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }

        Rectangle {
            objectName: "buttonProgress"
            visible: control.progress >= 0
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            // A pill's bar stays clear of its round ends.
            anchors.bottomMargin: control.pill ? 4 : 0
            anchors.leftMargin: control.pill ? parent.radius : parent.radius / 2
            width: (parent.width - 2 * anchors.leftMargin) * Math.max(0, Math.min(1, control.progress))
            height: 3
            radius: 1.5
            color: colors.progress
        }

        FocusFrame { shown: control.visualFocus; radius: parent.radius + Theme.focusRingWidth }
    }
}

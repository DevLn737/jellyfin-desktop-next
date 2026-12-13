import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme

// A modal question or message. `acceptText` is the primary button;
// `rejectText` (empty for none) closes it. Esc rejects. `destructive`
// (delete, sign out) paints the primary button in the error colour and
// starts the focus on Cancel, so a second press of Enter or A keeps things.
T.Dialog {
    id: dialog
    // Colours of the nearest colour scope (the video player has its own).
    readonly property var colors: Theme.colorsFor(dialog)

    property string text
    property string acceptText: qsTr("OK")
    property string rejectText: qsTr("Cancel")
    property bool destructive: false
    // A destructive question starts on Cancel (when there is one).
    readonly property bool cancelFirst: destructive && rejectText.length > 0
    // False greys out the primary button (nothing to accept yet).
    property bool acceptEnabled: true

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    width: Math.min(460, parent ? parent.width - 2 * Theme.spacingHuge : 460)
    padding: Theme.spacingLarge
    topPadding: Theme.spacingLarge
    spacing: 0
    // A templated Dialog has no height of its own (ChoiceBox's popup has
    // the same trap): without this it is 0 high, the background collapses
    // and the footer lands above the header.
    // The plain text takes no room when there is none (the title is the
    // whole question).
    readonly property real contentShown: contentItem && contentItem.objectName === "dialogText" && text.length === 0
        ? 0 : implicitContentHeight
    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding,
                            implicitHeaderWidth, implicitFooterWidth)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             contentShown + topPadding + bottomPadding
                             + (header && header.visible ? implicitHeaderHeight + spacing : 0)
                             + (footer && footer.visible ? implicitFooterHeight + spacing : 0))
    closePolicy: T.Popup.CloseOnEscape

    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durationFast } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.durationFast } }

    background: Item {
        // The shadow: a few widening, fainter outlines under the panel
        // (as PopupMenu's), so the dialog stands off the page.
        Repeater {
            model: 3
            Rectangle {
                required property int index
                x: -(index + 1) * 3
                y: -(index + 1) * 3 + Theme.shadowOffset
                width: parent.width + (index + 1) * 6
                height: parent.height + (index + 1) * 6
                radius: Theme.radiusLarge + (index + 1) * 3
                color: Qt.alpha(Theme.shadowColor, 0.18 - index * 0.05)
            }
        }
        Rectangle {
            objectName: "dialogPanel"
            anchors.fill: parent
            radius: Theme.radiusLarge
            color: colors.surface
            border.color: colors.border
        }
    }

    T.Overlay.modal: Rectangle { color: colors.scrim }

    header: Heading {
        text: dialog.title
        visible: dialog.title.length > 0
        leftPadding: Theme.spacingLarge
        rightPadding: Theme.spacingLarge
        topPadding: Theme.spacingLarge
        font.pixelSize: Theme.fontSizeLarge
    }

    contentItem: Text {
        objectName: "dialogText"
        text: dialog.text
        color: colors.textSecondary
        font.pixelSize: Theme.fontSizeBody
        wrapMode: Text.Wrap
    }

    footer: Item {
        implicitHeight: buttons.implicitHeight + Theme.spacingLarge
        Row {
            id: buttons
            anchors.right: parent.right
            anchors.rightMargin: Theme.spacingLarge
            spacing: Theme.spacingSmall

            ActionButton {
                id: rejectButton
                objectName: "dialogReject"
                visible: dialog.rejectText.length > 0
                text: dialog.rejectText
                focus: dialog.cancelFirst
                // Arrows (and a gamepad's d-pad) move between the buttons.
                KeyNavigation.right: acceptButton
                onClicked: dialog.reject()
            }
            ActionButton {
                id: acceptButton
                text: dialog.acceptText
                objectName: "dialogAccept"
                primary: true
                destructive: dialog.destructive
                focus: !dialog.cancelFirst
                KeyNavigation.left: rejectButton.visible ? rejectButton : null
                enabled: dialog.acceptEnabled
                onClicked: dialog.accept()
            }
        }
    }

    // The starting button shows its focus ring, however the dialog was
    // opened: Enter (or A) presses it. An item that already has the focus
    // keeps its old reason, so it lets go first.
    function focusButton(button) {
        if (button.activeFocus)
            button.focus = false
        button.forceActiveFocus(Qt.TabFocusReason)
    }
    onOpened: focusButton(cancelFirst ? rejectButton : acceptButton)
    // Ready to accept after all (an answer came): the primary button takes
    // the focus, unless the user is in the dialog's own controls or the
    // question is destructive.
    onAcceptEnabledChanged: {
        if (acceptEnabled && opened && !cancelFirst && !(contentItem && contentItem.activeFocus))
            focusButton(acceptButton)
    }
}

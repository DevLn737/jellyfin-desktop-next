import QtQuick
import Jfd.Ui.Theme

// A titled horizontal row of cards ("Continue watching", "Latest movies").
// Scrolls with Shift + wheel, drag, and Left/Right when focused; the plain
// wheel scrolls the page. The
// delegate is usually a PosterCard bound to the model's roles.
//
// With canShowAll, one "Show all": beside the title for the mouse, or, when
// a gamepad or the TV mode drives the focus, a button after the last card.
// Right from the last card reaches whichever is shown, Left goes back. The
// scroll arrows stay for the pointer: Left and Right along the cards scroll
// the row already.
FocusScope {
    id: row

    property string title
    property alias model: list.model
    property alias delegate: list.delegate
    property alias count: list.count
    property alias currentIndex: list.currentIndex
    readonly property alias view: list
    // Height of the tallest card; set it so the row does not resize while
    // images load.
    property int cardHeight: Math.round(Theme.posterWidth / Theme.posterAspect) + Theme.cardCaptionHeight
    // A "Show all" link beside the title and after the last card.
    property bool canShowAll: false
    signal showAllClicked()
    // Where "Show all" is: after the cards when the focus is driven.
    readonly property bool showAllAtEnd: canShowAll && Theme.focusDriven

    function backToCards() {
        list.positionViewAtEnd()
        if (list.currentItem) list.currentItem.forceActiveFocus(Qt.TabFocusReason)
    }

    // Scrolls by about a page (the arrows beside the title).
    function page(direction) {
        const target = Math.max(list.originX, Math.min(list.originX + list.contentWidth - list.width,
                                                     list.contentX + direction * list.width * 0.85))
        scroll.to = target
        scroll.restart()
    }

    implicitWidth: 800
    implicitHeight: header.implicitHeight + Theme.spacingSmall + cardHeight
    activeFocusOnTab: true

    Item {
        id: header
        objectName: "cardRowHeader"
        visible: row.title.length > 0
        width: parent.width
        implicitHeight: Math.max(title.implicitHeight, tools.height)

        SectionHeader {
            id: title
            anchors.left: parent.left
            anchors.right: tools.left
            anchors.rightMargin: Theme.spacing
            anchors.verticalCenter: parent.verticalCenter
            text: row.title
        }
        // For the pointer: keys move along the cards.
        Row {
            id: tools
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.spacingSmall
            readonly property bool scrolls: list.contentWidth > list.width + 1
            height: scrolls || row.canShowAll ? (Theme.tvMode ? 48 : 34) : 0

            ActionButton {
                id: headerShowAll
                objectName: "cardRowShowAll"
                visible: row.canShowAll && !row.showAllAtEnd
                focusPolicy: Qt.TabFocus
                Keys.onLeftPressed: row.backToCards()
                Keys.onRightPressed: {}
                height: parent.height
                leftPadding: Theme.spacing
                rightPadding: Theme.spacing
                font.pixelSize: Theme.fontSizeSmall + 1
                text: qsTr("Show all")
                onClicked: row.showAllClicked()
            }
            IconButton {
                objectName: "cardRowPrevious"
                visible: tools.scrolls && !Theme.tvMode
                focusPolicy: Qt.NoFocus
                square: true
                width: parent.height
                height: parent.height
                enabled: list.contentX > list.originX + 1
                iconSource: Icons.left
                toolTipText: qsTr("Scroll left")
                onClicked: row.page(-1)
            }
            IconButton {
                objectName: "cardRowNext"
                visible: tools.scrolls && !Theme.tvMode
                focusPolicy: Qt.NoFocus
                square: true
                width: parent.height
                height: parent.height
                enabled: list.contentX + list.width < list.originX + list.contentWidth - 1
                iconSource: Icons.right
                toolTipText: qsTr("Scroll right")
                onClicked: row.page(1)
            }
        }
    }

    NumberAnimation {
        id: scroll
        target: list
        property: "contentX"
        duration: Theme.durationSlow
        easing.type: Theme.easing
    }

    ListView {
        id: list
        anchors.top: header.visible ? header.bottom : parent.top
        anchors.topMargin: header.visible ? Theme.spacingSmall : 0
        width: parent.width
        height: row.cardHeight
        orientation: ListView.Horizontal
        spacing: Theme.spacing
        focus: true
        clip: true
        keyNavigationEnabled: true
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: Theme.durationNormal
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: Theme.spacingHuge
        preferredHighlightEnd: width - Theme.spacingHuge
        cacheBuffer: 2 * Theme.thumbWidth

        // Right from the last card: "Show all".
        Keys.onRightPressed: (event) => {
            const tile = !row.showAllAtEnd ? headerShowAll : list.footerItem ? list.footerItem.tile : null
            if (!row.canShowAll || !tile || list.currentIndex !== list.count - 1) {
                event.accepted = false
                return
            }
            tile.forceActiveFocus(Qt.TabFocusReason)
            list.positionViewAtEnd()
        }

        footer: Item {
            readonly property alias tile: showAllTile
            width: row.showAllAtEnd ? showAllTile.width + Theme.spacing : 0
            height: list.height
            visible: row.showAllAtEnd

            ActionButton {
                id: showAllTile
                objectName: "cardRowShowAllTile"
                x: Theme.spacing
                // Level with the middle of the cards' pictures.
                y: Math.max(0, Math.round((row.cardHeight - Theme.cardCaptionHeight - height) / 2))
                focusPolicy: Qt.TabFocus
                iconSource: Icons.right
                text: qsTr("Show all")
                onClicked: row.showAllClicked()
                // Left: back to the last card; Right: nothing further.
                Keys.onLeftPressed: row.backToCards()
                Keys.onRightPressed: {}
            }
        }

        // A plain vertical wheel belongs to the page (it passes through the
        // row); Shift + wheel scrolls the row sideways. A sideways wheel or
        // touchpad swipe is the list's own.
        WheelHandler {
            orientation: Qt.Vertical
            acceptedModifiers: Qt.ShiftModifier
            target: null
            onWheel: (event) => list.flick(event.angleDelta.y * 8, 0)
        }
    }
}

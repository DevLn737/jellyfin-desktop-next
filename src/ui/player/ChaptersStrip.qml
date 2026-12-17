pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls

// The file's chapters as a strip of cards just above the player's bar: the
// chapter's picture (the server's, else the seek bar's thumbnail at its
// start, else a frame the client took from the video), its name and where
// it starts. The chapter that plays is marked
// and the strip opens on it. `chapters` are PlayerSession chapters
// ({start, name, imageSource}); emits the chosen chapter's start.
Item {
    id: strip

    property var chapters: []
    // The playing position in seconds: marks the current chapter.
    property real position: 0
    // Seconds to a thumbnail map, as PlayerSession.trickplayFrame gives it.
    property var frameAt: null
    // Frames taken from the video, by chapter index (PlayerSession.chapterFrames).
    property var grabbed: []

    signal chosen(real start)

    readonly property int currentIndex: {
        let found = -1
        for (let i = 0; i < chapters.length; ++i)
            if (chapters[i].start <= position) found = i
        return found
    }
    readonly property int cardWidth: Theme.tvMode ? 280 : 208

    function clock(seconds) {
        const total = Math.max(0, Math.floor(seconds))
        const h = Math.floor(total / 3600)
        const m = Math.floor((total % 3600) / 60)
        const s = total % 60
        const pad = (n) => n < 10 ? "0" + n : "" + n
        return h > 0 ? h + ":" + pad(m) + ":" + pad(s) : m + ":" + pad(s)
    }
    // Keys and the gamepad start on the chapter that plays.
    function focusFirst() {
        list.currentIndex = Math.max(0, currentIndex)
        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
        if (list.currentItem) list.currentItem.forceActiveFocus(Qt.TabFocusReason)
    }

    // As wide as its cards, at most the width it is given.
    implicitWidth: list.contentWidth + list.leftMargin + list.rightMargin
    implicitHeight: list.height + 2 * Theme.spacing

    // A dark band behind the cards, so the names read over bright video.
    Rectangle {
        anchors.fill: parent
        radius: Theme.radius
        color: Qt.alpha("#0b0e15", 0.72)
        border.color: Overlay.border
    }

    ListView {
        id: list
        objectName: "chapterStrip"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        leftMargin: Theme.spacing
        rightMargin: Theme.spacing
        height: Math.round(strip.cardWidth * 9 / 16) + Theme.spacingSmall + 2 * Theme.fontSizeBody + 16
        orientation: ListView.Horizontal
        spacing: Theme.spacing
        clip: true
        keyNavigationEnabled: true
        highlightFollowsCurrentItem: false
        boundsBehavior: Flickable.StopAtBounds
        model: strip.chapters
        Component.onCompleted: Qt.callLater(() => {
            // The playing chapter in view, with the one before it.
            list.positionViewAtIndex(Math.max(0, strip.currentIndex - 1), ListView.Beginning)
        })
        SmoothWheel {}

        delegate: T.ItemDelegate {
            id: card
            required property var modelData
            required property int index
            readonly property bool current: index === strip.currentIndex
            readonly property string picture: card.modelData.imageSource || strip.grabbed[card.index] || ""
            readonly property var frame: card.picture.length === 0 && strip.frameAt
                ? strip.frameAt(card.modelData.start) : ({})
            objectName: "chapterCard"
            width: strip.cardWidth
            height: list.height
            padding: 0
            focusPolicy: Qt.StrongFocus
            hoverEnabled: true
            Accessible.name: card.modelData.name || ""
            Keys.onReturnPressed: card.clicked()
            Keys.onEnterPressed: card.clicked()
            onActiveFocusChanged: if (activeFocus) list.currentIndex = index
            onClicked: strip.chosen(card.modelData.start)

            background: Item {}
            contentItem: Column {
                spacing: Theme.spacingSmall

                Rectangle {
                    id: still
                    objectName: "chapterStill"
                    width: card.width
                    height: Math.round(width * 9 / 16)
                    radius: Theme.radius
                    color: Overlay.surfaceRaised
                    clip: true

                    // The server's picture of the chapter, or the frame taken
                    // from the video; fades in when it arrives.
                    Image {
                        id: picture
                        objectName: "chapterPicture"
                        anchors.fill: parent
                        visible: source.toString().length > 0
                        source: card.picture
                        sourceSize.width: still.width * 2
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        opacity: status === Image.Ready ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 180 } }
                    }
                    // Else the seek bar's thumbnail at its start: one tile of
                    // the sheet, scaled to the card.
                    Item {
                        id: tile
                        readonly property real scaleFactor: card.frame.width ? still.width / card.frame.width : 1
                        anchors.fill: parent
                        visible: card.frame.source !== undefined
                        clip: true
                        Image {
                            x: -(card.frame.x || 0) * tile.scaleFactor
                            y: -(card.frame.y || 0) * tile.scaleFactor
                            width: (card.frame.tileWidth || 0) * tile.scaleFactor
                            height: (card.frame.tileHeight || 0) * tile.scaleFactor
                            source: card.frame.source || ""
                            sourceSize: Qt.size(card.frame.tileWidth || 0, card.frame.tileHeight || 0)
                            asynchronous: true
                            smooth: true
                        }
                    }
                    // Nothing to show (yet, or the picture failed): the
                    // chapter's number.
                    Text {
                        objectName: "chapterNumber"
                        anchors.centerIn: parent
                        visible: picture.status !== Image.Ready && card.frame.source === undefined
                        text: (card.index + 1).toString()
                        color: Overlay.textSecondary
                        font.pixelSize: Theme.fontSizeTitle
                        font.weight: Theme.fontWeightBold
                    }
                    // The chapter that plays.
                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.margins: Theme.spacingSmall
                        width: nowText.implicitWidth + 2 * Theme.spacingSmall
                        height: nowText.implicitHeight + 6
                        radius: 6
                        visible: card.current
                        color: Overlay.accent
                        Text {
                            id: nowText
                            anchors.centerIn: parent
                            text: qsTr("Now")
                            color: Overlay.accentText
                            font.pixelSize: Theme.fontSizeSmall
                            font.weight: Theme.fontWeightHeavy
                        }
                    }
                    // Hover and focus: a light ring inside the picture; the
                    // playing one keeps an accent ring.
                    Rectangle {
                        anchors.fill: parent
                        radius: parent.radius
                        color: "transparent"
                        border.width: card.visualFocus || card.hovered || card.current ? 2 : 0
                        border.color: card.visualFocus || card.hovered ? "white" : Overlay.accent
                    }
                }
                Text {
                    objectName: "chapterName"
                    width: card.width
                    text: card.modelData.name || qsTr("Chapter %1").arg(card.index + 1)
                    color: Overlay.text
                    font.pixelSize: Theme.fontSizeBody
                    font.weight: Theme.fontWeightBold
                    elide: Text.ElideRight
                }
                Text {
                    width: card.width
                    text: strip.clock(card.modelData.start)
                    color: Overlay.textSecondary
                    font.pixelSize: Theme.fontSizeSmall
                    font.features: { "tnum": 1 }
                }
            }
        }
    }
}

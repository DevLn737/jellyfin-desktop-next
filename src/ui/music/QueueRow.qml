pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// A track in the Now Playing queue: the cover, title and artist, length and
// a menu. Tracks already played are dimmed, the one playing now is in the
// accent colour with moving bars over its cover, and "Next up" heads the
// track after it. As in a track list, a click selects the row and a double
// click, Enter (gamepad A) or the Play over the cover plays it. The menu
// (right click, the Menu key or the More button) plays it now or next,
// moves it, takes it out or goes to its album or artist; Delete takes it
// out at once and Alt+Up/Down move it. Rows are dragged to a new place.
T.ItemDelegate {
    id: row

    // The queue model's roles.
    required property int index
    required property string title
    required property string artist
    required property double duration
    required property bool isCurrent
    required property string albumId
    required property string artistId
    required property string imageItemId
    required property string imageTag

    // The list's drag: the row taken and the place it would land on (-1:
    // none), kept by the list so every row can draw the drop line.
    property int dragFrom: -1
    property int dropAt: -1
    signal dragMoved(int from, real listY)
    signal dragEnded()

    readonly property int playingIndex: MusicSession.currentIndex
    readonly property bool played: playingIndex >= 0 && index < playingIndex
    readonly property bool nextUp: playingIndex >= 0 && index === playingIndex + 1
    readonly property bool hot: hovered || visualFocus

    function play() {
        if (isCurrent && MusicSession.active) MusicSession.togglePause()
        else MusicSession.jumpTo(index)
    }
    // Moves the row by `step` and keeps the focus on it.
    function moveBy(step) {
        const to = index + step
        if (to < 0 || to >= MusicSession.queueSize) return
        const view = ListView.view
        MusicSession.move(index, to)
        if (view) {
            view.currentIndex = to
            view.positionViewAtIndex(to, ListView.Contain)
        }
    }

    implicitHeight: Theme.controlHeight + Theme.spacing + (nextUp ? caption.height : 0)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    leftPadding: Theme.spacingSmall
    rightPadding: Theme.spacingSmall
    topPadding: nextUp ? caption.height : 0
    Accessible.name: title

    Keys.onReturnPressed: row.play()
    Keys.onEnterPressed: row.play()
    Keys.onDeletePressed: MusicSession.removeAt(row.index)
    Keys.onMenuPressed: menu.open()
    Keys.onPressed: (event) => {
        if (event.modifiers === Qt.AltModifier && (event.key === Qt.Key_Up || event.key === Qt.Key_Down)) {
            row.moveBy(event.key === Qt.Key_Up ? -1 : 1)
            event.accepted = true
        }
    }
    onClicked: {
        if (row.ListView.view)
            row.ListView.view.currentIndex = row.index
        row.forceActiveFocus(Qt.MouseFocusReason)
    }
    onDoubleClicked: row.play()

    Text {
        id: caption
        objectName: "queueNextUp"
        visible: row.nextUp
        x: row.leftPadding
        width: row.width - 2 * row.leftPadding
        height: visible ? Math.round(Theme.fontSizeSmall * 2.4) : 0
        verticalAlignment: Text.AlignBottom
        bottomPadding: Theme.spacingTiny
        text: qsTr("Next up")
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSizeSmall
        font.weight: Theme.fontWeightBold
    }

    background: Item {
        // The selected row (a click selects): the accent tint with a bar.
        RowHighlight {
            objectName: "queueSelection"
            anchors.fill: parent
            anchors.topMargin: row.topPadding
            lit: row.activeFocus && !row.visualFocus && row.dragFrom !== row.index
            litAlpha: 0.14
            outlined: false
            restColor: row.dragFrom === row.index ? Qt.alpha(Theme.accent, 0.12)
                 : row.hovered || row.visualFocus ? Theme.surfaceHover : "transparent"
            FocusFrame { shown: row.visualFocus }
        }
        // Where a dragged row would land.
        Rectangle {
            objectName: "queueDropLine"
            visible: row.dragFrom >= 0 && row.dropAt === row.index && row.dropAt !== row.dragFrom
            anchors.left: parent.left
            anchors.right: parent.right
            y: row.dropAt > row.dragFrom ? parent.height - height : row.topPadding
            height: 3
            radius: 1.5
            color: Theme.accent
        }
    }

    contentItem: Item {
        opacity: row.played && !row.hot ? 0.5 : 1

        Rectangle {
            id: cover
            width: 40
            height: 40
            anchors.verticalCenter: parent.verticalCenter
            radius: Theme.radius
            color: Theme.surfaceRaised
            clip: true
            Image {
                anchors.fill: parent
                asynchronous: true
                fillMode: Image.PreserveAspectCrop
                sourceSize.width: Math.ceil(40 * Screen.devicePixelRatio)
                sourceSize.height: Math.ceil(40 * Screen.devicePixelRatio)
                source: Library.image(Music.coverUrl(row.imageItemId, row.imageTag, 40))
            }
            Rectangle {
                anchors.fill: parent
                visible: row.isCurrent || row.hot
                color: Qt.rgba(0, 0, 0, 0.55)
            }
            PlayingBars {
                objectName: "queuePlayingBars"
                anchors.centerIn: parent
                visible: row.isCurrent && !row.hot
                playing: MusicSession.playing
            }
            Icon {
                anchors.centerIn: parent
                visible: row.hot
                source: row.isCurrent && MusicSession.playing ? MusicIcons.pause : MusicIcons.play
                color: "white"
                size: 20
            }
            TapHandler {
                enabled: row.hot
                onTapped: row.play()
            }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
        }

        Column {
            anchors.left: cover.right
            anchors.leftMargin: Theme.spacing
            anchors.right: length.left
            anchors.rightMargin: Theme.spacing
            anchors.verticalCenter: parent.verticalCenter
            Text {
                width: parent.width
                text: row.title
                color: row.isCurrent ? Theme.link : Theme.text
                font.pixelSize: Theme.fontSizeBody
                font.weight: row.isCurrent ? Theme.fontWeightBold : Theme.fontWeightNormal
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                visible: text.length > 0
                text: row.artist
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall
                elide: Text.ElideRight
            }
        }

        Text {
            id: length
            anchors.right: grip.left
            anchors.rightMargin: Theme.spacingSmall
            anchors.verticalCenter: parent.verticalCenter
            text: Music.formatDuration(row.duration)
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSizeBody
        }

        // The handle: the row can be dragged (shown under the pointer).
        Icon {
            id: grip
            objectName: "queueGrip"
            anchors.right: more.left
            anchors.verticalCenter: parent.verticalCenter
            source: Icons.grip
            size: Theme.iconSizeSmall
            color: Theme.textSecondary
            opacity: row.hovered || row.dragFrom === row.index ? 1 : 0
            HoverHandler { cursorShape: Qt.OpenHandCursor }
        }
        IconButton {
            id: more
            objectName: "queueMore"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            iconSource: Icons.more
            toolTipText: qsTr("More")
            toolTipSuppressed: menu.visible
            onClicked: menu.open()
        }
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: menu.open()
    }

    // Dragging a row moves it: the list draws where it would land.
    DragHandler {
        id: drag
        target: null
        yAxis.enabled: true
        xAxis.enabled: false
        grabPermissions: PointerHandler.CanTakeOverFromAnything
        onActiveChanged: if (!active) row.dragEnded()
        onCentroidChanged: {
            // Not a row on its way out of the list.
            if (!active || row.index < 0) return
            const at = row.mapToItem(row.ListView.view.contentItem, centroid.position.x, centroid.position.y)
            row.dragMoved(row.index, at.y)
        }
    }

    ActionMenu {
        id: menu
        objectName: "queueMenu"
        anchorItem: more
        alignRight: true
        // [label, action] pairs; the labels are what the menu shows.
        readonly property var actions: {
            const list = []
            if (!row.isCurrent) list.push([qsTr("Play now"), () => MusicSession.jumpTo(row.index)])
            if (!row.isCurrent && !row.nextUp) list.push([qsTr("Play next"), () => MusicSession.moveNext(row.index)])
            if (row.index > 0) list.push([qsTr("Move up"), () => row.moveBy(-1)])
            if (row.index < MusicSession.queueSize - 1) list.push([qsTr("Move down"), () => row.moveBy(1)])
            list.push([qsTr("Remove from queue"), () => MusicSession.removeAt(row.index)])
            if (row.albumId.length > 0) list.push([qsTr("Go to album"), () => Navigator.navigate("album/" + row.albumId)])
            if (row.artistId.length > 0) list.push([qsTr("Go to artist"), () => Navigator.navigate("artist/" + row.artistId)])
            return list
        }
        entries: actions.map((entry) => entry[0])
        onActivated: (i) => actions[i][1]()
    }
}

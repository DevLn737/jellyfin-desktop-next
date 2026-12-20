pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// What plays now: the big cover, title, a seek bar, the controls and the
// queue (QueueRow: played, playing, next up; a menu, drag to reorder).
// Clear asks first and leaves the page empty, not closed. The
// Lyrics tab shows the track's lyrics in place of the queue: synced
// ones follow the track (the line sung now stands out and stays in view,
// a click on a line seeks there), plain ones are shown as they are.
RoutePage {
    id: page

    readonly property var track: MusicSession.currentTrack
    property bool showLyrics: false
    readonly property var lyrics: Music.createLyrics(page)
    // The track playing, asked of the server for its heart.
    readonly property var trackItem: Music.createItem("", page)
    Binding {
        target: page.trackItem
        property: "itemId"
        value: page.track.id || ""
        restoreMode: Binding.RestoreNone
    }

    // Asked for once shown; kept for the track while the queue is shown.
    Binding {
        target: page.lyrics
        property: "trackId"
        value: page.track.id || ""
        when: page.showLyrics
        restoreMode: Binding.RestoreNone
    }
    Binding {
        target: page.lyrics
        property: "position"
        value: MusicSession.position
    }

    title: qsTr("Now playing")

    RowLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacingHuge
        spacing: Theme.spacingHuge

        ColumnLayout {
            Layout.preferredWidth: 360
            Layout.maximumWidth: 360
            Layout.fillHeight: true
            spacing: Theme.spacing

            // The cover is square and gives way to the controls below it:
            // on a short window it shrinks instead of pushing them off.
            Item {
                objectName: "nowCoverBox"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 48
                Layout.maximumHeight: 360
                Rectangle {
                    objectName: "nowCover"
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width, parent.height)
                    height: width
                    radius: Theme.radius
                    color: Theme.surfaceRaised
                    clip: true
                    Image {
                        anchors.fill: parent
                        asynchronous: true
                        fillMode: Image.PreserveAspectCrop
                        // The largest the cover gets, so a resize keeps it.
                        sourceSize.width: Math.ceil(360 * Screen.devicePixelRatio)
                        sourceSize.height: Math.ceil(360 * Screen.devicePixelRatio)
                        source: Library.image(Music.coverUrl(page.track.imageItemId || "", page.track.imageTag || "", 360))
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSmall
                Text {
                    objectName: "nowTitle"
                    Layout.fillWidth: true
                    text: page.track.title || ""
                    color: Theme.text
                    font.pixelSize: Theme.fontSizeTitle
                    font.weight: Theme.fontWeightBold
                    elide: Text.ElideRight
                }
                // The track's heart (once the server has said whether it
                // is a favourite).
                IconButton {
                    objectName: "nowFavorite"
                    visible: page.trackItem.loaded && page.trackItem.itemId === (page.track.id || "")
                    iconSource: page.trackItem.favorite ? Icons.favorite : Icons.favoriteBorder
                    toolTipText: page.trackItem.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                    // On: the filled heart with the accent tint and dot,
                    // like Shuffle and Repeat.
                    active: page.trackItem.favorite
                    onClicked: page.trackItem.toggleFavorite()
                }
            }
            LinkText {
                objectName: "nowArtist"
                text: page.track.artist || ""
                target: (page.track.artistId || "").length > 0 ? "artist/" + page.track.artistId : ""
                color: Theme.link
                font.pixelSize: Theme.fontSizeLarge
            }
            LinkText {
                objectName: "nowAlbum"
                text: page.track.album || ""
                target: (page.track.albumId || "").length > 0 ? "album/" + page.track.albumId : ""
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeBody
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSmall
                Text {
                    text: Music.formatDuration(MusicSession.position)
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSizeSmall
                }
                ValueSlider {
                    id: seek
                    objectName: "nowSeek"
                    Layout.fillWidth: true
                    from: 0
                    to: Math.max(1, MusicSession.duration)
                    enabled: MusicSession.active
                    // The thumb follows the player except while it is
                    // dragged; a drag seeks once, on release, a key at once.
                    Binding on value {
                        when: !seek.pressed
                        value: MusicSession.position
                    }
                    onMoved: if (!pressed) MusicSession.seek(value)
                    onPressedChanged: if (!pressed) MusicSession.seek(value)
                    // The wheel: 5 s per notch.
                    WheelStepper {
                        onStepped: (steps) => MusicSession.seek(Math.max(0, Math.min(MusicSession.duration, MusicSession.position + 5 * steps)))
                    }
                    Accessible.name: qsTr("Position")
                }
                Text {
                    text: Music.formatDuration(MusicSession.duration)
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSizeSmall
                }
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: Theme.spacingSmall
                IconButton {
                    objectName: "nowShuffle"
                    iconSource: MusicIcons.shuffle
                    toolTipText: MusicSession.shuffle ? qsTr("Shuffle: on") : qsTr("Shuffle: off")
                    active: MusicSession.shuffle
                    onClicked: MusicSession.shuffle = !MusicSession.shuffle
                }
                IconButton {
                    objectName: "nowPrevious"
                    iconSource: MusicIcons.previous
                    toolTipText: qsTr("Previous")
                    onClicked: MusicSession.previous()
                }
                // The main control: larger, filled.
                IconButton {
                    objectName: "nowPlay"
                    primary: true
                    implicitWidth: Theme.tvMode ? 88 : 64
                    implicitHeight: implicitWidth
                    iconSize: Theme.tvMode ? 40 : 28
                    iconSource: MusicSession.playing ? MusicIcons.pause : MusicIcons.play
                    toolTipText: MusicSession.playing ? qsTr("Pause") : qsTr("Play")
                    onClicked: MusicSession.active ? MusicSession.togglePause() : MusicSession.resume()
                }
                IconButton {
                    objectName: "nowNext"
                    iconSource: MusicIcons.next
                    toolTipText: qsTr("Next")
                    enabled: MusicSession.hasNext
                    onClicked: MusicSession.next()
                }
                IconButton {
                    objectName: "nowRepeat"
                    iconSource: MusicSession.repeat === "track" ? MusicIcons.repeatOne : MusicIcons.repeat
                    toolTipText: MusicSession.repeat === "none" ? qsTr("Repeat: off")
                        : MusicSession.repeat === "queue" ? qsTr("Repeat: queue") : qsTr("Repeat: track")
                    active: MusicSession.repeat !== "none"
                    onClicked: MusicSession.repeat = MusicSession.repeat === "none" ? "queue"
                        : MusicSession.repeat === "queue" ? "track" : "none"
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSmall
                MuteButton { objectName: "nowMute" }
                ValueSlider {
                    id: nowVolume
                    objectName: "nowVolume"
                    Layout.fillWidth: true
                    from: 0
                    to: 100
                    // The player's volume, except under the user's hand.
                    Binding on value {
                        when: !nowVolume.pressed
                        value: MusicSession.volume
                    }
                    onMoved: MusicSession.volume = Math.round(value)
                    Accessible.name: qsTr("Volume")
                    VolumeWheel {}
                }
            }
            Text {
                Layout.fillWidth: true
                visible: text.length > 0
                text: MusicSession.error
                color: Theme.error
                font.pixelSize: Theme.fontSizeSmall
                wrapMode: Text.Wrap
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.spacing

            RowLayout {
                Layout.fillWidth: true
                Segmented {
                    objectName: "nowTabs"
                    model: [
                        { value: "queue", label: qsTr("Queue") },
                        { value: "lyrics", label: qsTr("Lyrics") }
                    ]
                    currentValue: page.showLyrics ? "lyrics" : "queue"
                    onActivated: (value) => page.showLyrics = value === "lyrics"
                }
                Item { Layout.fillWidth: true }
                // Rare and asks first: a quiet bin, not a loud button.
                IconButton {
                    objectName: "nowClear"
                    visible: !page.showLyrics
                    iconSource: Icons.remove
                    toolTipText: qsTr("Clear the queue")
                    enabled: MusicSession.queueSize > 0
                    onClicked: confirmClear.open()
                }
            }

            ListView {
                SmoothWheel {}
                id: queue
                objectName: "nowQueue"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !page.showLyrics
                clip: true
                focus: true
                keyNavigationEnabled: true
                boundsBehavior: Flickable.StopAtBounds
                model: MusicSession.queue
                currentIndex: MusicSession.currentIndex
                // A mouse drag moves a track, not the list; the wheel and
                // the keys still scroll it.
                interactive: false
                // The drag in progress: the row taken and where it would go.
                property int dragFrom: -1
                property int dropAt: -1
                // Near the top or bottom edge while dragging, the list
                // scrolls on its own: a track can go anywhere in a long
                // queue. -1 up, 1 down, 0 still.
                property int edgeScroll: 0
                property real dragY: 0
                function dropFor(listY) {
                    const at = queue.indexAt(10, listY)
                    queue.dropAt = at >= 0 ? at : (listY < queue.contentY + 1 ? 0 : queue.count - 1)
                }
                Timer {
                    interval: 30
                    repeat: true
                    running: queue.dragFrom >= 0 && queue.edgeScroll !== 0
                    onTriggered: {
                        const max = Math.max(0, queue.contentHeight - queue.height)
                        const before = queue.contentY
                        queue.contentY = Math.max(0, Math.min(max, queue.contentY + 12 * queue.edgeScroll))
                        queue.dragY += queue.contentY - before
                        queue.dropFor(queue.dragY)
                    }
                }
                delegate: QueueRow {
                    width: ListView.view.width
                    dragFrom: queue.dragFrom
                    dropAt: queue.dropAt
                    onDragMoved: (from, listY) => {
                        queue.dragFrom = from
                        queue.dragY = listY
                        const inView = listY - queue.contentY
                        queue.edgeScroll = inView < 48 ? -1 : inView > queue.height - 48 ? 1 : 0
                        queue.dropFor(listY)
                    }
                    onDragEnded: {
                        const from = queue.dragFrom
                        const to = queue.dropAt
                        queue.edgeScroll = 0
                        queue.dragFrom = -1
                        queue.dropAt = -1
                        if (from >= 0 && to >= 0 && from !== to)
                            MusicSession.move(from, to)
                    }
                }
                StateMessage {
                    objectName: "nowQueueEmpty"
                    anchors.centerIn: parent
                    width: parent.width
                    visible: MusicSession.queueSize === 0
                    kind: "empty"
                    iconSource: MusicIcons.queue
                    title: qsTr("The queue is empty")
                }
            }

            Item {
                objectName: "nowLyrics"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: page.showLyrics

                ListView {
                    SmoothWheel {}
                    id: lyricsList
                    objectName: "nowLyricsList"
                    anchors.fill: parent
                    clip: true
                    visible: page.lyrics.count > 0
                    boundsBehavior: Flickable.StopAtBounds
                    spacing: Theme.spacingSmall
                    model: page.lyrics
                    // The line sung now stays near the middle; a scroll by
                    // hand moves away until the next line starts.
                    currentIndex: page.lyrics.currentLine
                    highlight: Item {}
                    highlightRangeMode: page.lyrics.synced ? ListView.ApplyRange : ListView.NoHighlightRange
                    preferredHighlightBegin: height * 0.35
                    preferredHighlightEnd: height * 0.55
                    highlightMoveDuration: Theme.durationSlow
                    delegate: Item {
                        id: line
                        required property int index
                        required property string text
                        required property double start
                        required property bool isCurrent
                        width: ListView.view.width
                        height: lineText.implicitHeight
                        Text {
                            id: lineText
                            width: parent.width
                            text: line.text
                            wrapMode: Text.Wrap
                            color: line.isCurrent || !page.lyrics.synced ? Theme.text : Theme.textSecondary
                            font.pixelSize: page.lyrics.synced ? Theme.fontSizeLarge : Theme.fontSizeBody
                            font.weight: line.isCurrent ? Theme.fontWeightBold : Theme.fontWeightNormal
                            lineHeight: 1.2
                        }
                        // A synced line under the pointer: a hand and a
                        // faint band, since a click jumps there.
                        Rectangle {
                            z: -1
                            anchors.fill: parent
                            anchors.leftMargin: -Theme.spacingSmall
                            anchors.rightMargin: -Theme.spacingSmall
                            radius: Theme.radiusSmall
                            color: Qt.alpha(Theme.text, 0.06)
                            visible: lineHover.hovered && line.start >= 0
                        }
                        HoverHandler {
                            id: lineHover
                            enabled: line.start >= 0
                            cursorShape: Qt.PointingHandCursor
                        }
                        TapHandler {
                            enabled: line.start >= 0
                            onTapped: MusicSession.seek(line.start)
                        }
                    }
                }

                LoadingIndicator {
                    anchors.centerIn: parent
                    visible: page.lyrics.loading
                }
                StateMessage {
                    objectName: "nowNoLyrics"
                    anchors.centerIn: parent
                    width: parent.width
                    visible: page.lyrics.empty || (page.track.id || "").length === 0
                    kind: "empty"
                    iconSource: MusicIcons.music
                    title: qsTr("No lyrics")
                }
                StateMessage {
                    objectName: "nowLyricsError"
                    anchors.centerIn: parent
                    width: parent.width
                    visible: page.lyrics.errorText.length > 0
                    kind: Library.online ? "error" : "offline"
                    description: page.lyrics.errorText
                    onRetry: page.lyrics.reload()
                }
            }
        }
    }

    // A line of text that opens a page when it has one: underlined under
    // the pointer, like a link.
    component LinkText: Text {
        id: link
        property string target
        Layout.fillWidth: true
        elide: Text.ElideRight
        font.underline: linkHover.hovered && target.length > 0
        HoverHandler {
            id: linkHover
            enabled: link.target.length > 0
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            enabled: link.target.length > 0
            onTapped: Navigator.navigate(link.target)
        }
        // Reachable by keys and a gamepad too.
        activeFocusOnTab: target.length > 0
        Accessible.role: Accessible.Link
        Accessible.name: text
        Keys.onReturnPressed: Navigator.navigate(link.target)
        Keys.onEnterPressed: Navigator.navigate(link.target)
        FocusFrame { shown: link.activeFocus && link.target.length > 0 }
    }

    AppDialog {
        id: confirmClear
        objectName: "nowClearDialog"
        title: qsTr("Clear the queue?")
        acceptText: qsTr("Clear")
        destructive: true
        onAccepted: MusicSession.clear()
    }
}

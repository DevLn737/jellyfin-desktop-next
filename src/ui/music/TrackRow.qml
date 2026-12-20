pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// A track in an album, a playlist or the song list: number, title and
// artist, album, length. The track playing now is in the accent colour with
// moving bars for its number (still while paused). Pointing at a row or
// focusing it turns the number into a Play button. A click selects the
// row; a double click, Enter (gamepad A) or that Play button plays it with
// the tracks after it. The menu queues it or goes to its album and artist.
T.ItemDelegate {
    id: row

    // The delegate's model roles (MusicListModel) and the model itself.
    required property var model
    required property int index
    property var listModel
    property PlayGuard guard
    property bool showArtist: true
    // The artist named above the list (an album's): not repeated per track,
    // only a guest artist is.
    property string listArtist
    property bool showAlbum: false
    // Number the rows by their position instead of the track number
    // (playlists, the song list).
    property bool numbered: false
    // The album cover in place of the number (recently played tracks from
    // many albums, where a track number says nothing).
    property bool showCover: false
    property bool removable: false

    signal removeRequested()

    readonly property bool current: (MusicSession.currentTrack.id || "") === (model.itemId || "") && (model.itemId || "").length > 0
    // The number gives way to a Play (or Pause) button.
    readonly property bool hot: hovered || visualFocus

    function play() {
        if (current && MusicSession.active) MusicSession.togglePause()
        else if (guard) guard.run(() => listModel.play(index, false))
    }

    implicitHeight: Theme.controlHeight + Theme.spacingSmall
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    leftPadding: Theme.spacing
    rightPadding: Theme.spacingSmall
    Accessible.name: model.name || ""

    Keys.onReturnPressed: row.play()
    Keys.onEnterPressed: row.play()
    Keys.onMenuPressed: menu.popup()
    onClicked: {
        if (row.ListView.view)
            row.ListView.view.currentIndex = row.index
        row.forceActiveFocus(Qt.MouseFocusReason)
    }
    onDoubleClicked: row.play()

    // The selected row (a click selects): the accent tint with a bar at
    // its start, clear on the dark page.
    background: RowHighlight {
        objectName: "trackSelection"
        lit: row.activeFocus && !row.visualFocus
        litAlpha: 0.14
        outlined: false
        restColor: row.hovered || row.visualFocus ? Theme.surfaceHover : "transparent"
        FocusFrame { shown: row.visualFocus }
    }

    contentItem: Item {
        Item {
            id: number
            width: row.showCover ? 40 + Theme.spacing : 36
            height: parent.height
            Rectangle {
                objectName: "trackCover"
                visible: row.showCover
                width: 40
                height: 40
                anchors.verticalCenter: parent.verticalCenter
                radius: Theme.radiusSmall
                color: Theme.surfaceRaised
                clip: true
                Image {
                    anchors.fill: parent
                    asynchronous: true
                    fillMode: Image.PreserveAspectCrop
                    sourceSize.width: Math.ceil(40 * Screen.devicePixelRatio)
                    sourceSize.height: Math.ceil(40 * Screen.devicePixelRatio)
                    source: row.showCover ? Library.image(row.model.imageUrl || "") : ""
                }
                Rectangle {
                    anchors.fill: parent
                    visible: row.current || row.hot
                    color: Qt.rgba(0, 0, 0, 0.55)
                }
            }
            Text {
                anchors.fill: parent
                visible: !row.current && !row.hot && !row.showCover
                text: row.numbered ? row.index + 1 : (row.model.indexNumber || "")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeBody
                horizontalAlignment: Text.AlignRight
                verticalAlignment: Text.AlignVCenter
                rightPadding: Theme.spacing
            }
            PlayingBars {
                objectName: "trackPlayingBars"
                anchors.right: parent.right
                anchors.rightMargin: row.showCover ? Theme.spacing + 20 - width / 2 : Theme.spacing
                anchors.verticalCenter: parent.verticalCenter
                visible: row.current && !row.hot
                playing: MusicSession.playing
            }
            Icon {
                objectName: "trackPlayIcon"
                anchors.right: parent.right
                anchors.rightMargin: row.showCover ? Theme.spacing + 10 : Theme.spacing - 3
                color: row.showCover ? "white" : Theme.text
                anchors.verticalCenter: parent.verticalCenter
                visible: row.hot
                source: row.current && MusicSession.playing ? MusicIcons.pause : MusicIcons.play
                size: 20
            }
            TapHandler {
                enabled: row.hot
                onTapped: row.play()
            }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
        }

        Column {
            anchors.left: number.right
            anchors.right: album.visible ? album.left : length.left
            anchors.rightMargin: Theme.spacing
            anchors.verticalCenter: parent.verticalCenter
            Text {
                width: parent.width
                text: row.model.name || ""
                color: row.current ? Theme.link : Theme.text
                font.pixelSize: Theme.fontSizeBody
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                visible: row.showArtist && text.length > 0 && text !== row.listArtist
                text: row.model.artistName || ""
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall
                elide: Text.ElideRight
            }
        }

        Text {
            id: album
            width: parent.width * 0.25
            anchors.right: length.left
            anchors.rightMargin: Theme.spacing
            anchors.verticalCenter: parent.verticalCenter
            visible: row.showAlbum && parent.width > 700
            text: row.model.albumName || ""
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSizeBody
            elide: Text.ElideRight
        }

        Text {
            id: length
            anchors.right: more.left
            anchors.rightMargin: Theme.spacingSmall
            anchors.verticalCenter: parent.verticalCenter
            text: Music.formatDuration(row.model.duration || 0)
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSizeBody
        }

        IconButton {
            id: more
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            iconSource: Icons.more
            toolTipText: qsTr("More")
            // Not over the menu it opened.
            toolTipSuppressed: menu.visible
            onClicked: menu.popup()
        }
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: menu.popup()
    }

    ActionMenu {
        id: menu
        function popup() { open() }
        anchorItem: more
        alignRight: true
        entries: {
            const list = [qsTr("Play next"), qsTr("Add to queue")]
            if ((row.model.albumId || "").length > 0) list.push(qsTr("Go to album"))
            if ((row.model.artistId || "").length > 0) list.push(qsTr("Go to artist"))
            if (row.removable) list.push(qsTr("Remove from playlist"))
            return list
        }
        onActivated: (i) => {
            const label = entries[i]
            if (label === qsTr("Play next")) row.listModel.enqueue(row.index, true)
            else if (label === qsTr("Add to queue")) row.listModel.enqueue(row.index, false)
            else if (label === qsTr("Go to album")) Navigator.navigate("album/" + row.model.albumId)
            else if (label === qsTr("Go to artist")) Navigator.navigate("artist/" + row.model.artistId)
            else row.removeRequested()
        }
    }
}

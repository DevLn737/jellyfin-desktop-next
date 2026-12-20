pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// An album or a playlist: the cover and facts, Play, Shuffle, the heart
// and a menu with the queue and download actions, then the tracks. `trackKind` is albumTracks or playlistTracks.
RoutePage {
    id: page

    property string trackKind: "albumTracks"
    readonly property var item: Music.createItem(routeArgument, page)
    readonly property var list: {
        const model = Music.createList(trackKind, page)
        model.parentId = routeArgument
        return model
    }

    title: item.name || qsTr("Music")

    function childNamed(parent, name) {
        for (const child of parent.children)
            if (child.objectName === name) return child
        return null
    }

    function retry() {
        if (item.errorText.length > 0) item.reload()
        if (list.errorText.length > 0) list.reload()
    }

    // Back from a lost connection: what failed loads again.
    Connections {
        target: Library
        function onReconnected() { page.retry() }
    }

    PlayGuard { id: guard }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingHuge
        anchors.rightMargin: Theme.spacingHuge
        anchors.topMargin: Theme.spacingLarge
        spacing: Theme.spacingLarge

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingLarge

            Rectangle {
                Layout.preferredWidth: 200
                Layout.preferredHeight: 200
                radius: Theme.radius
                color: Theme.surfaceRaised
                clip: true
                Image {
                    objectName: "musicCover"
                    anchors.fill: parent
                    asynchronous: true
                    fillMode: Image.PreserveAspectCrop
                    sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
                    sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
                    source: Library.image(page.item.imageUrl)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                spacing: Theme.spacingSmall

                Heading {
                    objectName: "musicTitle"
                    Layout.fillWidth: true
                    text: page.item.name
                    wrapMode: Text.Wrap
                }
                Text {
                    id: artist
                    objectName: "musicArtistLink"
                    visible: text.length > 0
                    text: page.item.artistName
                    color: Theme.link
                    font.pixelSize: Theme.fontSizeLarge
                    font.weight: Theme.fontWeightBold
                    font.underline: artistHover.hovered && page.item.artistId.length > 0
                    HoverHandler {
                        id: artistHover
                        enabled: page.item.artistId.length > 0
                        cursorShape: Qt.PointingHandCursor
                    }
                    TapHandler {
                        enabled: page.item.artistId.length > 0
                        onTapped: Navigator.navigate("artist/" + page.item.artistId)
                    }
                    // Reachable by keys and a gamepad too.
                    activeFocusOnTab: page.item.artistId.length > 0
                    Accessible.role: Accessible.Link
                    Accessible.name: text
                    Keys.onReturnPressed: Navigator.navigate("artist/" + page.item.artistId)
                    Keys.onEnterPressed: Navigator.navigate("artist/" + page.item.artistId)
                    FocusFrame { shown: artist.activeFocus && page.item.artistId.length > 0 }
                }
                Text {
                    objectName: "musicFacts"
                    Layout.fillWidth: true
                    text: {
                        const parts = []
                        if (page.item.year)
                            parts.push(String(page.item.year))
                        if (page.list.count > 0)
                            parts.push(qsTr("%n track(s)", "", page.list.count))
                        if (page.list.totalSeconds > 0)
                            parts.push(Music.formatTotal(page.list.totalSeconds))
                        if (page.item.genres.length > 0)
                            parts.push(page.item.genres.join(", "))
                        return parts.join(" · ")
                    }
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSizeBody
                    wrapMode: Text.Wrap
                }

                Row {
                    spacing: Theme.spacingSmall
                    ActionButton {
                        objectName: "musicPlay"
                        primary: true
                        text: qsTr("Play")
                        iconSource: Icons.play
                        enabled: MusicSession.available && page.list.count > 0
                        onClicked: guard.run(() => page.list.playAll(false))
                    }
                    ActionButton {
                        objectName: "musicShuffle"
                        text: qsTr("Shuffle")
                        iconSource: MusicIcons.shuffle
                        enabled: MusicSession.available && page.list.count > 0
                        onClicked: guard.run(() => page.list.playAll(true))
                    }
                    ToggleIconButton {
                        objectName: "musicFavorite"
                        iconSource: page.item.favorite ? Icons.favorite : Icons.favoriteBorder
                        toolTipText: page.item.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                        on: page.item.favorite
                        onClicked: page.item.toggleFavorite()
                    }
                    IconButton {
                        id: moreButton
                        objectName: "musicMore"
                        square: true
                        iconSource: Icons.more
                        toolTipText: qsTr("More")
                        toolTipSuppressed: moreMenu.visible
                        onClicked: moreMenu.open()
                    }
                    GroupHint { height: Theme.controlHeight }
                }
            }
        }

        // Play next, Add to queue and the download, under the More button.
        ActionMenu {
            id: moreMenu
            objectName: "musicMoreMenu"
            anchorItem: moreButton
            readonly property bool canQueue: MusicSession.available && page.list.count > 0
            readonly property Item downloadButton: page.childNamed(downloads, "downloadButton")
            readonly property Item deleteButton: page.childNamed(downloads, "deleteDownloadButton")
            readonly property int downloadIndex: downloads.showMain && downloadButton ? 2 : -1
            readonly property int deleteIndex: downloads.showDelete && deleteButton ? (downloadIndex < 0 ? 2 : 3) : -1
            entries: {
                const list = [qsTr("Play next"), qsTr("Add to queue")]
                if (downloadIndex >= 0) list.push(downloadButton.text)
                if (deleteIndex >= 0) list.push(deleteButton.text)
                return list
            }
            disabledIndices: canQueue ? [] : [0, 1]
            onActivated: (i) => {
                if (i === 0) {
                    for (let t = page.list.count - 1; t >= 0; --t)
                        page.list.enqueue(t, true)
                } else if (i === 1) {
                    for (let t = 0; t < page.list.count; ++t)
                        page.list.enqueue(t, false)
                } else if (i === downloadIndex) {
                    downloadButton.clicked()
                } else if (i === deleteIndex) {
                    deleteButton.clicked()
                }
            }
        }
        // The download's state, dialog and delete question, shown through
        // the menu.
        DownloadActions {
            id: downloads
            visible: false
            itemId: page.routeArgument
            itemType: page.trackKind === "playlistTracks" ? "Playlist" : "MusicAlbum"
            itemName: page.item.name || ""
        }

        StateMessage {
            objectName: "musicError"
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? implicitHeight : 0
            visible: description.length > 0
            kind: Library.online ? "error" : "offline"
            description: page.item.errorText || page.list.errorText
            onRetry: page.retry()
        }

        ListView {
            SmoothWheel {}
            id: tracks
            objectName: "musicTracks"
            Layout.fillWidth: true
            // On a wide window the length stays near the title.
            Layout.maximumWidth: 1200
            Layout.fillHeight: true
            // An album on several discs: a heading over each disc.
            section.property: page.trackKind === "albumTracks" && page.list.discCount > 1 ? "discNumber" : ""
            section.delegate: Text {
                required property string section
                objectName: "discHeading_" + section
                width: ListView.view.width
                topPadding: Theme.spacing
                bottomPadding: Theme.spacingSmall
                leftPadding: Theme.spacing
                text: qsTr("Disc %1").arg(section)
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall
                font.weight: Theme.fontWeightBold
            }
            clip: true
            focus: true
            keyNavigationEnabled: true
            boundsBehavior: Flickable.StopAtBounds
            model: page.list
            delegate: TrackRow {
                width: ListView.view.width
                listModel: page.list
                guard: guard
                showArtist: true
                listArtist: page.trackKind === "albumTracks" ? page.item.artistName : ""
                numbered: page.trackKind === "playlistTracks"
                removable: page.trackKind === "playlistTracks"
                // The server has no undo for this: asked first.
                onRemoveRequested: {
                    confirmRemove.row = index
                    confirmRemove.text = qsTr("\"%1\" leaves this playlist.").arg(model.name || "")
                    confirmRemove.open()
                }
            }
            LoadingIndicator {
                objectName: "musicLoading"
                anchors.centerIn: parent
                visible: page.list.loading && page.list.count === 0
            }
            StateMessage {
                objectName: "musicEmpty"
                anchors.centerIn: parent
                width: Math.min(parent.width, implicitWidth)
                visible: page.list.loaded && page.list.count === 0 && page.list.errorText.length === 0
                kind: "empty"
                iconSource: MusicIcons.music
                title: page.trackKind === "playlistTracks" ? qsTr("This playlist is empty.")
                                                           : qsTr("No tracks on this album.")
            }
        }
    }

    AppDialog {
        id: confirmRemove
        objectName: "confirmRemoveFromPlaylist"
        property int row: -1
        title: qsTr("Remove from playlist?")
        acceptText: qsTr("Remove")
        destructive: true
        onAccepted: if (row >= 0) page.list.removeEntry(row)
    }
}

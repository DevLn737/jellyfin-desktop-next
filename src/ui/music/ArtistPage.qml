pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// An artist: route "artist/<id>". The portrait, Play / Shuffle buttons and
// the artist's albums.
RoutePage {
    id: page

    readonly property var item: Music.createItem(routeArgument, page)
    readonly property var list: {
        const model = Music.createList("albums", page)
        model.artistId = routeArgument
        model.sortBy = "year"
        model.descending = true
        return model
    }
    // The artist's five most played tracks.
    readonly property var popular: {
        const model = Music.createList("songs", page)
        model.artistId = routeArgument
        model.sortBy = "plays"
        model.descending = true
        model.maxCount = 5
        return model
    }

    title: item.name || qsTr("Music")

    function retry() {
        if (item.errorText.length > 0) item.reload()
        if (list.errorText.length > 0) list.reload()
        if (popular.errorText.length > 0) popular.reload()
    }

    // Back from a lost connection: what failed loads again.
    Connections {
        target: Library
        function onReconnected() { page.retry() }
    }

    PlayGuard { id: guard }

    // One scroll for the whole page: the portrait, Popular and the albums
    // move up together (the albums are the page's main content, and a
    // fixed header left them a strip on a laptop screen).
    CardGrid {
        id: grid
        objectName: "musicGrid"
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingHuge
        anchors.rightMargin: Theme.spacingHuge
        focus: true
        model: page.list
        cardHeight: Math.round(Theme.squareWidth / Theme.squareAspect) + Theme.cardCaptionHeight
        delegate: MusicCard {
            listModel: page.list
            guard: guard
        }
        view.header: Column {
            id: header
            width: grid.width
            topPadding: Theme.spacingLarge
            bottomPadding: Theme.spacing
            spacing: Theme.spacingLarge
            // The header's controls take the focus: the page scrolls back
            // up to show them.
            onActiveFocusChanged: if (activeFocus) grid.view.positionViewAtBeginning()

            RowLayout {
                width: parent.width
                spacing: Theme.spacingLarge

                Rectangle {
                    Layout.preferredWidth: 160
                    Layout.preferredHeight: 160
                    radius: 80
                    color: Theme.surfaceRaised
                    clip: true
                    Image {
                        objectName: "artistImage"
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
                        Layout.fillWidth: true
                        text: page.item.genres.join(", ")
                        visible: text.length > 0
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontSizeBody
                        wrapMode: Text.Wrap
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: Theme.spacingSmall
                        ActionButton {
                            objectName: "musicPlay"
                            primary: true
                            text: qsTr("Play")
                            iconSource: Icons.play
                            enabled: MusicSession.available
                            onClicked: guard.run(() => MusicSession.playArtist(page.routeArgument, false))
                        }
                        ActionButton {
                            objectName: "musicShuffle"
                            text: qsTr("Shuffle")
                            iconSource: MusicIcons.shuffle
                            enabled: MusicSession.available
                            onClicked: guard.run(() => MusicSession.playArtist(page.routeArgument, true))
                        }
                        ToggleIconButton {
                            objectName: "musicFavorite"
                            iconSource: page.item.favorite ? Icons.favorite : Icons.favoriteBorder
                            toolTipText: page.item.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                            on: page.item.favorite
                            onClicked: page.item.toggleFavorite()
                        }
                        GroupHint { height: Theme.controlHeight }
                    }
                }
            }

            SectionHeader {
                width: parent.width
                visible: page.popular.count > 0
                text: qsTr("Popular")
            }
            ListView {
                id: popularList
                objectName: "artistPopular"
                width: Math.min(parent.width, Theme.trackListWidth)
                height: contentHeight
                visible: page.popular.count > 0
                interactive: false
                keyNavigationEnabled: true
                model: page.popular
                KeyNavigation.down: grid
                delegate: TrackRow {
                    width: ListView.view.width
                    listModel: page.popular
                    guard: guard
                    showArtist: false
                    numbered: true
                }
            }

            SectionHeader {
                width: parent.width
                visible: page.list.count > 0 || musicError.visible
                text: qsTr("Albums")
            }
            // A failed load: where the albums would be, under their title.
            StateMessage {
                id: musicError
                objectName: "musicError"
                width: parent.width
                visible: description.length > 0
                kind: Library.online ? "error" : "offline"
                description: page.item.errorText || page.list.errorText
                onRetry: page.retry()
            }
            LoadingIndicator {
                objectName: "musicLoading"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: page.list.loading && page.list.count === 0
            }
            StateMessage {
                objectName: "musicEmpty"
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(parent.width, implicitWidth)
                visible: page.list.loaded && page.list.count === 0 && page.list.errorText.length === 0
                kind: "empty"
                iconSource: MusicIcons.music
                title: qsTr("No albums by this artist.")
            }
        }
    }
}

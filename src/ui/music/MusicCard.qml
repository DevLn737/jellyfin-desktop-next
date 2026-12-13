pragma ComponentBehavior: Bound

import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// An album, artist, playlist or genre in a grid or row. Clicking opens its
// page; the round Play over the cover plays it, the heart marks it a
// favourite, the context menu plays, shuffles or queues it.
PosterCard {
    id: card

    // The delegate's model roles (MusicListModel) and the model itself.
    required property var model
    required property int index
    property var listModel
    property PlayGuard guard

    readonly property bool playable: model.type === "MusicAlbum" || model.type === "MusicArtist" || model.type === "Playlist"

    shape: model.type === "MusicArtist" ? "circle" : "square"
    title: model.name || ""
    subtitle: model.subtitle || ""
    imageSource: model.loaded === false ? "" : Library.image(model.imageUrl)

    // Play and the heart over the cover on hover and focus; the menu by a
    // right click or the Menu key.
    quickActions: playable
    canMarkPlayed: false
    favorite: model.favorite === true

    onClicked: {
        const route = listModel ? listModel.routeFor(index) : ""
        if (route.length > 0)
            Navigator.navigate(route)
    }
    onPlayRequested: {
        const play = () => card.listModel.play(card.index, false)
        if (card.guard) card.guard.run(play)
        else if (MusicSession.available) play()
    }
    onFavoriteToggled: card.listModel.toggleFavorite(card.index)
    onMenuRequested: menu.popup()

    ActionMenu {
        id: menu
        function popup() { open() }
        anchorItem: card
        entries: card.model.type === "MusicAlbum"
            ? [qsTr("Play"), qsTr("Shuffle"), qsTr("Play next"), qsTr("Add to queue")]
            : [qsTr("Play"), qsTr("Shuffle")]
        disabledIndices: MusicSession.available ? [] : [0, 1, 2, 3]
        onActivated: (i) => {
            const run = (action) => card.guard ? card.guard.run(action) : action()
            if (i === 0) run(() => card.listModel.play(card.index, false))
            else if (i === 1) run(() => card.listModel.play(card.index, true))
            else if (i === 2) card.listModel.enqueue(card.index, true)
            else if (i === 3) card.listModel.enqueue(card.index, false)
        }
    }
}

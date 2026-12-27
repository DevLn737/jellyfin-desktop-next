pragma ComponentBehavior: Bound

import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// A card for one row of an item list (home rows, a library grid, search,
// similar items). Clicking opens the item's page, or the library for a
// library or collection; a track plays (in the
// music player, its album as the queue) and a Live TV channel ("On now",
// on this device only). An episode shows its series as the title and
// "S1:E2 · Name" below, as Jellyfin Web does. With `timeLeft` (Continue
// watching) a started item says what is left instead: "S1:E3 · 35 min left".
//
// Films, series and episodes have quick actions on the image (Play,
// Watched, Favorite) and a menu by right click or the Menu key: Play, Play
// from the start, Watched, Favorite, Go to series. Not offline: there is
// no server to tell.
PosterCard {
    id: card

    // The delegate's model roles (ItemListModel).
    required property var model
    required property int index

    // The offline home's cards: a film plays too (there is no item page
    // without the server).
    property bool playOnClick: false
    // A started item's second line is the time left to watch.
    property bool timeLeft: false

    readonly property string itemId: model.itemId || ""
    round: model.type === "Person"
    readonly property bool isEpisode: model.type === "Episode" && (model.seriesName || "").length > 0
    readonly property var videoTypes: ["Movie", "Episode", "Video", "MusicVideo"]
    readonly property bool isVideo: videoTypes.indexOf(model.type) >= 0
    readonly property bool resumable: (model.playbackPositionTicks || 0) > 0

    function play(fromStart) {
        if (model.type === "Series")
            Navigator.navigate(Library.routeFor(itemId, model.type))
        else
            Library.play(itemId, fromStart ? 0 : (model.playbackPositionTicks || 0))
    }

    title: isEpisode ? model.seriesName : (model.name || "")
    readonly property string leftText: timeLeft && resumable && (model.runTimeTicks || 0) > model.playbackPositionTicks
        ? Library.formatRunTime(model.runTimeTicks - model.playbackPositionTicks) : ""
    subtitle: leftText.length > 0
        ? [isEpisode ? (model.subtitle || "") : "", qsTr("%1 left").arg(leftText)]
            .filter((part) => part.length > 0).join(" · ")
        : isEpisode
        ? ((model.subtitle || "").length > 0 ? model.subtitle + " · " + model.name : model.name)
        : (model.subtitle || "")
    // A downloaded item's own image is a file; others come from the server.
    imageSource: String(model.imageUrl || "").startsWith("file:") ? model.imageUrl : Library.image(model.imageUrl)
    placeholderSource: Library.blurHash(model.imageBlurHash || "")
    played: model.played === true
    progress: model.progress || 0
    unplayedCount: model.unplayedCount || 0
    favorite: model.favorite === true
    quickActions: !card.playOnClick && Library.online && itemId.length > 0
                  && (isVideo || model.type === "Series")
    canPlay: isVideo
    onPlayRequested: card.play(false)
    onPlayedToggled: Library.setPlayed(itemId, !card.played, card.favorite)
    onFavoriteToggled: Library.setFavorite(itemId, !card.favorite)
    onMenuRequested: (at) => {
        menuAnchor.x = at.x
        menuAnchor.y = at.y
        // Made on first use: a grid has hundreds of cards.
        menuLoader.active = true
        menuLoader.item.open()
    }
    // Downloaded, or downloading (the series or album for its items).
    // Offline everything shown is downloaded: no mark on every card.
    downloadState: Downloads.revision >= 0 && itemId.length > 0 && Library.online ? Downloads.stateOf(itemId) : ""
    downloadProgress: downloadState === "downloading" || downloadState === "paused"
        ? (Downloads.progressRevision >= 0 ? Downloads.progressOf(itemId) : 0) : 0

    onClicked: {
        if (itemId.length === 0)
            return
        // Like a film, an episode opens its page; Play on the card plays.
        if (card.playOnClick && model.type !== "Audio")
            Library.play(itemId, model.playbackPositionTicks || 0)
        else if (model.type === "Audio" && (card.playOnClick || !Library.online) && Downloads.stateOf(itemId) === "complete")
            Downloads.playTrack(itemId)
        else if (model.type === "Audio")
            Library.playTrack(itemId, model.albumId || "")
        // A Live TV channel ("On now") tunes in, on this device only.
        else if (model.type === "TvChannel")
            Library.playChannel(itemId)
        else
            Navigator.navigate(Library.routeFor(itemId, model.type))
    }

    Item { id: menuAnchor; width: 1; height: 1 }

    Loader {
        id: menuLoader
        active: false
        sourceComponent: cardMenu
    }

    Component {
        id: cardMenu
        PopupMenu {
            id: menu
            objectName: "cardMenu"
            anchorItem: menuAnchor
            // [text, action, icon] triples, only those that apply.
            readonly property var actions: {
                const out = []
                if (card.isVideo) {
                    out.push([card.resumable ? qsTr("Resume") : qsTr("Play"), () => card.play(false), Icons.play])
                    if (card.resumable)
                        out.push([qsTr("Play from the start"), () => card.play(true), Icons.fromStart])
                } else {
                    out.push([qsTr("Open"), () => card.clicked(), Icons.right])
                }
                out.push([card.played ? qsTr("Mark as not watched") : qsTr("Mark as watched"),
                          () => Library.setPlayed(card.itemId, !card.played, card.favorite), Icons.check])
                out.push([card.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites"),
                          () => Library.setFavorite(card.itemId, !card.favorite),
                          card.favorite ? Icons.favorite : Icons.favoriteBorder])
                if (card.isEpisode && (card.model.seriesId || "").length > 0)
                    out.push([qsTr("Go to series"), () => Navigator.navigate(Library.routeFor(card.model.seriesId, "Series")),
                              Icons.tv])
                return out
            }
            entries: actions.map((a) => a[0])
            icons: actions.map((a) => a[2])
            onActivated: (i) => {
                const action = actions[i]
                if (action)
                    action[1]()
            }
        }
    }
}

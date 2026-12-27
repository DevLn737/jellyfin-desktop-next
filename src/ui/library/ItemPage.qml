pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// A movie, series, season or episode: the backdrop across the window's top
// (under the navigation bar), fading into the page on the left and at the
// bottom; over it the series (for a season or episode) or the kind, the logo
// or the title, genres, year, seasons, episodes, length, age rating, score,
// quality and studio, the description, then Play or Resume (on a series
// with the episode it plays), favorite, watched, Download and a menu (From
// the start, Trailer, Version, Go to series, Delete download, Refresh).
//
// A series or season then lists its episodes in a grid, four across on a
// wide page, by season (tabs named "Season N" from the season's number,
// whatever the server calls it, with the number of episodes); a season of
// more than 24 episodes is split into ranges (1–24, 25–48, ...; a last few
// episodes join the range before) and opens at the range of the next
// episode to watch. Then the cast, the details
// (studio, genres, audio, subtitles, quality, and the pages on other sites
// such as Shikimori or IMDb, opened in the browser), the collections and
// similar items.
RoutePage {
    id: page

    property ItemDetails details: null
    readonly property bool loaded: details !== null && details.loaded
    readonly property bool hasEpisodes: details && (details.type === "Series" || details.type === "Season")
    readonly property bool isSeries: details && details.type === "Series"
    readonly property bool isEpisode: details && details.type === "Episode"
    readonly property bool inSeries: details !== null && details.seriesId.length > 0
                                     && (details.type === "Season" || details.type === "Episode")
    // Episodes per range of a long season; a last range of this many or
    // fewer joins the one before (1–24, 25–49 rather than 49–49).
    readonly property int rangeSize: 24
    readonly property int rangeTail: 6

    // How many ranges a season of `total` episodes has, and where one
    // starts and ends (0-based, end exclusive).
    function rangeCountFor(total) {
        const n = Math.ceil(total / rangeSize)
        return n > 1 && total - (n - 1) * rangeSize <= rangeTail ? n - 1 : n
    }
    function rangeStart(index) {
        return index * rangeSize
    }
    function rangeEnd(index, total) {
        return index >= rangeCountFor(total) - 1 ? total : Math.min(total, (index + 1) * rangeSize)
    }

    // A season's tab: "Season N" from its number, the same for every
    // series however the server names its seasons ("Сезон 1", "Season 2",
    // "Kingdom Season 3", "[ТВ-2]"); season 0 is the specials. A season
    // without a number keeps its own name.
    function seasonLabel(indexNumber, name) {
        if (indexNumber === undefined || indexNumber === null || indexNumber < 0)
            return name
        return indexNumber === 0 ? qsTr("Specials") : qsTr("Season %1").arg(indexNumber)
    }

    // A season by its number, as its tab on the series page.
    readonly property string displayName: !loaded ? ""
        : details.type === "Season" ? seasonLabel(details.indexNumber, details.name) : details.name
    title: displayName
    hasTopBar: true
    underTopBar: true
    topBarTransparent: flick.contentY < Theme.spacingLarge

    Component.onCompleted: details = Library.createDetails(routeArgument, page)

    // Back from a lost connection: a page that failed loads again.
    Connections {
        target: Library
        function onReconnected() {
            if (page.details && !page.details.loaded && page.details.errorText.length > 0) page.details.reload()
        }
    }

    function clock(ticks) {
        const total = Math.floor(ticks / 10000000)
        const h = Math.floor(total / 3600)
        const m = Math.floor((total % 3600) / 60)
        const s = total % 60
        const pad = (n) => n < 10 ? "0" + n : "" + n
        return h > 0 ? h + ":" + pad(m) + ":" + pad(s) : m + ":" + pad(s)
    }

    // A crew member's job, which the server names in English.
    function roleName(role) {
        switch (role) {
        case "Director": return qsTr("Director")
        case "Writer": return qsTr("Writer")
        case "Producer": return qsTr("Producer")
        case "Composer": return qsTr("Composer")
        default: return role
        }
    }

    // While the item loads: the outline of its header (title, a line of
    // facts, the buttons) where and as they will appear: the same bottom
    // line over the backdrop, the main button and three square ones.
    Column {
        objectName: "itemSkeleton"
        x: Theme.pageMargin
        y: Math.max(page.topInset + Theme.spacingHuge, Math.round(backdrop.height * 0.86) - implicitHeight)
        spacing: Theme.spacing
        visible: page.details && page.details.loading && !page.details.loaded
        SkeletonBox { width: 120; height: 12 }
        SkeletonBox { width: Math.min(420, page.width - 2 * Theme.pageMargin); height: Theme.compact ? 48 : 72; radius: Theme.radiusLarge }
        SkeletonBox { width: 260; height: 16 }
        SkeletonBox { width: Math.min(640, page.width - 2 * Theme.pageMargin); height: 44 }
        Row {
            spacing: Theme.spacing
            topPadding: Theme.spacingSmall
            SkeletonBox { width: 180; height: Theme.headerButtonHeight; radius: Theme.radius }
            Repeater {
                model: 3
                SkeletonBox { width: Theme.headerButtonHeight; height: Theme.headerButtonHeight; radius: Theme.radius }
            }
        }
    }

    StateMessage {
        objectName: "itemError"
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.pageMargin, 600)
        visible: page.details && !page.details.loaded && page.details.errorText.length > 0
        kind: !Library.online ? "offline" : page.details && page.details.notFound ? "notFound" : "error"
        description: kind === "notFound" || !page.details ? "" : page.details.errorText
        onRetry: if (page.details) page.details.reload()
    }

    // The backdrop, fixed to the window's top (outside the Flickable, so the
    // content scrolls over it). A scrim over it grows with the scrolling.
    Item {
        id: backdrop
        objectName: "itemBackdrop"
        z: -1
        width: page.width
        height: Math.max(Math.min(page.height * 0.92, width * 9 / 16), Math.min(page.height, 520))
        visible: page.loaded
        readonly property color pageColor: Theme.background
        readonly property real scrolled: Math.max(0, Math.min(1, flick.contentY / (height * 0.6)))
        Image {
            anchors.fill: parent
            source: page.details ? Library.image(page.details.backdropUrl) : ""
            sourceSize.width: width
            fillMode: Image.PreserveAspectCrop
            verticalAlignment: Image.AlignTop
            asynchronous: true
            opacity: status === Image.Ready ? 0.9 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.durationSlow } }
        }
        // Into the page colour on the left, under the text...
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: Qt.alpha(backdrop.pageColor, 0.92) }
                GradientStop { position: 0.3; color: Qt.alpha(backdrop.pageColor, 0.6) }
                GradientStop { position: 0.65; color: Qt.alpha(backdrop.pageColor, 0.1) }
                GradientStop { position: 1.0; color: Qt.alpha(backdrop.pageColor, 0.0) }
            }
        }
        // ... at the top, under the bar, and at the bottom.
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.alpha(backdrop.pageColor, 0.5) }
                GradientStop { position: 0.18; color: Qt.alpha(backdrop.pageColor, 0.0) }
                GradientStop { position: 0.55; color: Qt.alpha(backdrop.pageColor, 0.1) }
                GradientStop { position: 0.85; color: Qt.alpha(backdrop.pageColor, 0.8) }
                GradientStop { position: 1.0; color: backdrop.pageColor }
            }
        }
        Rectangle {
            objectName: "itemBackdropScrim"
            anchors.fill: parent
            color: backdrop.pageColor
            opacity: backdrop.scrolled * 0.75
        }
    }

    Flickable {
        SmoothWheel {}
        id: flick
        objectName: "itemFlick"
        anchors.fill: parent
        visible: page.loaded
        contentHeight: main.y + main.implicitHeight + 2 * Theme.spacingHuge
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        // --- Beside the title on a wide window: who directed it, its audio
        // and its subtitles (otherwise these are under "Details").
        Column {
            id: facts
            objectName: "itemFacts"
            readonly property var rows: {
                const d = page.details
                if (!d) return []
                const out = []
                const directors = d.people.filter(person => person.role === "Director").map(person => person.name)
                if (directors.length > 0) out.push({ label: page.roleName("Director"), value: directors.slice(0, 2).join(", ") })
                if (d.audioLanguages.length > 0) out.push({ label: qsTr("Audio"), value: d.audioLanguages.join(", ") })
                if (d.subtitleLanguages.length > 0) out.push({ label: qsTr("Subtitles"), value: d.subtitleLanguages.join(", ") })
                return out
            }
            // On the page's right margin, its top level with the genres
            // under the title (not floating mid-backdrop).
            readonly property real leftEdge: info.x + info.width + 2 * Theme.spacingHuge
            readonly property bool fits: flick.width - leftEdge - Theme.pageMargin >= 260
            width: Math.min(flick.width - leftEdge - Theme.pageMargin, 360)
            x: flick.width - Theme.pageMargin - width
            y: info.y + (genresFlow.visible ? genresFlow.y : info.height - implicitHeight)
            visible: fits && rows.length > 0 && !Theme.compact
            spacing: Theme.spacing
            Repeater {
                model: facts.rows
                Column {
                    required property var modelData
                    width: facts.width
                    spacing: 2
                    Text {
                        text: modelData.label
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontSizeSmall
                    }
                    Text {
                        width: parent.width
                        text: modelData.value
                        color: Theme.text
                        font.pixelSize: Theme.fontSizeBody
                        font.weight: Theme.fontWeightBold
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                }
            }
        }

        // --- The information over the backdrop ----------------------------
        Column {
            id: info
            x: Theme.pageMargin
            // Its bottom near the backdrop's, below the bar.
            y: Math.max(page.topInset + Theme.spacingHuge, Math.round(backdrop.height * 0.86) - implicitHeight)
            width: Math.min(flick.width - 2 * Theme.pageMargin, Theme.tvMode ? 1200 : 860)
            spacing: Theme.spacing

            // The series of a season or episode (it leads there).
            Text {
                objectName: "itemSeries"
                width: Math.min(implicitWidth, parent.width)
                visible: page.inSeries
                text: page.details ? (page.details.seriesName + (page.details.subtitle.length > 0 ? " · " + page.details.subtitle : "")).toUpperCase() : ""
                color: Theme.link
                font.pixelSize: Theme.fontSizeSmall
                font.weight: Theme.fontWeightHeavy
                font.letterSpacing: 1.6
                elide: Text.ElideRight
                // A link for the pointer, the keys and a gamepad.
                activeFocusOnTab: visible
                Accessible.role: Accessible.Link
                Accessible.name: page.details ? page.details.seriesName : ""
                function open() { Navigator.navigate(Library.routeFor(page.details.seriesId, "Series")) }
                Keys.onReturnPressed: open()
                Keys.onEnterPressed: open()
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: parent.open()
                }
                FocusFrame { shown: parent.activeFocus }
            }
            TitleLogo {
                objectName: "itemName"
                width: parent.width
                text: page.displayName
                // A season or episode has its own name, not the series' logo.
                source: page.details && !page.isEpisode && page.details.type !== "Season"
                        && String(page.details.logoUrl).length > 0 ? Library.image(page.details.logoUrl) : ""
                maxWidth: Math.min(parent.width, Theme.tvMode ? 760 : 600)
                maxHeight: Theme.tvMode ? 220 : 180
                fontSize: Theme.compact ? Theme.fontSizeDisplay : Theme.fontSizeHero
                fontWeight: Theme.fontWeightHeavy
                maximumLineCount: 3
            }
            // A clear gap under a big logo or title: they never touch the
            // chips.
            Item { width: 1; height: Theme.spacingSmall }

            Flow {
                id: genresFlow
                objectName: "itemGenres"
                width: parent.width
                spacing: Theme.spacingSmall
                visible: page.details && page.details.genres.length > 0
                Repeater {
                    model: page.details ? page.details.genres.slice(0, 4) : []
                    Chip { required property string modelData; text: modelData }
                }
            }

            // Year, seasons, episodes, length, age rating, score, quality,
            // studio.
            Flow {
                objectName: "itemMeta"
                width: parent.width
                spacing: Theme.spacingLarge
                readonly property var parts: {
                    const d = page.details
                    if (!d)
                        return []
                    const out = []
                    if (d.years.length > 0) out.push(d.years)
                    if (d.seriesStatus === "Continuing") out.push(qsTr("Continuing"))
                    else if (d.seriesStatus === "Ended") out.push(qsTr("Ended"))
                    if (page.isSeries && d.seasons.count > 0) out.push(qsTr("%n season(s)", "", d.seasons.count))
                    if (page.hasEpisodes && d.episodeCount > 0) out.push(qsTr("%n episode(s)", "", d.episodeCount))
                    const runTime = Library.formatRunTime(d.runTimeTicks)
                    if (runTime.length > 0 && !page.hasEpisodes) out.push(runTime)
                    if (runTime.length > 0 && !page.hasEpisodes && !page.isSeries) {
                        // When it ends if started now (from the resume point).
                        const left = Math.max(0, d.runTimeTicks - Math.max(0, d.playbackPositionTicks))
                        const end = new Date(now + left / 10000)
                        out.push(qsTr("Ends at %1").arg(end.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)))
                    }
                    if (d.officialRating.length > 0) out.push(d.officialRating)
                    return out
                }
                property double now: Date.now()
                Timer {
                    interval: 30000
                    repeat: true
                    running: parent.visible
                    onTriggered: parent.now = Date.now()
                }
                Repeater {
                    model: parent.parts
                    Text {
                        required property string modelData
                        height: qualityChip.height
                        verticalAlignment: Text.AlignVCenter
                        text: modelData
                        color: Theme.text
                        opacity: 0.88
                        font.pixelSize: Theme.fontSizeLarge
                        font.weight: Theme.fontWeightBold
                    }
                }
                Row {
                    objectName: "itemRating"
                    visible: page.details && !!page.details.communityRating
                    height: qualityChip.height
                    spacing: 4
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        source: Icons.star
                        size: Math.round(Theme.fontSizeLarge * 1.1)
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: page.details && page.details.communityRating
                            ? Number(page.details.communityRating).toLocaleString(Qt.locale(), "f", 1) : ""
                        color: Theme.text
                        opacity: 0.88
                        font.pixelSize: Theme.fontSizeLarge
                        font.weight: Theme.fontWeightBold
                    }
                }
                Text {
                    objectName: "itemCriticRating"
                    visible: page.details && page.details.criticRating !== undefined
                    height: qualityChip.height
                    verticalAlignment: Text.AlignVCenter
                    text: page.details && page.details.criticRating !== undefined
                          ? qsTr("Critics %1%").arg(Math.round(page.details.criticRating)) : ""
                    color: Theme.text
                    opacity: 0.88
                    font.pixelSize: Theme.fontSizeLarge
                    font.weight: Theme.fontWeightBold
                }
                Rectangle {
                    id: qualityChip
                    objectName: "itemQuality"
                    visible: page.details && page.details.quality.length > 0
                    width: qualityText.implicitWidth + 14
                    height: qualityText.implicitHeight + 8
                    radius: Theme.radiusSmall + 1
                    color: "transparent"
                    border.width: 1
                    border.color: Qt.alpha(Theme.text, 0.4)
                    Text {
                        id: qualityText
                        anchors.centerIn: parent
                        text: page.details ? page.details.quality : ""
                        color: Theme.text
                        font.pixelSize: Theme.fontSizeSmall
                        font.weight: Theme.fontWeightHeavy
                    }
                }
                Text {
                    visible: page.details && page.details.studios.length > 0
                    height: qualityChip.height
                    verticalAlignment: Text.AlignVCenter
                    text: page.details && page.details.studios.length > 0 ? page.details.studios[0] : ""
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSizeLarge
                }
            }

            Text {
                objectName: "itemTagline"
                width: Math.min(parent.width, Theme.tvMode ? 1100 : 760)
                visible: text.length > 0
                text: page.details ? page.details.tagline : ""
                color: Theme.text
                opacity: 0.9
                font.pixelSize: Theme.fontSizeBody
                font.italic: true
                wrapMode: Text.Wrap
            }

            Text {
                id: overview
                objectName: "itemOverview"
                property bool expanded: false
                width: Math.min(parent.width, Theme.tvMode ? 1100 : 760)
                visible: text.length > 0
                text: page.details ? page.details.overview : ""
                color: Theme.text
                opacity: 0.8
                font.pixelSize: Theme.fontSizeBody
                lineHeight: Theme.bodyLineHeight
                wrapMode: Text.Wrap
                maximumLineCount: expanded ? 100 : 3
                elide: Text.ElideRight
            }
            LinkButton {
                objectName: "overviewMore"
                visible: overview.truncated || overview.expanded
                text: overview.expanded ? qsTr("Less") : qsTr("More")
                onClicked: overview.expanded = !overview.expanded
            }

            Item { width: 1; height: Theme.spacingTiny }

            Flow {
                width: parent.width
                spacing: Theme.spacing
                readonly property int buttonHeight: Theme.headerButtonHeight

                ActionButton {
                    id: playButton
                    objectName: "playButton"
                    primary: true
                    focus: true
                    implicitHeight: parent.buttonHeight
                    leftPadding: Theme.spacingHuge - 4
                    rightPadding: Theme.spacingHuge - 4
                    font.pixelSize: Theme.fontSizeLarge
                    iconSource: Icons.play
                    visible: page.details && page.details.playTargetId.length > 0
                    progress: page.details && page.details.resumePositionTicks > 0 ? page.details.playTargetProgress : -1
                    // The verb first, then quieter what it plays: "Play  S1:E3",
                    // "Resume  S1:E3 · 12:40" (a film: "Resume  12:40").
                    readonly property string episode: page.isSeries ? page.details.playTargetSubtitle : ""
                    readonly property bool resumes: page.details !== null && page.details.resumePositionTicks > 0
                    text: resumes ? qsTr("Resume") : qsTr("Play")
                    detail: [episode, resumes ? page.clock(page.details.resumePositionTicks) : ""]
                        .filter((part) => part.length > 0).join(" · ")
                    onClicked: page.details.resumePositionTicks > 0 ? page.details.resume() : page.details.play()
                }
                ToggleIconButton {
                    objectName: "favoriteButton"
                    implicitWidth: parent.buttonHeight
                    implicitHeight: parent.buttonHeight
                    on: page.details !== null && page.details.favorite
                    iconSource: on ? Icons.favorite : Icons.favoriteBorder
                    toolTipText: on ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                    onClicked: page.details.toggleFavorite()
                }
                ToggleIconButton {
                    objectName: "playedButton"
                    implicitWidth: parent.buttonHeight
                    implicitHeight: parent.buttonHeight
                    on: page.details !== null && page.details.played
                    iconSource: Icons.check
                    toolTipText: on ? qsTr("Mark as not watched") : qsTr("Mark as watched")
                    onClicked: page.details.togglePlayed()
                }
                DownloadActions {
                    id: downloadActions
                    objectName: "downloadActions"
                    compact: true
                    buttonHeight: parent.buttonHeight
                    itemId: page.details ? page.details.itemId : ""
                    itemType: page.loaded ? page.details.type : ""
                    itemName: page.title
                }
                IconButton {
                    id: moreButton
                    objectName: "itemMoreButton"
                    square: true
                    implicitWidth: parent.buttonHeight
                    implicitHeight: parent.buttonHeight
                    iconSource: Icons.more
                    toolTipText: qsTr("More actions")
                    toolTipSuppressed: moreMenu.visible || versionMenu.visible
                    onClicked: moreMenu.open()

                    // The version in use, by its name.
                    readonly property string version: {
                        if (!page.details) return ""
                        const list = page.details.versions
                        for (let i = 0; i < list.length; ++i)
                            if (list[i].id === page.details.versionId) return list[i].name
                        return list.length > 0 ? list[0].name : ""
                    }
                    // What the menu offers here: { key, label, icon }.
                    readonly property var actions: {
                        const d = page.details
                        const out = []
                        if (!d)
                            return out
                        if (d.resumePositionTicks > 0)
                            out.push({ key: "start", label: qsTr("Play from the start"), icon: Icons.fromStart })
                        if (d.hasTrailer)
                            out.push({ key: "trailer", label: qsTr("Trailer"), icon: Icons.play })
                        if (d.versions.length > 1)
                            out.push({ key: "version", label: qsTr("Version: %1").arg(version), icon: Icons.tune })
                        if (page.inSeries)
                            out.push({ key: "series", label: qsTr("Go to series"), icon: Icons.tv })
                        if (downloadActions.canDelete)
                            out.push({ key: "deleteDownload", label: downloadActions.deleteText, icon: Icons.remove })
                        out.push({ key: "refresh", label: qsTr("Refresh"), icon: Icons.retry })
                        return out
                    }
                    PopupMenu {
                        id: moreMenu
                        objectName: "itemMoreMenu"
                        anchorItem: moreButton
                        entries: moreButton.actions.map((a) => a.label)
                        icons: moreButton.actions.map((a) => a.icon)
                        onActivated: (index) => {
                            const d = page.details
                            switch (moreButton.actions[index].key) {
                            case "start": d.play(); break
                            case "trailer":
                                // A trailer on the server plays here; one on
                                // the web opens in the browser.
                                if (!d.playTrailer()) Qt.openUrlExternally(d.remoteTrailerUrl)
                                break
                            case "version": Qt.callLater(versionMenu.open); break
                            case "series": Navigator.navigate(Library.routeFor(d.seriesId, "Series")); break
                            case "deleteDownload": downloadActions.deleteDownload(); break
                            case "refresh": d.reload(); break
                            }
                        }
                    }
                    PopupMenu {
                        id: versionMenu
                        objectName: "versionMenu"
                        anchorItem: moreButton
                        entries: page.details ? page.details.versions.map(v => v.name) : []
                        currentIndex: {
                            const list = page.details ? page.details.versions : []
                            for (let i = 0; i < list.length; ++i)
                                if (list[i].id === page.details.versionId) return i
                            return 0
                        }
                        onActivated: (index) => page.details.versionId = page.details.versions[index].id
                    }
                }
            }

            // The film or series on other sites, in the browser: in the
            // header, where they are seen without scrolling.
            Flow {
                objectName: "externalLinks"
                width: parent.width
                spacing: Theme.spacingSmall
                visible: linkRepeater.count > 0
                Repeater {
                    id: linkRepeater
                    model: page.details ? page.details.externalLinks : []
                    ExternalLinkButton {}
                }
            }
        }

        // --- Below the backdrop --------------------------------------------
        Column {
            id: main
            x: Theme.pageMargin
            y: info.y + info.height + Theme.spacingHuge + Theme.spacing
            width: flick.width - 2 * Theme.pageMargin
            spacing: Theme.spacingHuge + Theme.spacing

            // Seasons and episodes.
            Column {
                id: episodesSection
                objectName: "episodeList"
                visible: page.hasEpisodes
                width: parent.width
                spacing: Theme.spacingLarge

                // How many episodes of the season shown, and how many are
                // watched.
                readonly property var season: page.isSeries ? seasons.currentItem : null
                readonly property int total: episodes.total
                readonly property int unwatched: total - episodes.watched
                readonly property string seasonId: page.isSeries ? (page.details ? page.details.seasonId : "")
                                                                 : (page.details ? page.details.itemId : "")

                Item {
                    width: parent.width
                    height: Math.max(seasonsFrame.visible ? seasonsFrame.height : 0, markSeason.height)

                    // Seasons as tabs, with their numbers of episodes.
                    Rectangle {
                        id: seasonsFrame
                        objectName: "seasonTabsFrame"
                        readonly property int padding: 5
                        visible: page.isSeries && seasons.count > 0
                        width: seasons.width + 2 * padding
                        height: seasons.height + 2 * padding
                        radius: Theme.radiusLarge + 2
                        color: Qt.alpha(Theme.text, 0.04)
                        border.width: 1
                        border.color: Theme.glassBorder

                        ListView {
                            id: seasons
                            objectName: "seasonTabs"
                            // Up or Down into the tabs lands on the chosen
                            // season (SpatialNavigation).
                            readonly property bool enterAtCurrent: true
                            x: seasonsFrame.padding
                            y: seasonsFrame.padding
                            width: Math.min(contentWidth, episodesSection.width - watchedRow.width - Theme.spacingHuge)
                            height: Theme.controlHeight + 4
                            orientation: ListView.Horizontal
                            spacing: 2
                            clip: true
                            keyNavigationEnabled: true
                            activeFocusOnTab: true
                            highlightFollowsCurrentItem: false
                            boundsBehavior: Flickable.StopAtBounds
                            model: page.details ? page.details.seasons : null
                            currentIndex: page.details && page.details.seasons ? Math.max(0, page.details.seasons.rowOf(page.details.seasonId)) : 0
                            delegate: SeasonTab {
                                objectName: "seasonTab_" + index
                                selected: page.details !== null && page.details.seasonId === itemId
                                onClicked: page.details.seasonId = itemId
                            }
                        }
                    }

                    Row {
                        id: watchedRow
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: Theme.spacing
                        Text {
                            objectName: "seasonWatched"
                            anchors.verticalCenter: parent.verticalCenter
                            visible: episodesSection.total > 0
                            text: qsTr("%1 of %2 watched").arg(Math.max(0, episodesSection.total - episodesSection.unwatched)).arg(episodesSection.total)
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontSizeBody
                            font.weight: Theme.fontWeightBold
                        }
                        ActionButton {
                            id: markSeason
                            objectName: "markSeasonButton"
                            visible: episodesSection.seasonId.length > 0 && episodesSection.total > 0
                            readonly property bool allWatched: episodesSection.unwatched === 0
                            iconSource: Icons.check
                            text: allWatched ? qsTr("Mark season unwatched") : qsTr("Mark season watched")
                            onClicked: {
                                const favorite = episodesSection.season ? episodesSection.season.favorite === true : false
                                Library.setPlayed(episodesSection.seasonId, !allWatched, favorite)
                                refreshSoon.restart()
                            }
                        }
                    }
                    // The server marks the episodes; the page shows them after.
                    Timer {
                        id: refreshSoon
                        interval: 1200
                        onTriggered: if (page.details) page.details.reload()
                    }
                }

                // A long season in ranges of episodes: a row that scrolls,
                // with arrows at its ends for the pointer when it does not
                // fit (keys and a gamepad scroll it by moving along).
                Item {
                    id: rangeBar
                    objectName: "episodeRanges"
                    visible: episodes.rangeCount > 1
                    width: parent.width
                    height: Theme.tvMode ? 44 : 32
                    readonly property bool scrolls: ranges.contentWidth > width + 1

                    function page(direction) {
                        rangeScroll.to = Math.max(ranges.originX, Math.min(ranges.originX + ranges.contentWidth - ranges.width,
                                                                         ranges.contentX + direction * ranges.width * 0.8))
                        rangeScroll.restart()
                    }
                    NumberAnimation {
                        id: rangeScroll
                        target: ranges
                        property: "contentX"
                        duration: Theme.durationSlow
                        easing.type: Theme.easing
                    }

                    IconButton {
                        objectName: "episodeRangesPrevious"
                        visible: rangeBar.scrolls && !Theme.tvMode
                        anchors.left: parent.left
                        width: parent.height
                        height: parent.height
                        square: true
                        focusPolicy: Qt.NoFocus
                        enabled: ranges.contentX > ranges.originX + 1
                        iconSource: Icons.left
                        toolTipText: qsTr("Scroll left")
                        onClicked: rangeBar.page(-1)
                    }

                    ListView {
                        id: ranges
                        objectName: "episodeRangeTabs"
                        readonly property bool enterAtCurrent: true
                        readonly property real arrowRoom: rangeBar.scrolls && !Theme.tvMode ? rangeBar.height + Theme.spacingSmall : 0
                        x: arrowRoom
                        width: parent.width - 2 * arrowRoom
                        height: parent.height
                        orientation: ListView.Horizontal
                        spacing: Theme.spacingSmall
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        highlightFollowsCurrentItem: false
                        model: episodes.rangeCount
                        // Every tab made (they are small and few): their
                        // widths differ, and an estimated contentWidth would
                        // cut the last one at the end.
                        cacheBuffer: 20000
                        currentIndex: episodes.range
                        // The chosen range comes into view.
                        readonly property int chosen: episodes.range
                        function showChosen() {
                            if (chosen >= 0 && chosen < count)
                                positionViewAtIndex(chosen, ListView.Contain)
                        }
                        onChosenChanged: Qt.callLater(showChosen)
                        onCountChanged: Qt.callLater(showChosen)
                        onWidthChanged: Qt.callLater(showChosen)

                        // Shift + wheel scrolls it sideways (as a row of cards).
                        WheelHandler {
                            orientation: Qt.Vertical
                            acceptedModifiers: Qt.ShiftModifier
                            target: null
                            onWheel: (event) => ranges.flick(event.angleDelta.y * 8, 0)
                        }

                        delegate: T.AbstractButton {
                            id: rangeTab
                            required property int index
                            readonly property bool selected: index === episodes.range
                            objectName: "episodeRange_" + index
                            implicitWidth: rangeText.implicitWidth + 28
                            height: ListView.view.height
                            focusPolicy: Qt.StrongFocus
                            hoverEnabled: true
                            Accessible.role: Accessible.PageTab
                            Accessible.name: rangeText.text
                            Keys.onReturnPressed: rangeTab.clicked()
                            Keys.onEnterPressed: rangeTab.clicked()
                            onClicked: episodes.range = index
                            // Moving along by keys scrolls the row.
                            onActiveFocusChanged: if (activeFocus) ranges.positionViewAtIndex(index, ListView.Contain)
                            contentItem: Text {
                                id: rangeText
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                text: (page.rangeStart(rangeTab.index) + 1) + "–" + page.rangeEnd(rangeTab.index, episodes.total)
                                color: rangeTab.selected || rangeTab.hovered ? Theme.text : Theme.textSecondary
                                font.pixelSize: Theme.fontSizeSmall
                                font.weight: Theme.fontWeightBold
                            }
                            background: Rectangle {
                                radius: Theme.radius
                                color: rangeTab.selected ? Qt.alpha(Theme.text, 0.12) : rangeTab.hovered ? Qt.alpha(Theme.text, 0.05) : "transparent"
                                border.width: 1
                                border.color: Theme.glassBorder
                                FocusFrame { shown: rangeTab.visualFocus; inset: 0 }
                            }
                        }
                    }

                    IconButton {
                        objectName: "episodeRangesNext"
                        visible: rangeBar.scrolls && !Theme.tvMode
                        anchors.right: parent.right
                        width: parent.height
                        height: parent.height
                        square: true
                        focusPolicy: Qt.NoFocus
                        enabled: ranges.contentX + ranges.width < ranges.originX + ranges.contentWidth - 1
                        iconSource: Icons.right
                        toolTipText: qsTr("Scroll right")
                        onClicked: rangeBar.page(1)
                    }
                }

                // The episodes, four across on a wide page, growing down.
                Grid {
                    id: episodeGrid
                    width: parent.width
                    columns: width >= 1100 ? 4 : width >= 760 ? 3 : 2
                    columnSpacing: Theme.spacingLarge
                    rowSpacing: Theme.spacingHuge
                    readonly property real cardWidth: Math.floor((width - (columns - 1) * columnSpacing) / columns)

                    Repeater {
                        id: episodes
                        objectName: "episodes"
                        // The whole season (the grid shows one range of it).
                        readonly property var all: page.details ? page.details.episodes : null
                        readonly property int total: all ? all.count : 0
                        // The range shown of a long season.
                        property int range: 0
                        // How many are watched, kept up by the model.
                        readonly property int watched: all ? all.playedCount : 0
                        readonly property int rangeCount: page.rangeCountFor(total)
                        // Only the range shown has cards (and loads stills):
                        // a season of 600 episodes makes 24.
                        model: ItemRangeModel {
                            sourceModel: episodes.all
                            offset: page.rangeStart(episodes.range)
                            limit: page.rangeEnd(episodes.range, episodes.total) - offset
                        }
                        function openAtNext() {
                            const at = all ? all.firstUnplayedRow() : 0
                            range = Math.max(0, Math.min(rangeCount - 1, Math.floor(at / page.rangeSize)))
                        }
                        EpisodeCard {
                            cardWidth: episodeGrid.cardWidth
                            firstRow: episodes.range * page.rangeSize
                            onPlayClicked: page.details.playEpisode(episodes.range * page.rangeSize + index)
                        }
                    }
                    // A new season opens at the range of its first episode
                    // not watched.
                    Connections {
                        target: episodes.all
                        function onCountChanged() { Qt.callLater(episodes.openAtNext) }
                    }
                }
            }

            // Cast and crew: a row like the others, with its scroll arrows.
            CardRow {
                id: cast
                objectName: "castSection"
                width: parent.width
                visible: cast.count > 0
                title: qsTr("Cast and crew")
                cardHeight: Theme.tvMode ? 250 : 180
                model: page.details ? page.details.people.slice(0, 30) : []
                delegate: PersonChip {
                    onClicked: if (modelData.id.length > 0) Navigator.navigate(Library.routeFor(modelData.id, "Person"))
                }
            }

            // Audio and subtitles, then the film or series on other sites
            // (opened in the browser).
            Column {
                id: detailsTable
                objectName: "detailsSection"
                width: parent.width
                spacing: Theme.spacing
                readonly property var rows: {
                    const d = page.details
                    if (!d)
                        return []
                    const out = []
                    // The studio, genres and quality are in the header
                    // already; audio and subtitles too beside it when wide.
                    if (facts.visible)
                        return out
                    if (d.audioLanguages.length > 0) out.push({ label: qsTr("Audio"), value: d.audioLanguages.join(", ") })
                    if (d.subtitleLanguages.length > 0) out.push({ label: qsTr("Subtitles"), value: d.subtitleLanguages.join(", ") })
                    return out
                }
                visible: rows.length > 0

                SectionHeader { text: qsTr("Details") }

                Grid {
                    columns: 2
                    columnSpacing: Theme.spacingHuge
                    rowSpacing: Theme.spacingSmall
                    Repeater {
                        model: detailsTable.rows.length * 2
                        Text {
                            required property int index
                            readonly property var row: detailsTable.rows[Math.floor(index / 2)]
                            readonly property bool isLabel: index % 2 === 0
                            width: isLabel ? (Theme.tvMode ? 200 : 120) : Math.min(main.width - 170, 640)
                            text: isLabel ? row.label : row.value
                            color: isLabel ? Theme.textDisabled : Theme.text
                            font.pixelSize: Theme.fontSizeBody
                            font.weight: isLabel ? Theme.fontWeightNormal : Theme.fontWeightBold
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            CardRow {
                objectName: "extrasRow"
                width: parent.width
                height: implicitHeight
                visible: count > 0
                title: qsTr("Trailers and extras")
                model: page.details ? page.details.extras : null
                delegate: ItemCard { playOnClick: true }
            }

            CardRow {
                objectName: "collectionsRow"
                width: parent.width
                height: implicitHeight
                visible: count > 0
                title: qsTr("In collections")
                model: page.details ? page.details.collections : null
                delegate: ItemCard {}
            }

            CardRow {
                objectName: "similarRow"
                width: parent.width
                height: implicitHeight
                visible: count > 0
                title: qsTr("More like this")
                model: page.details ? page.details.similar : null
                delegate: ItemCard {}
            }
        }
    }

    // A text button ("More" under a long description).
    component LinkButton: ActionButton {
        id: link
        leftPadding: 0
        rightPadding: 0
        implicitHeight: Theme.fontSizeBody + Theme.spacingSmall
        background: Item {
            implicitWidth: 10
            FocusFrame { shown: link.visualFocus }
        }
    }

    // A season's tab: its name and number of episodes, filled when it is
    // the one shown.
    component SeasonTab: T.ItemDelegate {
        id: tab
        required property int index
        required property string itemId
        required property string name
        required property var indexNumber
        readonly property string label: page.seasonLabel(indexNumber, name)
        required property var childCount
        required property var unplayedCount
        required property bool favorite
        property bool selected: false
        height: ListView.view ? ListView.view.height : Theme.controlHeight
        implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset, implicitContentWidth + leftPadding + rightPadding)
        leftPadding: 14
        rightPadding: 14
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Accessible.name: label
        Accessible.role: Accessible.PageTab
        Keys.onReturnPressed: tab.clicked()
        Keys.onEnterPressed: tab.clicked()
        contentItem: Row {
            spacing: Theme.spacingSmall
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: tab.label
                color: tab.selected || tab.hovered ? Theme.text : Theme.textSecondary
                font.pixelSize: Theme.fontSizeBody
                font.weight: Theme.fontWeightBold
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: (tab.childCount || 0) > 0
                text: String(tab.childCount || 0)
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSizeSmall
                font.weight: Theme.fontWeightBold
            }
        }
        background: Rectangle {
            radius: Theme.radius + 3
            color: tab.selected ? Qt.alpha(Theme.text, 0.12) : tab.hovered ? Qt.alpha(Theme.text, 0.05) : "transparent"
            FocusFrame { shown: tab.visualFocus; inset: 0 }
        }
    }

    // A site with the film or series: a small badge with the site's icon
    // and name, opened in the browser. Quiet until pointed at or focused.
    component ExternalLinkButton: T.AbstractButton {
        id: linkButton
        required property var modelData
        // The site's mark, all drawn here and never fetched from the site
        // (that would tell every site which page is open): the icon bundled
        // in icons/sites, else the site's colour and letter (AniDB), and
        // for a site this list does not know the plain "web page" icon.
        readonly property var brand: ({
            shikimori: { icon: "icons/sites/shikimori.svg", color: "#e9ebef", ink: "#343434", mark: "S" },
            myanimelist: { icon: "icons/sites/myanimelist.svg", color: "#2e51a2", ink: "#ffffff", mark: "M" },
            anilist: { icon: "icons/sites/anilist.svg", color: "#02a9ff", ink: "#ffffff", mark: "A" },
            anidb: { color: "#2a4a7f", ink: "#ffffff", mark: "a" },
            tvdb: { icon: "icons/sites/tvdb.svg", color: "#6cd491", ink: "#10301c", mark: "tv" },
            tmdb: { icon: "icons/sites/tmdb.svg", color: "#0d253f", ink: "#01b4e4", mark: "tm" },
            imdb: { icon: "icons/sites/imdb.svg", color: "#f5c518", ink: "#000000", mark: "i" }
        })[modelData.site] || { color: "transparent", ink: Theme.text, mark: "" }
        // Which mark the badge is on: 0 the bundled icon, 2 the letter,
        // 3 the web page icon.
        property int markStage: brand.icon ? 0 : brand.mark.length > 0 ? 2 : 3
        readonly property bool lit: hovered || visualFocus || down
        objectName: "externalLink_" + modelData.site
        leftPadding: Theme.tvMode ? 6 : 4
        rightPadding: Theme.tvMode ? 12 : 9
        implicitWidth: leftPadding + linkRow.implicitWidth + rightPadding
        implicitHeight: Theme.tvMode ? 36 : 26
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Accessible.role: Accessible.Link
        Accessible.name: modelData.label
        Keys.onReturnPressed: linkButton.clicked()
        Keys.onEnterPressed: linkButton.clicked()
        onClicked: Qt.openUrlExternally(modelData.url)
        contentItem: Row {
            id: linkRow
            spacing: Theme.tvMode ? 8 : 6
            Item {
                anchors.verticalCenter: parent.verticalCenter
                width: height
                height: Theme.tvMode ? 24 : 18
                opacity: linkButton.lit ? 1 : 0.85
                Image {
                    id: siteIcon
                    objectName: "siteIcon"
                    visible: linkButton.markStage === 0 && status === Image.Ready
                    anchors.fill: parent
                    source: linkButton.markStage === 0 ? Qt.resolvedUrl(linkButton.brand.icon) : ""
                    sourceSize.width: width * 2
                    sourceSize.height: height * 2
                    smooth: true
                    onStatusChanged: if (status === Image.Error) linkButton.markStage = linkButton.brand.mark.length > 0 ? 2 : 3
                }
                Icon {
                    objectName: "siteGlobe"
                    visible: linkButton.markStage === 3
                    anchors.fill: parent
                    size: parent.height
                    source: Icons.globe
                    color: Theme.text
                }
                Rectangle {
                    objectName: "siteLetter"
                    visible: linkButton.markStage === 2
                    anchors.fill: parent
                    radius: Theme.tvMode ? 6 : 5
                    color: linkButton.brand.color
                    Text {
                        anchors.centerIn: parent
                        text: linkButton.brand.mark
                        color: linkButton.brand.ink
                        font.pixelSize: Theme.tvMode ? 13 : 10
                        font.weight: Theme.fontWeightHeavy
                    }
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: linkButton.modelData.label
                color: linkButton.lit ? Theme.text : Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall
                font.weight: Theme.fontWeightBold
            }
        }
        background: Rectangle {
            radius: Theme.tvMode ? 9 : 7
            color: Qt.alpha(Theme.text, linkButton.down ? 0.16 : linkButton.lit ? 0.11 : 0.05)
            border.width: 1
            border.color: Qt.alpha(Theme.text, linkButton.lit ? 0.18 : 0.08)
            Behavior on color { ColorAnimation { duration: 120 } }
            FocusFrame { shown: linkButton.visualFocus; inset: 0 }
        }
        ToolTipLabel {
            text: qsTr("Open on %1").arg(linkButton.modelData.label)
            shown: linkButton.hovered && !linkButton.down
        }
    }

    // A person of the cast: a round photo (or the initial), the name and
    // the role.
    component PersonChip: T.AbstractButton {
        id: person
        required property var modelData
        // As wide as the photo: the first circle lines up with the
        // section title above it.
        width: Theme.tvMode ? 130 : 96
        height: ListView.view ? ListView.view.height : 150
        focusPolicy: Qt.StrongFocus
        Accessible.name: modelData.name
        Keys.onReturnPressed: person.clicked()
        Keys.onEnterPressed: person.clicked()
        contentItem: Column {
            spacing: Theme.spacingSmall
            Rectangle {
                id: photo
                anchors.horizontalCenter: parent.horizontalCenter
                width: Theme.tvMode ? 130 : 96
                height: width
                radius: width / 2
                color: Theme.surfaceRaised
                // Cut round by a mask (a plain mask, no blur).
                Image {
                    id: photoImage
                    objectName: "personPhoto"
                    anchors.fill: parent
                    source: String(person.modelData.imageUrl || "").length > 0 ? Library.image(person.modelData.imageUrl) : ""
                    sourceSize.width: photo.width * 2
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    // Not bound to the status: when the window moves to a
                    // screen with another scale, Qt reloads the picture at
                    // the new size, and a layer turned off there deletes
                    // its items while Qt still walks them (a crash).
                    layer.enabled: String(source).length > 0
                    layer.effect: MultiEffect {
                        maskEnabled: true
                        maskSource: roundMask
                        maskThresholdMin: 0.5
                        maskSpreadAtMin: 1.0
                    }
                }
                Item {
                    id: roundMask
                    anchors.fill: photoImage
                    layer.enabled: true
                    visible: false
                    Rectangle {
                        anchors.fill: parent
                        radius: width / 2
                        color: "black"
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: "transparent"
                    border.width: 1
                    border.color: person.hovered ? Theme.accent : Theme.glassBorder
                }
                Text {
                    anchors.centerIn: parent
                    visible: photoImage.status !== Image.Ready
                    text: person.modelData.name.length > 0 ? person.modelData.name.charAt(0).toUpperCase() : ""
                    color: Theme.textDisabled
                    font.pixelSize: Theme.fontSizeTitle
                }
            }
            Text {
                width: person.width
                horizontalAlignment: Text.AlignHCenter
                text: person.modelData.name
                color: Theme.text
                font.pixelSize: Theme.fontSizeSmall
                font.weight: Theme.fontWeightBold
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Text {
                width: person.width
                horizontalAlignment: Text.AlignHCenter
                visible: text.length > 0
                text: page.roleName(person.modelData.role || "")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall
                elide: Text.ElideRight
            }
        }
        background: FocusFrame { shown: person.visualFocus }
    }
}

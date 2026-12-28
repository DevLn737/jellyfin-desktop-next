pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Library

// The banner at the top of the home page: one featured film or series at a
// time (HomeModel.featured: the last few things the user started, then a
// couple of new ones nobody started). A line saying why it is here
// ("Continue watching", "Next episode", "New"), the logo or the title, one
// line of score, year, genres, length and age rating, two lines of the
// description, then Play or Resume as a pill (with the part left to watch)
// and round favorite and Details buttons (watched is on the item's page).
// The next item comes by itself every few seconds, also in TV mode and with
// simplified effects; it stays put while the pointer is over the banner or
// the focus is on it (the user is reading or choosing), and a press starts
// the wait again. The thin bars at the right choose one, also
// by focusing them, so Left and Right along them go through the items.
//
// The backdrop is not drawn here: the page draws it behind its rows
// (HeroBackdrop), wider than the margins, from `current`.
FocusScope {
    id: banner

    property var model: null
    property int current: 0
    readonly property int count: slides.count
    // Seconds per item when it changes by itself.
    property int interval: 8000
    // Room kept free: above the banner's top, the row that overlaps its
    // bottom, and the page margin beside it.
    property real topInset: 0
    property real bottomInset: Theme.spacingHuge
    property real sideInset: 0

    implicitHeight: Theme.compact ? 340 : Theme.tvMode ? 520 : 440
    activeFocusOnTab: false
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Featured")

    onCountChanged: if (current >= count) current = 0

    function show(index) {
        if (count === 0)
            return
        const hadFocus = banner.activeFocus
        current = (index + count) % count
        if (hadFocus) {
            const slide = slides.itemAt(current)
            if (slide)
                slide.focusPrimary()
        }
    }

    // Called on any sign of the user: the next change waits a full interval.
    function postpone() {
        if (timer.running) {
            timer.restart()
            fill.restart()
        }
    }

    // Holds the next item back while the pointer is over the banner.
    HoverHandler {
        id: hover
    }
    // A press anywhere on the banner, buttons included (a passive grab):
    // the next change waits a full interval.
    PointHandler {
        acceptedButtons: Qt.AllButtons
        onActiveChanged: if (active) banner.postpone()
    }

    Timer {
        id: timer
        objectName: "heroTimer"
        interval: banner.interval
        repeat: true
        // Not while the pointer or the focus is on the banner: the user is
        // reading or choosing there.
        running: banner.count > 1 && banner.visible && !banner.activeFocus && !hover.hovered
                 && Qt.application.state === Qt.ApplicationActive
        onTriggered: banner.current = (banner.current + 1) % banner.count
    }

    Repeater {
        id: slides
        model: banner.model

        delegate: FocusScope {
            id: slide

            required property int index
            required property string itemId
            required property string name
            required property string type
            required property string subtitle
            required property string seriesId
            required property string seriesName
            required property string overview
            required property var year
            required property var genres
            required property string officialRating
            required property var runTimeTicks
            required property var playbackPositionTicks
            required property real progress
            required property bool favorite
            required property bool played
            required property var logoUrl
            required property string featuredReason
            required property var communityRating
            required property int childCount

            readonly property bool shown: index === banner.current
            readonly property bool isEpisode: type === "Episode"
            readonly property bool resumable: (playbackPositionTicks || 0) > 0
            readonly property string title: isEpisode && seriesName.length > 0 ? seriesName : name

            function focusPrimary() { playButton.forceActiveFocus() }

            objectName: "heroSlide_" + index
            anchors.fill: parent
            focus: shown
            enabled: shown
            opacity: shown ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.durationSlow; easing.type: Theme.easing } }

            function clock(ticks) {
                const total = Math.floor(ticks / 10000000)
                const h = Math.floor(total / 3600)
                const m = Math.floor((total % 3600) / 60)
                const s = total % 60
                const pad = (n) => n < 10 ? "0" + n : "" + n
                return h > 0 ? h + ":" + pad(m) + ":" + pad(s) : m + ":" + pad(s)
            }

            Column {
                id: info
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.bottomMargin: banner.bottomInset
                width: Math.min(parent.width - Theme.spacingHuge * 3, Theme.tvMode ? 1000 : 760)
                spacing: Theme.spacing

                // Why it is here: "Continue watching · S1:E3 «Name»".
                Text {
                    objectName: "heroEyebrow"
                    width: parent.width
                    text: {
                        let reason = slide.featuredReason === "resume" ? qsTr("Continue watching")
                                   : slide.featuredReason === "nextUp" ? qsTr("Next episode")
                                   : qsTr("New")
                        if (slide.isEpisode && slide.subtitle.length > 0)
                            reason += " · " + slide.subtitle + (slide.name.length > 0 ? " «" + slide.name + "»" : "")
                        return reason
                    }
                    color: Theme.link
                    font.pixelSize: Theme.fontSizeBody
                    font.weight: Theme.fontWeightBold
                    elide: Text.ElideRight
                }

                TitleLogo {
                    objectName: "heroTitle"
                    width: parent.width
                    text: slide.title
                    source: String(slide.logoUrl || "").length > 0 ? Library.image(slide.logoUrl) : ""
                    maxWidth: Math.min(parent.width, Theme.tvMode ? 760 : 600)
                    // A logo stays a mark, not a wall: at most 120 px (TV 180).
                    maxHeight: Theme.compact ? 96 : Theme.tvMode ? 180 : 120
                    fontSize: Theme.compact || banner.height < 640 ? Theme.fontSizeDisplay : Theme.fontSizeHero
                    fontWeight: Theme.fontWeightHeavy
                }

                // One quiet line: "★ 7.9 · 2023 · Drama, Mystery · 48 min · 16+".
                Row {
                    objectName: "heroMeta"
                    width: parent.width
                    spacing: Theme.spacingSmall
                    readonly property var parts: {
                        const out = []
                        if (slide.year) out.push(String(slide.year))
                        if (slide.genres && slide.genres.length > 0 && !Theme.compact)
                            out.push(slide.genres.slice(0, 2).join(", "))
                        if (slide.type === "Series") {
                            if (slide.childCount > 0) out.push(qsTr("%n season(s)", "", slide.childCount))
                        } else {
                            const length = Library.formatRunTime(slide.runTimeTicks || 0)
                            if (length.length > 0) out.push(length)
                        }
                        if (slide.officialRating.length > 0) out.push(slide.officialRating)
                        return out
                    }
                    Row {
                        id: heroScore
                        objectName: "heroScore"
                        visible: (slide.communityRating || 0) > 0
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            source: Icons.star
                            size: Math.round(Theme.fontSizeBody * 1.1)
                        }
                        Text {
                            text: Number(slide.communityRating || 0).toLocaleString(Qt.locale(), "f", 1)
                                  + (heroMetaText.text.length > 0 ? "  ·" : "")
                            color: Theme.text
                            opacity: 0.86
                            font.pixelSize: Theme.fontSizeBody
                            font.weight: Theme.fontWeightBold
                        }
                    }
                    Text {
                        id: heroMetaText
                        objectName: "heroMetaText"
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - (heroScore.visible ? heroScore.width + parent.spacing : 0))
                        text: parent.parts.join("  ·  ")
                        color: Theme.text
                        opacity: 0.86
                        font.pixelSize: Theme.fontSizeBody
                        elide: Text.ElideRight
                    }
                }

                Text {
                    objectName: "heroOverview"
                    width: Math.min(parent.width, Theme.tvMode ? 900 : 640)
                    visible: text.length > 0 && !Theme.compact
                    text: slide.overview
                    color: Theme.text
                    opacity: 0.78
                    font.pixelSize: Theme.fontSizeBody
                    lineHeight: Theme.bodyLineHeight
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }

                Item { width: 1; height: Theme.spacingSmall }

                Row {
                    spacing: Theme.spacing
                    readonly property int buttonHeight: Theme.tvMode ? 72 : Theme.compact ? Theme.controlHeight : 48

                    ActionButton {
                        id: playButton
                        objectName: "heroPlay"
                        primary: true
                        pill: true
                        focus: true
                        implicitHeight: parent.buttonHeight
                        leftPadding: Theme.spacingHuge - 4
                        rightPadding: Theme.spacingHuge - 4
                        font.pixelSize: Theme.fontSizeLarge
                        iconSource: Icons.play
                        progress: slide.progress > 0 ? slide.progress : -1
                        // The verb, then quieter where it resumes: "Resume  12:40".
                        text: slide.resumable ? qsTr("Resume") : qsTr("Play")
                        detail: slide.resumable ? slide.clock(slide.playbackPositionTicks) : ""
                        onClicked: {
                            // A series plays from its own page's choice (next up).
                            if (slide.type === "Series")
                                Navigator.navigate(Library.routeFor(slide.itemId, slide.type))
                            else
                                Library.play(slide.itemId, slide.resumable ? slide.playbackPositionTicks : 0)
                        }
                    }
                    ToggleIconButton {
                        objectName: "heroFavorite"
                        round: true
                        implicitWidth: parent.buttonHeight
                        implicitHeight: parent.buttonHeight
                        iconSource: slide.favorite ? Icons.favorite : Icons.favoriteBorder
                        on: slide.favorite
                        toolTipText: slide.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                        onClicked: Library.setFavorite(slide.itemId, !slide.favorite)
                    }
                    IconButton {
                        objectName: "heroMore"
                        filled: true
                        implicitWidth: parent.buttonHeight
                        implicitHeight: parent.buttonHeight
                        iconSource: Icons.info
                        toolTipText: qsTr("Details")
                        onClicked: Navigator.navigate(slide.isEpisode && slide.seriesId.length > 0
                            ? Library.routeFor(slide.seriesId, "Series")
                            : Library.routeFor(slide.itemId, slide.type))
                    }
                }
            }
        }
    }

    // One thin bar per item; the current one is longer and fills while the
    // item waits for the next.
    Row {
        objectName: "heroDots"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: banner.bottomInset + Theme.spacing
        spacing: Theme.spacingTiny
        visible: banner.count > 1
        Repeater {
            model: banner.count
            T.AbstractButton {
                id: dot
                required property int index
                readonly property bool active: index === banner.current
                width: active ? (Theme.tvMode ? 72 : 48) : (Theme.tvMode ? 36 : 24)
                height: Theme.tvMode ? 32 : 20
                focusPolicy: Qt.StrongFocus
                activeFocusOnTab: true
                Accessible.name: qsTr("Item %1 of %2").arg(index + 1).arg(banner.count)
                onClicked: banner.current = index
                onActiveFocusChanged: if (activeFocus) banner.current = index
                Keys.onReturnPressed: banner.current = index
                Keys.onEnterPressed: banner.current = index
                Behavior on width { NumberAnimation { duration: Theme.durationNormal } }
                Rectangle {
                    anchors.centerIn: parent
                    width: parent.width - 4
                    height: Theme.tvMode ? 5 : 3
                    radius: height / 2
                    color: Qt.alpha(Theme.text, dot.active ? 0.3 : dot.hovered ? 0.6 : 0.3)
                    Rectangle {
                        objectName: "heroDotFill"
                        visible: dot.active
                        width: parent.width * (timer.running ? banner.elapsed : 1)
                        height: parent.height
                        radius: parent.radius
                        color: Theme.text
                    }
                }
                FocusFrame { shown: dot.visualFocus; radius: Theme.radiusSmall }
            }
        }
    }

    // How much of the wait for the next item has passed (0 to 1).
    property real elapsed: 0
    NumberAnimation {
        id: fill
        target: banner
        property: "elapsed"
        from: 0
        to: 1
        duration: banner.interval
        running: timer.running
    }
    onCurrentChanged: if (fill.running) fill.restart()
}

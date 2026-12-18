pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Group
import Jfd.Ui.Player

// The player: video under an on-screen display that hides after a few
// seconds without the mouse. Top: back, title and the group indicator.
// Bottom: the timeline; on the left the previous episode, play/pause, the
// next episode and the chapters, the jumps and the volume; on the right
// the track menu, the speed, the episode list, the player settings, picture in
// picture and fullscreen. Each menu opens over its own button. A skip button
// shows during intros and credits.
//
// Keys: Space or K play/pause, ←/→ ∓10 s, ↑/↓ volume, M mute, F fullscreen,
// S skip, N next, E episodes, P picture in picture, A audio, C subtitles, J/L subtitle delay ∓0.1 s,
// Shift+J/L audio delay, Esc back.
//
// TV mode: the display is a focus mode. Hidden, or with nothing on it
// focused, Left and Right seek (held: faster and faster, one seek when let
// go), Up and Down show it with the timeline focused and Select plays or
// pauses; shown, the arrows move between its controls. The menus are one row of named buttons
// (Episodes, Chapters, Subtitles, Audio, Speed, Settings). Back closes a menu, then the
// display, then the player. On a Live TV channel: Page Up / Channel
// Up (and a gamepad's LB) the next channel, Page Down / Channel Down (RB) the
// one before; N the next channel.
//
// A gamepad without TV mode (Theme.focusDriven) gets TV mode's keys: Up and
// Down focus the display, whose controls, menus included, the arrows then
// reach; Select plays or pauses, Back closes a menu, the display, then the
// player. The layout (the icon buttons, their sizes) stays the desktop's.
// A keyboard keeps its keys (Up and Down: volume) until a gamepad is used.
// Menu (a gamepad's View) opens and closes the player settings.
RoutePage {
    id: page

    // Everything on the video, the controls included, keeps the dark palette
    // in every theme (see Theme.colorsFor).
    readonly property var colorScope: Overlay.colors

    readonly property var player: PlayerSession
    readonly property bool fullscreen: Window.window !== null && Window.window.visibility === Window.FullScreen
    property bool osdVisible: true
    // "audio", "subtitles", "speed", "tune", "episodes", "chapters" or "".
    property string openMenu: ""
    // How much the row of buttons leaves out: the window's width sets the
    // least (PiP below 960, the volume slider and the subtitles' name below
    // 900, the chapters below 800, the steps and the duration below 720);
    // wider fonts or labels may leave out more, so the halves never meet.
    readonly property int widthLevel: width >= 960 ? 0 : width >= 900 ? 1 : width >= 800 ? 2 : width >= 720 ? 3 : 4
    property int fitLevel: 0
    readonly property int barLevel: Math.max(widthLevel, fitLevel)
    property bool fittingBar: false
    function fitBar() {
        if (fittingBar) return
        fittingBar = true
        fitLevel = 0
        leftControls.forceLayout()
        rightControls.forceLayout()
        while (fitLevel < 5 && leftControls.width + rightControls.width + Theme.spacingSmall > controlsRow.width) {
            fitLevel += 1
            leftControls.forceLayout()
            rightControls.forceLayout()
        }
        fittingBar = false
    }
    // The page the settings menu opens on ("subtitles" from the tracks menu).
    property string tunePage: ""
    // The settings menu was opened from the tracks menu: back from its page
    // goes back there.
    property bool tuneFromTracks: false
    // The statistics overlay (right-click on the video, or I).
    property bool statsShown: false
    readonly property bool osdShown: osdVisible || openMenu.length > 0 || player.paused || !player.active
    // The pointer is on a control (a button, a slider): the display stays
    // while someone uses it. On a bar's empty space it fades as over the
    // video.
    function controlHovered(item) {
        for (let i = 0; i < item.children.length; ++i) {
            const child = item.children[i]
            if (!child.visible || child === videoHost) continue
            if (child.hovered === true || controlHovered(child)) return true
        }
        return false
    }
    // Whether a single click on the video pauses it (playback/clickToPause):
    // in a room only when the setting says "always".
    readonly property bool clickPauses: player.clickToPause === "always"
                                        || (player.clickToPause !== "never" && !player.inGroup)
    // The hint about pausing in a room is shown once per player.
    property bool roomClickHinted: false

    title: player.title
    focus: true

    // The bar's buttons and the timeline take focus from Tab, never from a
    // click, so the player's keys (Space, arrows) keep working after a
    // click on them.
    // Where a click does nothing: the bars around the buttons, the gaps
    // between them and the menus. A click a little off a button (the
    // volume, the seek bar) must not reach the video and pause it, in a room
    // for everyone.
    component ClickShield: MouseArea {
        objectName: "clickShield"
        acceptedButtons: Qt.LeftButton
        onClicked: page.poke()
        onDoubleClicked: page.poke()
    }

    // The mouse wheel on a value (the speed, the volume): one step per
    // notch, up for more. A touchpad's exact scroll adds up to a step every
    // 40 px; natural scrolling counts the way the fingers move.
    component StepWheel: WheelHandler {
        id: stepWheel
        // Wheel units: 120 per notch.
        property real pending: 0
        signal stepped(int steps)
        target: null
        orientation: Qt.Vertical
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: (event) => {
            event.accepted = true
            let delta = event.pixelDelta.y !== 0 ? event.pixelDelta.y * 3 : event.angleDelta.y
            if (event.inverted) delta = -delta
            if (delta === 0) return
            if (pending !== 0 && (pending > 0) !== (delta > 0)) pending = 0
            pending += delta
            const steps = pending > 0 ? Math.floor(pending / 120) : Math.ceil(pending / 120)
            if (steps === 0) return
            pending -= steps * 120
            stepWheel.stepped(steps)
            page.poke()
        }
    }

    component OsdButton: IconButton {
        focusPolicy: Qt.TabFocus
    }
    // A step back or forward: a round arrow with the step's seconds in it.
    component StepButton: OsdButton {
        id: stepButton
        property int seconds
        contentItem: Item {
            Icon {
                id: stepIcon
                anchors.centerIn: parent
                size: Math.round(Theme.iconSize * 1.27)
                source: stepButton.iconSource
                color: Overlay.text
            }
            Text {
                anchors.centerIn: stepIcon
                text: stepButton.seconds
                color: Overlay.text
                // Three digits (up to 120 s) a little smaller.
                font.pixelSize: Math.round(stepIcon.size * (text.length > 2 ? 0.3 : 0.36))
                font.weight: Theme.fontWeightHeavy
                font.features: { "tnum": 1 }
            }
        }
    }
    // An icon with a short word beside it: the subtitles in use ("Rus").
    component LabelButton: OsdButton {
        id: labelButton
        property string label
        implicitWidth: labelButton.label.length > 0 ? labelRow.implicitWidth + Theme.spacingSmall + Theme.spacing
                                        : Theme.controlHeight
        contentItem: Item {
            Row {
                id: labelRow
                anchors.centerIn: parent
                spacing: Theme.spacingTiny + 2
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    source: labelButton.iconSource
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: labelButton.label.length > 0
                    text: labelButton.label
                    color: Overlay.text
                    font.pixelSize: Theme.fontSizeBody
                    font.weight: Theme.fontWeightBold
                }
            }
        }
    }

    // A closed menu gives the keys back to the page, focus-driven to the
    // button that opened it.
    onOpenMenuChanged: {
        if (openMenu !== "tune") tuneFromTracks = false
        if (openMenu.length > 0) return
        if (focusDriven && menuOpener && menuOpener.visible) menuOpener.forceActiveFocus(Qt.TabFocusReason)
        else page.forceActiveFocus()
        menuOpener = null
    }

    // TV mode: the layout (sizes, the named menu buttons, the safe area).
    readonly property bool tvMode: Theme.tvMode
    // TV mode or a gamepad in use: the keys move the focus (tvKey).
    readonly property bool focusDriven: Theme.focusDriven
    // TV mode keeps the controls out of the screen's outer 5 %.
    readonly property int safeX: Math.round(width * Theme.safeMargin)
    readonly property int safeY: Math.round(height * Theme.safeMargin)
    property Item menuOpener: null
    // A held Left or Right in TV mode: presses so far and where the one
    // seek goes once it is let go.
    property int holdCount: 0
    property real seekTarget: 0
    property bool seekPending: false
    // The display hides: the arrows seek again.
    onOsdShownChanged: if (!osdShown && focusDriven && osdFocused()) focusPage()

    // The keys to the page itself: the control inside that had the focus
    // lets it go (forceActiveFocus alone would give it back, the page being
    // a focus scope).
    function focusPage() {
        const focused = Window.activeFocusItem
        if (focused && focused !== page) focused.focus = false
        page.forceActiveFocus()
    }

    // Something on the display (a button, the timeline, a menu) has the
    // focus, not the page itself.
    function osdFocused() {
        const focused = Window.activeFocusItem
        if (!focused || focused === page) return false
        for (let item = focused.parent; item; item = item.parent)
            if (item === page) return true
        return false
    }

    // The arrows' seek: a press goes one step (Settings, Playback, Seek
    // step; 15 s by default); held, the steps grow to 30 then 60 s and the
    // timeline shows where, until let go.
    readonly property int stepSeconds: player.seekStep > 0 ? player.seekStep : 15

    function seekStep(direction, repeat) {
        if (player.live) return
        // A new press, or a repeat after the last hold ended.
        if (!repeat || !holdTimer.running) {
            holdCount = 0
            seekPending = false
            seekTarget = Math.max(0, Math.min(player.duration, player.position + stepSeconds * direction))
            player.seekBy(stepSeconds * direction)
            holdTimer.restart()
            return
        }
        holdCount++
        const step = holdCount < 10 ? stepSeconds : holdCount < 25 ? Math.max(30, stepSeconds) : Math.max(60, stepSeconds)
        seekTarget = Math.max(0, Math.min(player.duration, seekTarget + step * direction))
        seekPending = true
        notify(clock(seekTarget) + " / " + clock(player.duration))
        holdTimer.restart()
    }

    function commitSeek() {
        holdTimer.stop()
        holdCount = 0
        if (!seekPending) return
        seekPending = false
        player.seek(seekTarget)
    }

    // Up or Down: the display, with the timeline (a channel: play/pause)
    // focused.
    function focusOsd() {
        poke()
        if (timeline.visible) timeline.forceActiveFocus(Qt.TabFocusReason)
        else playPauseButton.forceActiveFocus(Qt.TabFocusReason)
    }

    // Left or Right along the row of buttons under the timeline, from the
    // control `from` in it; at either end the focus stays. False when
    // `from` is not in the row.
    function stepControls(from, direction) {
        const controls = []
        const collect = (item) => {
            for (let i = 0; i < item.children.length; ++i) {
                const child = item.children[i]
                if (!child.visible || !child.enabled) continue
                if (child.activeFocusOnTab) controls.push(child)
                else collect(child)
            }
        }
        collect(controlsRow)
        controls.sort((a, b) => a.mapToItem(null, 0, 0).x - b.mapToItem(null, 0, 0).x)
        const at = controls.indexOf(from)
        if (at < 0) return false
        const next = controls[at + direction]
        if (next) next.forceActiveFocus(Qt.TabFocusReason)
        poke()
        return true
    }

    // The first control of the open menu.
    function focusMenu() {
        const menu = openMenu === "episodes" ? sheetLoader.item
            : openMenu === "chapters" ? chapterLoader.item : menuLoader.item
        if (!menu) return
        if (menu.focusFirst !== undefined) {
            menu.focusFirst()
            return
        }
        const first = menu.nextItemInFocusChain(true)
        for (let item = first; item; item = item.parent) {
            if (item === menu) {
                first.forceActiveFocus(Qt.TabFocusReason)
                return
            }
        }
    }

    // TV mode's keys (also a gamepad's without it) before the others; true
    // when taken.
    function tvKey(event) {
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            seekStep(event.key === Qt.Key_Right ? 1 : -1, event.isAutoRepeat)
            return true
        case Qt.Key_Up:
        case Qt.Key_Down:
            focusOsd()
            return true
        // Select with nothing on the display focused: play or pause.
        case Qt.Key_Return:
        case Qt.Key_Enter:
        case Qt.Key_Select:
            player.togglePause()
            poke()
            return true
        case Qt.Key_Escape:
        case Qt.Key_Back:
            if (openMenu.length > 0) {
                openMenu = ""
            } else if (osdVisible || osdFocused()) {
                osdVisible = false
                osdTimer.stop()
                focusPage()
            } else {
                leave()
            }
            return true
        }
        return false
    }

    function clock(seconds) {
        const total = Math.max(0, Math.floor(seconds))
        const h = Math.floor(total / 3600)
        const m = Math.floor((total % 3600) / 60)
        const s = total % 60
        const pad = (n) => n < 10 ? "0" + n : "" + n
        return h > 0 ? h + ":" + pad(m) + ":" + pad(s) : m + ":" + pad(s)
    }

    // Hours and minutes in the system's style, never seconds: the clock and
    // the end time would otherwise change every second.
    function shortTime(date) {
        const format = Qt.locale().timeFormat(Locale.ShortFormat).replace(/[:.\s]*s{1,2}/g, "")
        return Qt.formatTime(date, format)
    }

    // The time now, for the clock and for when the file ends.
    property date now: new Date()
    readonly property bool hasEnd: player.active && player.duration > 0
    // Remaining media time at the chosen speed (a group's base speed, not
    // the short corrections that keep it in step).
    readonly property date endsAt: new Date(now.getTime()
        + Math.max(0, player.duration - player.position) / Math.max(0.1, player.baseRate) * 1000)
    // Alone always; in a room only when the server can change its speed
    // (then it asks the room, so everyone follows).
    readonly property bool speedAvailable: !player.inGroup || GroupSession.rateSupported
    // The speeds the speed menu lists and the wheel steps through.
    readonly property var speeds: [0.5, 0.75, 1, 1.25, 1.5, 1.75, 2]
    // In a group the chosen episode goes to the group's queue.
    readonly property bool hasEpisodes: player.episodes.length > 1
    // The episode that plays, from the series' list (null for a film).
    readonly property var currentEpisode: {
        const list = player.episodes
        for (let i = 0; i < list.length; ++i)
            if (list[i].current) return list[i]
        return null
    }
    // An episode's title is "Series – Episode": the series on the first
    // line, the episode under it.
    readonly property string mainTitle: {
        const separator = player.title.indexOf(" – ")
        return currentEpisode && separator > 0 ? player.title.slice(0, separator) : player.title
    }
    readonly property string episodeLine: {
        const episode = currentEpisode
        if (!episode) return ""
        // A name the server made up from the number ("Episode 3",
        // "Эпизод 3", "Ep. 03") says nothing more: the number alone.
        const name = placeholderName(episode.name || "", episode.number) ? "" : (episode.name || "")
        if (episode.season > 0 && episode.number > 0)
            return name.length > 0 ? qsTr("Season %1 · Episode %2 «%3»").arg(episode.season).arg(episode.number).arg(name)
                                   : qsTr("Season %1 · Episode %2").arg(episode.season).arg(episode.number)
        if (episode.number > 0)
            return name.length > 0 ? qsTr("Episode %1 «%2»").arg(episode.number).arg(name)
                                   : qsTr("Episode %1").arg(episode.number)
        return name
    }
    // One word and the episode's own number, in any language: the server's
    // name for an episode without a title.
    function placeholderName(name, number) {
        const match = /^\s*[^\d\s]+\s*#?\s*0*(\d+)\s*$/.exec(name)
        return match !== null && number > 0 && Number(match[1]) === number
    }
    // The subtitles that show, short: "Rus" (nothing when off).
    readonly property string subtitleLabel: {
        const list = player.subtitleTracks
        for (let i = 0; i < list.length; ++i) {
            const track = list[i]
            if (track.index !== player.subtitleIndex) continue
            const name = (track.language || track.title || "").toString()
            return name.length > 0 ? name.charAt(0).toUpperCase() + name.slice(1, 3) : qsTr("On")
        }
        return ""
    }
    // The chapter that plays (-1 before the first).
    readonly property int chapterIndex: {
        const list = player.chapters
        let found = -1
        for (let i = 0; i < list.length; ++i)
            if (list[i].start <= player.position) found = i
        return found
    }

    // The chapter before or after the one that plays. Back from well into
    // a chapter goes to its start first.
    function stepChapter(direction) {
        const list = player.chapters
        let index = chapterIndex + direction
        if (direction < 0 && chapterIndex >= 0 && player.position - list[chapterIndex].start > 3) index = chapterIndex
        if (index < 0 || index >= list.length) return
        player.seek(list[index].start)
        poke()
    }

    // Something after the room's current item: Next has somewhere to go.
    readonly property bool roomHasNext: {
        if (!player.inGroup) return false
        const queue = GroupSession.queue
        for (let i = 0; i < queue.length; ++i)
            if (queue[i].current) return i < queue.length - 1
        return false
    }

    function playEpisode(itemId) {
        if (player.inGroup) GroupSession.watchTogether(itemId, "", 0)
        else player.playEpisode(itemId)
    }

    function poke() {
        osdVisible = true
        osdTimer.restart()
    }

    function toggleFullscreen() {
        const window = Window.window
        if (!window) return
        WindowMode.toggleFullScreen(window)
    }

    // A media segment's name, as the seek bar's line says it.
    function segmentName(type) {
        return type === "Intro" ? qsTr("Intro")
            : type === "Outro" ? qsTr("Credits")
            : type === "Recap" ? qsTr("Recap")
            : type === "Preview" ? qsTr("Preview")
            : type === "Commercial" ? qsTr("Commercial")
            : ""
    }

    function toggleMenu(name) {
        const opening = openMenu !== name
        if (opening && focusDriven && osdFocused()) menuOpener = Window.activeFocusItem
        openMenu = opening ? name : ""
        poke()
        if (opening && focusDriven) focusMenu()
    }

    // The button a menu belongs to: the menu opens over it. The subtitle
    // style, opened from the tracks menu, stays over the tracks button.
    function menuButton(name) {
        if (tvMode)
            return name === "tune" ? tvSettings : name === "speed" ? tvSpeed : name === "chapters" ? tvChapters
                 : name === "audio" ? tvAudio : name === "subtitles" ? tvSubtitles : null
        return name === "tune" ? (tuneFromTracks ? tracksButton : tuneButton) : name === "speed" ? speedButton
             : name === "chapters" ? chaptersButton : name === "audio" || name === "subtitles" ? tracksButton : null
    }
    // Where a menu `menuWidth` wide starts: centred over its button, inside
    // the window's margins (without a button, on the right).
    function menuX(button, menuWidth) {
        const margin = Theme.spacing + safeX
        const right = width - margin - menuWidth
        if (!button || !button.visible) return right
        const centre = button.mapToItem(page, button.width / 2, 0).x
        return Math.max(margin, Math.min(right, Math.round(centre - menuWidth / 2)))
    }

    // A short line in the middle of the screen for a key's effect.
    function notify(text, duration) {
        noticeText.text = text
        noticeTimer.interval = duration || 1200
        noticeTimer.restart()
    }

    function delayText(seconds) {
        return (seconds > 0 ? "+" : "") + Number(seconds).toLocaleString(Qt.locale(), "f", 1) + " " + qsTr("s")
    }

    // Live TV: up or down the channel list; the line names the channel.
    function changeChannel(step) {
        if (!player.canChangeChannel) return
        player.changeChannel(step)
        notify(player.channelNumber.length > 0 ? player.channelNumber + "  " + player.channelName
                                               : player.channelName)
    }

    function changeVolume(step) {
        player.muted = false
        player.volume = player.volume + step
        notify(qsTr("Volume %1%").arg(player.volume))
    }

    // The wheel on the speed button: the next speed of the menu's list up
    // or down, as the menu would set it (in a room, for everyone).
    function stepSpeed(steps) {
        const rate = player.baseRate
        let index = -1
        if (steps > 0) {
            for (let i = 0; i < speeds.length && index < 0; ++i)
                if (speeds[i] > rate + 0.001) index = i
            if (index >= 0) index = Math.min(speeds.length - 1, index + steps - 1)
        } else {
            for (let i = speeds.length - 1; i >= 0 && index < 0; --i)
                if (speeds[i] < rate - 0.001) index = i
            if (index >= 0) index = Math.max(0, index + steps + 1)
        }
        if (index < 0) return
        player.setRate(speeds[index])
        notify(qsTr("Speed %1").arg(speeds[index] + "×"))
    }

    function toggleMute() {
        player.muted = !player.muted
        notify(player.muted ? qsTr("Sound off") : qsTr("Volume %1%").arg(player.volume))
    }

    function shiftSubtitles(step) {
        player.subtitleDelay = Math.round((player.subtitleDelay + step) * 10) / 10
        notify(qsTr("Subtitle delay %1").arg(delayText(player.subtitleDelay)))
    }

    function shiftAudio(step) {
        player.audioDelay = Math.round((player.audioDelay + step) * 10) / 10
        notify(qsTr("Audio delay %1").arg(delayText(player.audioDelay)))
    }

    // The small window needs the video on screen and a way to draw it twice:
    // not with HDR10 output, where the video lives under the interface layer.
    readonly property bool pipAvailable: !HdrOutput.active && player.active && !player.loading

    function enterPip() {
        if (!pipAvailable) return
        if (fullscreen) toggleFullscreen()
        player.enterPip()
        Navigator.back()
    }

    function leave() {
        if (fullscreen) toggleFullscreen()
        Navigator.back()
    }

    // With HDR10 output the video goes under the window's interface layer
    // (HdrScene); the page stays transparent over it.
    readonly property bool videoUnder: HdrOutput.active && HdrOutput.videoLayer !== null

    Component.onCompleted: player.attachVideo(videoUnder ? HdrOutput.videoLayer : videoHost, page)
    // Leaving for the picture-in-picture window keeps the file playing.
    Component.onDestruction: if (!player.pip) player.stop()

    Connections {
        target: page.player
        // Back to where playback started once the file ends on its own.
        function onStateChanged() {
            if (page.player.ended && !page.player.inGroup && !page.player.hasNext) page.leave()
        }
        // The phone's remote: ToggleOsd and ToggleStats.
        function onOsdToggleRequested() {
            if (page.osdVisible) {
                page.osdVisible = false
                osdTimer.stop()
            } else {
                page.poke()
            }
        }
        function onStatsToggleRequested() { page.statsShown = !page.statsShown }
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
        visible: !page.videoUnder
    }

    Item {
        id: videoHost
        anchors.fill: parent
    }

    Timer {
        // Once a second while the display shows; the minute is what matters.
        interval: 1000
        running: page.osdShown
        repeat: true
        triggeredOnStart: true
        onTriggered: page.now = new Date()
    }

    Timer {
        id: osdTimer
        interval: 3000
        running: true
        onTriggered: {
            if (page.controlHovered(page)) restart()
            else page.osdVisible = false
        }
    }

    MouseArea {
        objectName: "videoArea"
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: page.osdShown ? Qt.ArrowCursor : Qt.BlankCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPositionChanged: page.poke()
        onClicked: (mouse) => {
            page.forceActiveFocus()
            // The right button: the video's own menu, where the click was.
            if (mouse.button === Qt.RightButton) {
                page.openMenu = ""
                contextAnchor.x = mouse.x
                contextAnchor.y = mouse.y
                contextMenu.open()
                page.poke()
                return
            }
            // A click while the display is hidden only brings it back: it
            // was probably meant for a button that had faded out.
            // In a room (by default) the click only shows the display: a
            // friend reaching for the volume must not pause everyone.
            // Alone the click pauses at once; in a room it waits out a
            // double-click, so a fullscreen double-click never pauses and
            // resumes everyone.
            if (page.openMenu.length > 0) {
                page.openMenu = ""
            } else if (page.osdShown && page.clickPauses) {
                if (page.player.inGroup) {
                    clickTimer.restart()
                } else {
                    clickToggled.wasPaused = page.player.paused
                    page.player.togglePause()
                    clickToggled.restart()
                }
            }
            else if (page.osdShown && !page.roomClickHinted && page.player.inGroup
                     && page.player.clickToPause !== "never") {
                page.roomClickHinted = true
                page.notify(qsTr("In a room, pause with the play button or Space"), 3000)
            }
            page.poke()
        }
        // A double-click toggles fullscreen and leaves the playback as it
        // was: the pause of its first click is taken back.
        onDoubleClicked: (mouse) => {
            if (mouse.button !== Qt.LeftButton) return
            clickTimer.stop()
            if (clickToggled.running) {
                clickToggled.stop()
                page.player.setPaused(clickToggled.wasPaused)
            }
            page.toggleFullscreen()
        }
        // In a room: the click's pause, once no double-click came.
        Timer {
            id: clickTimer
            objectName: "clickTimer"
            interval: Qt.styleHints.mouseDoubleClickInterval
            onTriggered: page.player.togglePause()
        }
        // Alone: a click just paused or resumed; a double-click takes it
        // back.
        Timer {
            id: clickToggled
            property bool wasPaused: false
            interval: Qt.styleHints.mouseDoubleClickInterval
        }
        Item {
            id: contextAnchor
            width: 1
            height: 1
        }
        PopupMenu {
            id: contextMenu
            objectName: "videoContextMenu"
            anchorItem: contextAnchor
            entries: [page.statsShown ? qsTr("Hide stats") : qsTr("Stats")]
            onActivated: page.statsShown = !page.statsShown
        }
    }

    Loader {
        id: statsLoader
        objectName: "statsOverlay"
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.leftMargin: Theme.spacing + page.safeX
        anchors.topMargin: topBar.height + Theme.spacingSmall
        active: page.statsShown && page.player.active
        sourceComponent: StatsOverlay {
            player: page.player
            group: page.player.inGroup ? GroupSession : null
            onCloseRequested: page.statsShown = false
        }
    }

    Rectangle {
        objectName: "notice"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: topBar.height + Theme.spacingLarge
        width: noticeText.implicitWidth + 2 * Theme.spacing
        height: noticeText.implicitHeight + Theme.spacing
        radius: Theme.radius
        color: "#c0000000"
        visible: noticeTimer.running

        Text {
            id: noticeText
            anchors.centerIn: parent
            color: Overlay.text
            font.pixelSize: Theme.fontSizeLarge
        }
        Timer {
            id: holdTimer
            // Longer than a held key's or a gamepad's repeat.
            interval: 450
            onTriggered: page.commitSeek()
        }
        Timer {
            id: noticeTimer
            interval: 1200
        }
    }

    LoadingIndicator {
        anchors.centerIn: parent
        visible: page.player.loading
    }

    Text {
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.spacingHuge, 640)
        visible: page.player.error.length > 0
        text: qsTr("Playback failed: %1").arg(page.player.error)
        color: Overlay.text
        font.pixelSize: Theme.fontSizeLarge
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }

    // External subtitles the server is still preparing, or could not give:
    // said near the top, where subtitles do not go.
    Rectangle {
        id: trackStatus
        objectName: "trackStatus"
        property bool failedShown: false
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Theme.controlHeight + 2 * Theme.spacingLarge
        visible: page.player.subtitleLoading || failedShown
        width: trackStatusText.implicitWidth + 2 * Theme.spacingLarge
        height: trackStatusText.implicitHeight + Theme.spacing
        radius: height / 2
        color: Overlay.background
        Text {
            id: trackStatusText
            objectName: "trackStatusText"
            anchors.centerIn: parent
            text: page.player.subtitleLoading ? qsTr("Loading subtitles from the server…")
                                              : qsTr("The server could not give these subtitles")
            color: Overlay.text
            font.pixelSize: Theme.fontSizeBody
        }
        Timer {
            id: failedTimer
            interval: 6000
            onTriggered: trackStatus.failedShown = false
        }
        Connections {
            target: page.player
            function onTrackLoadFailed(subtitles) {
                if (!subtitles)
                    return
                trackStatus.failedShown = true
                failedTimer.restart()
            }
        }
    }

    // Top bar.
    Rectangle {
        id: topBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        // Tall and dark enough that the two-line clock stays readable over
        // bright video. "Ends at" sits about 40 to 55 px down, which is where
        // a letterboxed film's picture starts (16:9 in 1280x800): the shade
        // stays dark down to it and fades out only below.
        height: Theme.controlHeight + 3 * Theme.spacing + page.safeY
        opacity: page.osdShown ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.durationNormal } }
        gradient: Gradient {
            GradientStop { position: 0; color: "#d0000000" }
            GradientStop { position: 0.75; color: "#b0000000" }
            GradientStop { position: 1; color: "transparent" }
        }

        ClickShield {
            anchors.fill: parent
            anchors.bottomMargin: -Theme.spacing
        }

        Row {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: Theme.spacing + page.safeY
            height: Theme.controlHeight + Theme.spacing
            anchors.leftMargin: Theme.spacing + page.safeX
            anchors.rightMargin: Theme.spacing + page.safeX
            spacing: Theme.spacing

            // Back: a round button with a hairline edge.
            OsdButton {
                id: backButton
                objectName: "playerBack"
                iconSource: Icons.back
                toolTipText: qsTr("Back")
                onClicked: page.leave()
                background: Rectangle {
                    radius: width / 2
                    color: backButton.down || backButton.hovered ? Overlay.surfaceHover : Qt.alpha(Overlay.surface, 0.35)
                    border.width: 1
                    border.color: Overlay.border
                    FocusFrame { shown: backButton.visualFocus; radius: width / 2 }
                }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                // The clock's room only while it shows.
                width: Math.max(0, parent.width - Theme.controlHeight - groupOsd.width
                                   - (timeInfo.visible ? timeInfo.width + Theme.spacing : 0) - 3 * Theme.spacing)
                spacing: 2
                Text {
                    objectName: "playerTitle"
                    width: parent.width
                    text: page.player.live && page.player.channelName.length > 0
                          ? (page.player.channelNumber.length > 0 ? page.player.channelNumber + "  " : "")
                            + page.player.channelName
                          : page.mainTitle
                    color: Overlay.text
                    font.pixelSize: Theme.fontSizeLarge
                    font.weight: Theme.fontWeightHeavy
                    elide: Text.ElideRight
                }
                // An episode: its season, number and name under the series.
                Text {
                    objectName: "playerSubtitle"
                    width: parent.width
                    visible: text.length > 0 && !page.player.live
                    text: page.episodeLine
                    color: Overlay.textSecondary
                    font.pixelSize: Theme.fontSizeBody
                    font.weight: Theme.fontWeightNormal
                    elide: Text.ElideRight
                }
                // A channel: the programme on now, its times and progress.
                Row {
                    visible: page.player.live && page.player.programTitle.length > 0
                    width: parent.width
                    spacing: Theme.spacingSmall
                    Text {
                        id: programText
                        objectName: "programTitle"
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - programBar.width - Theme.spacingSmall)
                        text: qsTr("%1–%2  %3").arg(page.shortTime(page.player.programStart))
                                               .arg(page.shortTime(page.player.programEnd))
                                               .arg(page.player.programTitle)
                        color: Overlay.text
                        opacity: 0.85
                        font.pixelSize: Theme.fontSizeSmall
                        elide: Text.ElideRight
                    }
                    Rectangle {
                        id: programBar
                        objectName: "programProgress"
                        anchors.verticalCenter: parent.verticalCenter
                        width: 96
                        height: 3
                        radius: 1
                        color: Overlay.surfaceHover
                        Rectangle {
                            width: parent.width * Math.max(0, Math.min(1, page.player.programProgress))
                            height: parent.height
                            radius: parent.radius
                            color: Theme.accent
                        }
                    }
                }
            }
            // Only in a group: GroupSession exists once the group module
            // is installed.
            Loader {
                id: groupOsd
                anchors.verticalCenter: parent.verticalCenter
                active: page.player.inGroup
                sourceComponent: GroupOsd {}
            }
            // Time now and when the file ends, at the playback speed.
            Column {
                id: timeInfo
                objectName: "timeInfo"
                anchors.verticalCenter: parent.verticalCenter
                // The clock can be turned off in the settings.
                visible: page.player.showClock && page.width >= 560
                Text {
                    anchors.right: parent.right
                    text: page.shortTime(page.now)
                    color: Overlay.text
                    font.pixelSize: Theme.fontSizeBody
                    style: Text.Outline
                    styleColor: "#c0000000"
                }
                Text {
                    anchors.right: parent.right
                    visible: page.hasEnd
                    text: qsTr("Ends at %1").arg(page.shortTime(page.endsAt))
                    color: Overlay.text
                    opacity: 0.85
                    font.pixelSize: Theme.fontSizeSmall
                    style: Text.Outline
                    styleColor: "#c0000000"
                }
            }
        }
    }

    // Skip the intro or the like: on the right over the bar, its fill
    // growing from the left as the part plays.
    ActionButton {
        id: skipButton
        objectName: "skipSegment"
        anchors.right: parent.right
        anchors.bottom: bottomBar.top
        anchors.margins: Theme.spacingLarge
        anchors.rightMargin: Theme.spacingLarge + page.safeX
        primary: true
        visible: page.player.segment.length > 0 && page.openMenu !== "episodes"
        text: page.player.segment === "Intro" ? qsTr("Skip intro")
            : page.player.segment === "Outro" ? qsTr("Skip credits")
            : page.player.segment === "Recap" ? qsTr("Skip recap")
            : page.player.segment === "Preview" ? qsTr("Skip preview")
            : qsTr("Skip")
        rightPadding: Theme.spacing
        onClicked: page.player.skipSegment()

        // The part playing now and how far into it.
        readonly property var part: {
            const at = page.player.position
            for (const segment of page.player.segments)
                if (segment.type === page.player.segment && at >= segment.start && at < segment.end)
                    return segment
            return null
        }
        readonly property real played: part ? Math.max(0, Math.min(1,
            (page.player.position - part.start) / Math.max(0.1, part.end - part.start))) : 0

        // The text, then a chevron.
        contentItem: Row {
            spacing: Theme.spacingTiny
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: skipButton.text
                font: skipButton.font
                color: skipButton.primaryOn
            }
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                source: Icons.right
                color: skipButton.primaryOn
                size: Theme.iconSize
            }
        }
        background: Rectangle {
            radius: Theme.radius
            color: skipButton.down || skipButton.hovered ? skipButton.primaryHoverFill : skipButton.primaryFill
            clip: true
            Behavior on color { ColorAnimation { duration: Theme.durationFast } }
            // How much of the part has played: a darker fill from the left.
            Rectangle {
                objectName: "skipProgress"
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: parent.width * skipButton.played
                radius: parent.radius
                color: Qt.alpha(skipButton.primaryOn, 0.14)
            }
            FocusFrame { shown: skipButton.visualFocus }
        }
    }

    // A click in a menu's padding neither closes it nor pauses.
    ClickShield {
        x: menuLoader.x
        y: menuLoader.y
        width: menuLoader.width
        height: menuLoader.height
        visible: menuLoader.item !== null
    }
    ClickShield {
        x: chapterLoader.x
        y: chapterLoader.y
        width: chapterLoader.width
        height: chapterLoader.height
        visible: chapterLoader.item !== null
    }
    ClickShield {
        x: sheetLoader.x
        y: sheetLoader.y
        width: sheetLoader.width
        height: sheetLoader.height
        visible: sheetLoader.item !== null
    }
    // Menus open just above the row of buttons, over their own button.
    Loader {
        id: menuLoader
        // The row's layout moves the buttons: read again when it changes.
        x: {
            void (bottomBar.width + leftControls.width + rightControls.width + tvMenus.width)
            return page.menuX(page.menuButton(page.openMenu), item ? item.width : 0)
        }
        anchors.bottom: parent.bottom
        // Just above the bar, seek line included.
        anchors.bottomMargin: bottomBar.height - Theme.spacing + Math.round((Theme.spacing + Theme.spacingSmall) / 2)
        active: page.openMenu.length > 0 && page.openMenu !== "episodes" && page.openMenu !== "chapters"
        sourceComponent: page.openMenu === "tune" ? tuneMenu
            : page.openMenu === "speed" ? speedMenu : trackMenu
    }
    // The chapters: a strip of pictures just above the bar, over its button
    // as far as the window lets it.
    Loader {
        id: chapterLoader
        x: {
            void (bottomBar.width + leftControls.width + rightControls.width + tvMenus.width)
            return page.menuX(page.menuButton("chapters"), width)
        }
        anchors.bottom: parent.bottom
        width: Math.min(page.width - 2 * (Theme.spacing + page.safeX), item ? item.implicitWidth : 0)
        anchors.bottomMargin: bottomBar.height + Theme.spacingSmall
        active: page.openMenu === "chapters"
        // Chapters without pictures get frames from the video, once.
        onLoaded: page.player.requestChapterFrames()
        sourceComponent: ChaptersStrip {
            chapters: page.player.chapters
            position: page.player.position
            frameAt: page.player.hasTrickplay ? (seconds) => page.player.trickplayFrame(seconds) : null
            grabbed: page.player.chapterFrames
            onChosen: (start) => {
                page.player.seek(start)
                page.openMenu = ""
                page.poke()
            }
        }
    }
    // The episodes: a sheet along the bottom, in place of the bar.
    Loader {
        id: sheetLoader
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: page.safeY
        active: page.openMenu === "episodes"
        sourceComponent: episodesMenu
    }
    // Audio and subtitles together, opened as either.
    Component {
        id: trackMenu
        TracksMenu {
            availableWidth: page.width - 2 * (Theme.spacing + page.safeX)
            availableHeight: Math.min(680, page.height - menuLoader.anchors.bottomMargin - topBar.height)
            audioTracks: page.player.audioTracks
            subtitleTracks: page.player.subtitleTracks
            audioIndex: page.player.audioIndex
            subtitleIndex: page.player.subtitleIndex
            focusSubtitles: page.openMenu === "subtitles"
            onAudioChosen: (streamIndex) => {
                page.player.selectAudio(streamIndex)
                page.openMenu = ""
            }
            onSubtitleChosen: (streamIndex) => {
                page.player.selectSubtitle(streamIndex)
                page.openMenu = ""
            }
            // The subtitle style, as a page of the settings whose way back
            // leads here again.
            onTuneRequested: {
                page.tunePage = "subtitles"
                page.tuneFromTracks = true
                page.openMenu = "tune"
                page.poke()
                if (page.focusDriven) page.focusMenu()
            }
        }
    }
    Component {
        id: episodesMenu
        EpisodesSheet {
            episodes: page.player.episodes
            onChosen: (itemId) => {
                page.playEpisode(itemId)
                page.openMenu = ""
            }
            onCloseRequested: page.openMenu = ""
        }
    }
    Component {
        id: speedMenu
        SpeedMenu {
            speeds: page.speeds
            rate: page.player.baseRate
            onChosen: (rate) => {
                page.player.setRate(rate)
                page.openMenu = ""
            }
        }
    }
    Component {
        id: tuneMenu
        TuneMenu {
            statsShown: page.statsShown
            backLeaves: page.tuneFromTracks
            onLeaveRequested: {
                page.openMenu = "subtitles"
                page.poke()
                if (page.focusDriven) page.focusMenu()
            }
            // Once, at the start: the menu goes on from there.
            Component.onCompleted: {
                section = page.tunePage
                page.tunePage = ""
            }
            onStatsToggled: {
                page.statsShown = !page.statsShown
                page.openMenu = ""
            }
        }
    }

    // Bottom bar.
    Rectangle {
        id: bottomBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: column.implicitHeight + 2 * Theme.spacing + page.safeY
        opacity: page.osdShown && page.openMenu !== "episodes" ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.durationNormal } }
        gradient: Gradient {
            GradientStop { position: 0; color: "transparent" }
            GradientStop { position: 1; color: "#d0000000" }
        }

        // The whole bar and a margin above it, the seek bar's thumbnail
        // included.
        ClickShield {
            anchors.fill: parent
            // A menu sits on the bar's upper edge: its items stay clickable.
            anchors.topMargin: page.openMenu.length > 0 ? Theme.spacing : -Theme.spacingLarge
        }

        // The thumbnail over the seek bar while it is hovered or dragged.
        Rectangle {
            id: preview
            objectName: "trickplayPreview"

            readonly property real fraction: timeline.pressed
                ? timeline.position
                : Math.max(0, Math.min(1, (timelineHover.point.position.x - timeline.leftPadding)
                                           / Math.max(1, timeline.availableWidth)))
            readonly property real seconds: fraction * page.player.duration
            readonly property var frame: page.player.hasTrickplay && (timeline.pressed || timelineHover.hovered)
                ? page.player.trickplayFrame(seconds) : ({})
            // Thumbnails at most this wide on screen.
            readonly property real scaleFactor: frame.width ? Math.min(1, 240 / frame.width) : 1

            visible: frame.source !== undefined
            width: (frame.width || 0) * scaleFactor + 2 * border.width
            height: (frame.height || 0) * scaleFactor + 2 * border.width + label.height
            x: Math.max(0, Math.min(bottomBar.width - width,
                                    column.x + timeline.x + timeline.leftPadding
                                    + fraction * timeline.availableWidth - width / 2))
            anchors.bottom: column.top
            anchors.bottomMargin: Theme.spacingSmall
            color: "black"
            border.color: Overlay.surfaceHover
            border.width: 1
            radius: 4

            Item {
                x: preview.border.width
                y: preview.border.width
                width: (preview.frame.width || 0) * preview.scaleFactor
                height: (preview.frame.height || 0) * preview.scaleFactor
                clip: true

                Image {
                    x: -(preview.frame.x || 0) * preview.scaleFactor
                    y: -(preview.frame.y || 0) * preview.scaleFactor
                    width: (preview.frame.tileWidth || 0) * preview.scaleFactor
                    height: (preview.frame.tileHeight || 0) * preview.scaleFactor
                    source: preview.frame.source || ""
                    sourceSize: Qt.size(preview.frame.tileWidth || 0, preview.frame.tileHeight || 0)
                    asynchronous: true
                    // The previous tile stays until the next one arrives.
                    retainWhileLoading: true
                    smooth: true
                }
            }

            Text {
                id: label
                anchors.bottom: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter
                readonly property string chapter: page.player.chapters.length > 0 ? page.player.chapterAt(preview.seconds) : ""
                text: page.clock(preview.seconds) + (chapter.length > 0 ? "  ·  " + chapter : "")
                color: Overlay.text
                font.pixelSize: Theme.fontSizeBody
                padding: 2
            }
        }

        Column {
            id: column
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: Theme.spacing
            anchors.leftMargin: Theme.spacing + page.safeX
            anchors.rightMargin: Theme.spacing + page.safeX
            anchors.bottomMargin: Theme.spacing + page.safeY
            spacing: Theme.spacingSmall

            ValueSlider {
                id: timeline
                objectName: "timeline"
                width: parent.width
                from: 0
                to: Math.max(page.player.duration, 1)
                // A live channel has no timeline.
                visible: !page.player.live
                stepSize: 10
                focusPolicy: Qt.TabFocus
                // Larger in TV mode, read from across the room; thicker
                // under the pointer, easier to hit.
                trackHeight: page.tvMode ? 10 : timelineHover.hovered || pressed ? 7 : 4
                handleSize: page.tvMode ? 32 : 18
                // What is already loaded past the playing position.
                loadedValue: page.player.bufferedSeconds > 0
                    ? page.player.position + page.player.bufferedSeconds : -1
                // Follows playback except while dragged, or while a held
                // key in TV mode chooses where to go.
                Binding on value {
                    when: !timeline.pressed
                    value: page.seekPending ? page.seekTarget : page.player.position
                }
                // Focus-driven: the page's seek, faster when held.
                Keys.onLeftPressed: (event) => {
                    if (!page.focusDriven) { event.accepted = false; return }
                    page.seekStep(-1, event.isAutoRepeat)
                    page.poke()
                }
                Keys.onRightPressed: (event) => {
                    if (!page.focusDriven) { event.accepted = false; return }
                    page.seekStep(1, event.isAutoRepeat)
                    page.poke()
                }
                // A drag seeks once, on release; a key step (Tab focus) at
                // once.
                onMoved: {
                    page.poke()
                    if (!pressed) page.player.seek(value)
                }
                onPressedChanged: if (!pressed) page.player.seek(value)

                HoverHandler {
                    id: timelineHover
                }

                // Where the intro, credits and the like are: a bright band
                // on the line, over the track and under the handle.
                Repeater {
                    model: page.player.duration > 0 ? page.player.segments : []
                    delegate: Rectangle {
                        required property var modelData
                        objectName: "segmentMark"
                        z: -0.5
                        x: timeline.leftPadding + modelData.start / page.player.duration * timeline.availableWidth
                        width: Math.max(3, (modelData.end - modelData.start) / page.player.duration * timeline.availableWidth)
                        y: timeline.topPadding + timeline.availableHeight / 2 - height / 2
                        height: 8
                        radius: 2
                        color: modelData.type === "Intro" || modelData.type === "Recap" || modelData.type === "Preview"
                            ? Theme.accent : Overlay.text
                        opacity: 0.75
                    }
                }

                // Where each chapter starts (the first, at the start, has none).
                Repeater {
                    model: page.player.duration > 0 ? page.player.chapters : []
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        objectName: "chapterMark"
                        visible: index > 0 && modelData.start < page.player.duration
                        z: -0.4
                        x: timeline.leftPadding + modelData.start / page.player.duration * timeline.availableWidth - width / 2
                        width: 2
                        height: timeline.trackHeight + 8
                        y: timeline.topPadding + timeline.availableHeight / 2 - height / 2
                        radius: 1
                        color: Overlay.text
                        opacity: 0.7
                    }
                }
            }

            // One row under the timeline: playback on the left, the menus
            // on the right. Focus-driven, Left and Right go along it, across
            // the gap between its halves (else the timeline above is nearer).
            Item {
                id: controlsRow
                Keys.onLeftPressed: (event) => {
                    event.accepted = page.focusDriven && page.stepControls(Window.activeFocusItem, -1)
                }
                Keys.onRightPressed: (event) => {
                    event.accepted = page.focusDriven && page.stepControls(Window.activeFocusItem, 1)
                }
                width: parent.width
                height: playPauseButton.height
                onWidthChanged: Qt.callLater(page.fitBar)

                Row {
                    id: leftControls
                    objectName: "leftControls"
                    onWidthChanged: if (!page.fittingBar) Qt.callLater(page.fitBar)
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.spacingSmall

                    // The previous episode, a step back, play and pause (the
                    // round light button), a step forward and the next
                    // episode; then the chapters: the one before, the strip,
                    // the one after.
                    OsdButton {
                        objectName: "previous"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !page.player.live && !page.player.inGroup && page.player.hasPrevious
                        iconSource: PlayerIcons.previous
                        toolTipText: qsTr("Previous episode")
                        onClicked: page.player.previous()
                    }
                    OsdButton {
                        objectName: "channelDown"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: page.player.live && page.player.canChangeChannel
                        iconSource: PlayerIcons.previous
                        toolTipText: qsTr("Previous channel")
                        onClicked: page.changeChannel(-1)
                    }
                    // A step back and forward, the step's seconds in the
                    // arrow (Settings, Playback, Seek step). A live channel
                    // cannot be sought; a narrow window keeps the seek bar
                    // and the arrow keys.
                    StepButton {
                        objectName: "stepBack"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !page.player.live && page.barLevel < 4
                        iconSource: PlayerIcons.stepBack
                        seconds: page.stepSeconds
                        onClicked: page.player.seekBy(-page.stepSeconds)
                        toolTipText: qsTr("Back %1 s").arg(page.stepSeconds)
                    }
                    OsdButton {
                        id: playPauseButton
                        objectName: "playPause"
                        anchors.verticalCenter: parent.verticalCenter
                        implicitWidth: Math.round(Theme.controlHeight * 1.15)
                        implicitHeight: implicitWidth
                        iconSource: page.player.paused ? PlayerIcons.play : PlayerIcons.pause
                        toolTipText: page.player.paused ? qsTr("Play") : qsTr("Pause")
                        onClicked: page.player.togglePause()
                        contentItem: Item {
                            Icon {
                                anchors.centerIn: parent
                                source: playPauseButton.iconSource
                                color: "#0b0e15"
                                size: Theme.iconSize
                            }
                        }
                        background: Rectangle {
                            radius: width / 2
                            color: playPauseButton.down ? "#d8dce4" : playPauseButton.hovered ? "#ffffff" : "#f2f4f8"
                            FocusFrame { shown: playPauseButton.visualFocus; radius: width / 2 }
                        }
                    }
                    StepButton {
                        objectName: "stepForward"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !page.player.live && page.barLevel < 4
                        iconSource: PlayerIcons.stepForward
                        seconds: page.stepSeconds
                        onClicked: page.player.seekBy(page.stepSeconds)
                        toolTipText: qsTr("Forward %1 s").arg(page.stepSeconds)
                    }
                    OsdButton {
                        objectName: "next"
                        anchors.verticalCenter: parent.verticalCenter
                        // A group's queue is the server's; alone, the series'.
                        visible: !page.player.live && (page.player.inGroup ? page.roomHasNext : page.player.hasNext)
                        iconSource: PlayerIcons.next
                        toolTipText: qsTr("Next episode")
                        onClicked: page.player.next()
                    }
                    OsdButton {
                        objectName: "channelUp"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: page.player.live && page.player.canChangeChannel
                        iconSource: PlayerIcons.next
                        toolTipText: qsTr("Next channel")
                        onClicked: page.changeChannel(1)
                    }
                    // The chapters, a little apart: the faint arrows go to the
                    // chapter before or after, the middle opens the strip of
                    // pictures.
                    Row {
                        id: chaptersGroup
                        objectName: "chaptersGroup"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: page.player.chapters.length > 1 && !page.tvMode && page.barLevel < 3
                        leftPadding: Theme.spacingSmall
                        rightPadding: Theme.spacingSmall
                        OsdButton {
                            objectName: "chapterPrevious"
                            anchors.verticalCenter: parent.verticalCenter
                            implicitWidth: Math.round(Theme.controlHeight * 0.6)
                            opacity: hovered || visualFocus ? 1 : 0.6
                            iconSource: Icons.left
                            iconSize: Math.round(Theme.iconSize * 0.73)
                            toolTipText: qsTr("Previous chapter")
                            onClicked: page.stepChapter(-1)
                        }
                        OsdButton {
                            id: chaptersButton
                            objectName: "chaptersButton"
                            anchors.verticalCenter: parent.verticalCenter
                            iconSource: PlayerIcons.chapters
                            toolTipText: qsTr("Chapters")
                            toolTipSuppressed: page.openMenu === "chapters"
                            onClicked: page.toggleMenu("chapters")
                        }
                        OsdButton {
                            objectName: "chapterNext"
                            anchors.verticalCenter: parent.verticalCenter
                            implicitWidth: Math.round(Theme.controlHeight * 0.6)
                            opacity: hovered || visualFocus ? 1 : 0.6
                            iconSource: Icons.right
                            iconSize: Math.round(Theme.iconSize * 0.73)
                            toolTipText: qsTr("Next chapter")
                            onClicked: page.stepChapter(1)
                        }
                    }
                    OsdButton {
                        objectName: "mute"
                        anchors.verticalCenter: parent.verticalCenter
                        iconSource: page.player.muted || page.player.volume === 0 ? PlayerIcons.volumeOff
                                                                                  : PlayerIcons.volume
                        toolTipText: page.player.muted ? qsTr("Unmute") : qsTr("Mute")
                        onClicked: page.toggleMute()
                        StepWheel {
                            onStepped: (steps) => page.changeVolume(5 * steps)
                        }
                    }
                    ValueSlider {
                        id: volumeSlider
                        objectName: "volume"
                        focusPolicy: Qt.TabFocus
                        anchors.verticalCenter: parent.verticalCenter
                        // The mute button stays when the window is narrow.
                        visible: page.barLevel < 2
                        width: page.tvMode ? 140 : 96
                        from: 0
                        to: 100
                        stepSize: 1
                        value: page.player.muted ? 0 : page.player.volume
                        // Focus-driven: Left and Right go on along the row,
                        // Up and Down change the volume, so the arrows never
                        // stick here.
                        Keys.onLeftPressed: (event) => {
                            event.accepted = page.focusDriven && page.stepControls(volumeSlider, -1)
                        }
                        Keys.onRightPressed: (event) => {
                            event.accepted = page.focusDriven && page.stepControls(volumeSlider, 1)
                        }
                        Keys.onUpPressed: (event) => {
                            if (!page.focusDriven) { event.accepted = false; return }
                            page.changeVolume(5)
                            page.poke()
                        }
                        Keys.onDownPressed: (event) => {
                            if (!page.focusDriven) { event.accepted = false; return }
                            page.changeVolume(-5)
                            page.poke()
                        }
                        onMoved: {
                            page.player.muted = false
                            page.player.volume = Math.round(value)
                            page.poke()
                        }
                        StepWheel {
                            onStepped: (steps) => page.changeVolume(5 * steps)
                        }
                    }
                    // Where it is and how long it is: "27:01 / 2:58:41".
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: page.barLevel < 5
                        leftPadding: Theme.spacing
                        rightPadding: Theme.spacingSmall
                        Text {
                            id: timeText
                            objectName: "timeText"
                            anchors.verticalCenter: parent.verticalCenter
                            text: page.player.live ? qsTr("Live") : page.clock(timeline.value)
                            color: Overlay.text
                            font.pixelSize: Theme.fontSizeBody
                            font.weight: Theme.fontWeightBold
                            font.features: { "tnum": 1 }
                        }
                        Text {
                            objectName: "durationText"
                            anchors.verticalCenter: parent.verticalCenter
                            // A narrow window keeps the time alone.
                            visible: page.hasEnd && page.barLevel < 4
                            text: " / " + page.clock(page.player.duration)
                            color: Overlay.textSecondary
                            font.pixelSize: Theme.fontSizeBody
                            font.features: { "tnum": 1 }
                        }
                    }
                }

                Row {
                    id: rightControls
                    objectName: "rightControls"
                    onWidthChanged: if (!page.fittingBar) Qt.callLater(page.fitBar)
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.spacingSmall

                    // Audio and subtitles, with the subtitles in use
                    // beside the icon ("Rus").
                    LabelButton {
                        id: tracksButton
                        objectName: "tracksButton"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !page.tvMode
                        iconSource: PlayerIcons.subtitles
                        label: page.barLevel < 2 ? page.subtitleLabel : ""
                        toolTipText: qsTr("Audio and subtitles")
                        toolTipSuppressed: page.openMenu === "audio" || page.openMenu === "subtitles"
                        onClicked: page.toggleMenu(page.openMenu === "audio" ? "audio" : "subtitles")
                    }
                    // The speed: the dial with the speed in it (or beside it,
                    // for a speed the menu does not offer); its own menu. In
                    // a room it is everyone's.
                    SpeedButton {
                        id: speedButton
                        objectName: "speedButton"
                        focusPolicy: Qt.TabFocus
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !page.tvMode && page.speedAvailable
                        iconSource: PlayerIcons.speed
                        valueIconSource: PlayerIcons.speedFor(page.player.baseRate)
                        changed: Math.abs(page.player.baseRate - 1) > 0.001
                        text: changed ? page.player.baseRate + "×" : ""
                        toolTipText: qsTr("Speed")
                        toolTipSuppressed: page.openMenu === "speed"
                        onClicked: page.toggleMenu("speed")
                        StepWheel {
                            onStepped: (steps) => page.stepSpeed(steps)
                        }
                    }
                    // The episodes: a sheet along the bottom, in place of the bar.
                    OsdButton {
                        objectName: "episodes"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: page.hasEpisodes && !page.tvMode
                        iconSource: PlayerIcons.episodes
                        toolTipText: qsTr("Episodes")
                        onClicked: page.toggleMenu("episodes")
                    }
                    OsdButton {
                        id: tuneButton
                        objectName: "tuneButton"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !page.tvMode
                        iconSource: Icons.settings
                        toolTipText: qsTr("Player settings")
                        toolTipSuppressed: page.openMenu === "tune"
                        onClicked: page.toggleMenu("tune")
                    }
                    // A narrower row drops, in turn, picture in picture,
                    // the volume slider and the subtitles' name, the
                    // chapters, the steps and the duration, then the time
                    // (see barLevel).
                    OsdButton {
                        objectName: "pip"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: page.pipAvailable && page.barLevel < 1
                        iconSource: PlayerIcons.pip
                        toolTipText: qsTr("Picture in picture")
                        onClicked: page.enterPip()
                    }
                    OsdButton {
                        objectName: "fullscreenButton"
                        anchors.verticalCenter: parent.verticalCenter
                        iconSource: page.fullscreen ? PlayerIcons.fullscreenExit : PlayerIcons.fullscreen
                        toolTipText: page.fullscreen ? qsTr("Exit fullscreen") : qsTr("Fullscreen")
                        onClicked: page.toggleFullscreen()
                    }
                }
            }

            // TV mode: the menus as one row of named buttons.
            Row {
                id: tvMenus
                objectName: "tvMenus"
                visible: page.tvMode
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.spacing

                ActionButton {
                    objectName: "tvEpisodes"
                    visible: page.hasEpisodes
                    focusPolicy: Qt.TabFocus
                    text: qsTr("Episodes")
                    onClicked: page.toggleMenu("episodes")
                }
                ActionButton {
                    id: tvChapters
                    objectName: "tvChapters"
                    visible: page.player.chapters.length > 1
                    focusPolicy: Qt.TabFocus
                    text: qsTr("Chapters")
                    onClicked: page.toggleMenu("chapters")
                }
                ActionButton {
                    id: tvSubtitles
                    objectName: "tvSubtitles"
                    focusPolicy: Qt.TabFocus
                    text: qsTr("Subtitles")
                    onClicked: page.toggleMenu("subtitles")
                }
                ActionButton {
                    id: tvAudio
                    objectName: "tvAudio"
                    focusPolicy: Qt.TabFocus
                    text: qsTr("Audio")
                    onClicked: page.toggleMenu("audio")
                }
                ActionButton {
                    id: tvSpeed
                    objectName: "tvSpeed"
                    visible: page.speedAvailable
                    focusPolicy: Qt.TabFocus
                    text: Math.abs(page.player.baseRate - 1) > 0.001 ? qsTr("Speed %1").arg(page.player.baseRate + "×")
                                                                     : qsTr("Speed")
                    onClicked: page.toggleMenu("speed")
                }
                ActionButton {
                    id: tvSettings
                    objectName: "tvSettings"
                    focusPolicy: Qt.TabFocus
                    text: qsTr("Settings")
                    onClicked: page.toggleMenu("tune")
                }
            }
        }
    }

    Keys.onPressed: (event) => {
        // Ctrl+K (the command palette) and the like are not player keys.
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) {
            event.accepted = false
            return
        }
        if (page.focusDriven) {
            const arrow = event.key === Qt.Key_Left || event.key === Qt.Key_Right
                || event.key === Qt.Key_Up || event.key === Qt.Key_Down
            if (arrow && page.osdFocused()) {
                // The shell moves the focus between the display's controls.
                page.poke()
                event.accepted = false
                return
            }
            if (page.tvKey(event)) {
                event.accepted = true
                return
            }
        }
        switch (event.key) {
        case Qt.Key_Space:
        case Qt.Key_K:
            page.player.togglePause(); break
        case Qt.Key_P:
            page.enterPip(); break
        case Qt.Key_Left:
            page.player.seekBy(-page.stepSeconds); break
        case Qt.Key_Right:
            page.player.seekBy(page.stepSeconds); break
        case Qt.Key_Up:
            page.changeVolume(5); break
        case Qt.Key_Down:
            page.changeVolume(-5); break
        case Qt.Key_M:
            page.toggleMute(); break
        case Qt.Key_J:
            if (event.modifiers & Qt.ShiftModifier) page.shiftAudio(-0.1)
            else page.shiftSubtitles(-0.1)
            break
        case Qt.Key_L:
            if (event.modifiers & Qt.ShiftModifier) page.shiftAudio(0.1)
            else page.shiftSubtitles(0.1)
            break
        case Qt.Key_F:
            page.toggleFullscreen(); break
        case Qt.Key_S:
            page.player.skipSegment(); break
        case Qt.Key_BracketRight:
            page.player.jumpToSegment(1); break
        case Qt.Key_BracketLeft:
            page.player.jumpToSegment(-1); break
        case Qt.Key_N:
            if (page.player.live) page.changeChannel(1)
            else page.player.next()
            break
        case Qt.Key_PageUp:
        case Qt.Key_ChannelUp:
            if (page.openMenu === "episodes" && sheetLoader.item) {
                sheetLoader.item.stepSeason(-1)
                break
            }
            if (!page.player.live) return
            page.changeChannel(1); break
        case Qt.Key_PageDown:
        case Qt.Key_ChannelDown:
            if (page.openMenu === "episodes" && sheetLoader.item) {
                sheetLoader.item.stepSeason(1)
                break
            }
            if (!page.player.live) return
            page.changeChannel(-1); break
        case Qt.Key_E:
            if (!page.hasEpisodes) return
            page.toggleMenu("episodes"); break
        case Qt.Key_A:
            page.toggleMenu("audio"); break
        case Qt.Key_C:
            page.toggleMenu("subtitles"); break
        case Qt.Key_I:
            page.statsShown = !page.statsShown; break
        // A gamepad's View: the player settings (Back closes them).
        case Qt.Key_Menu:
            page.toggleMenu("tune"); break
        case Qt.Key_Escape:
        case Qt.Key_Back:
            if (page.openMenu.length > 0) page.openMenu = ""
            else if (page.fullscreen) page.toggleFullscreen()
            else page.leave()
            break
        default:
            return
        }
        page.poke()
        event.accepted = true
    }
    // A held Left or Right let go: its one seek.
    Keys.onReleased: (event) => {
        if ((event.key === Qt.Key_Left || event.key === Qt.Key_Right) && !event.isAutoRepeat && page.seekPending)
            page.commitSeek()
        event.accepted = false
    }
}

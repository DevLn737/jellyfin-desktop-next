pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Player

// The player's settings: a list of rows with their values (quality, the
// subtitles' size, position and delay, the audio delay), stable volume,
// clear dialogue, the automatic skip of intros and credits, and the
// statistics. A row with a value opens its
// choices in place, under a header that goes back. The speed has its own
// button and menu.
Rectangle {
    id: menu

    // The statistics overlay shows.
    property bool statsShown: false
    // "" (the list), "quality" or "subtitles".
    property string section: ""
    // Opened on a page from elsewhere (the subtitle style from the tracks
    // menu): back leaves the menu for there instead of showing the list.
    property bool backLeaves: false

    signal statsToggled()
    signal leaveRequested()

    // The subtitles in use draw their own style (ASS) or are pictures (PGS,
    // DVD): the size and position here do not change them.
    readonly property bool styledSubtitles: {
        const styled = ["ass", "ssa", "pgssub", "pgs", "hdmv_pgs_subtitle", "dvdsub", "dvd_subtitle",
                        "dvbsub", "dvb_subtitle", "vobsub"]
        for (const track of PlayerSession.subtitleTracks)
            if (track.index === PlayerSession.subtitleIndex)
                return styled.indexOf((track.codec || "").toString().toLowerCase()) >= 0
        return false
    }
    // Bits per second; 0 is the original, -1 Auto (the measured connection).
    readonly property var qualities: [-1, 0, 20000000, 10000000, 6000000, 3000000, 1500000]
    // mpv's sub-font-size, as in the settings; -1 the default.
    readonly property var sizes: [
        { value: 24, label: qsTr("Small") },
        { value: -1, label: qsTr("Normal") },
        { value: 48, label: qsTr("Large") },
        { value: 60, label: qsTr("Huge") },
    ]

    function qualityText(bits) {
        if (bits < 0) {
            const auto = PlayerSession.autoBitrate
            return auto > 0 ? qsTr("Auto (%1 Mbit/s)").arg(Number(auto / 1000000).toLocaleString(Qt.locale(), "f", 1))
                            : qsTr("Auto")
        }
        return bits === 0 ? qsTr("Original") : qsTr("%1 Mbit/s").arg(bits / 1000000)
    }
    function sizeText(size) {
        for (const entry of sizes)
            if (entry.value === size) return entry.label
        return size > 0 ? size.toString() : qsTr("Normal")
    }
    function delayText(seconds) {
        return (seconds > 0 ? "+" : "") + Number(seconds).toLocaleString(Qt.locale(), "f", 1) + " " + qsTr("s")
    }
    function pageTitle() {
        return section === "quality" ? qsTr("Quality")
            : section === "subtitles" ? qsTr("Subtitle style")
            : qsTr("Player settings")
    }

    // The last page change came from keys (Return on a row, Escape, a
    // gamepad), not from the mouse: only then the focus frame shows.
    property bool keyed: false

    // Keys, TV mode or a gamepad: the first row of what shows, with the
    // focus frame. `reason` Qt.OtherFocusReason keeps the keys in the menu
    // without the frame (a page opened by the mouse).
    function focusFirst(reason) {
        const first = content.nextItemInFocusChain(true)
        for (let item = first; item; item = item.parent) {
            if (item === content) {
                first.forceActiveFocus(reason === undefined ? Qt.TabFocusReason : reason)
                return
            }
        }
    }
    // A row or the back button: the page `name` ("" the list). `byKeys`:
    // the control was used with keys (it showed the focus frame).
    function show(name, byKeys) {
        if (name.length === 0 && backLeaves) {
            leaveRequested()
            return
        }
        keyed = byKeys || Theme.focusDriven
        section = name
    }
    // A page opened by keys keeps the keys on its rows; one opened by the
    // mouse keeps them in the menu too, without a frame on the first row.
    onSectionChanged: {
        const keys = keyed || Theme.focusDriven
        keyed = false
        if (keys || Window.activeFocusItem && holds(Window.activeFocusItem))
            Qt.callLater(focusFirst, keys ? Qt.TabFocusReason : Qt.OtherFocusReason)
    }

    function holds(item) {
        for (let at = item; at; at = at.parent)
            if (at === menu) return true
        return false
    }

    objectName: "tuneMenu"
    width: 420
    height: Math.min(content.implicitHeight + 2 * Theme.spacing, 560)
    radius: Theme.radiusLarge
    color: Overlay.surface
    border.color: Overlay.border

    Keys.onEscapePressed: (event) => {
        if (menu.section.length === 0) { event.accepted = false; return }
        menu.show("", true)
    }

    Flickable {
        anchors.fill: parent
        anchors.margins: Theme.spacing
        contentHeight: content.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: content
            width: parent.width
            spacing: 2

            // The header: the gear, or a way back from a page.
            Row {
                height: Theme.controlHeight
                spacing: Theme.spacingSmall
                IconButton {
                    objectName: "tuneBack"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: menu.section.length > 0
                    focusPolicy: Qt.TabFocus
                    iconSource: Icons.back
                    toolTipText: qsTr("Back")
                    onClicked: menu.show("", visualFocus)
                }
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: menu.section.length === 0
                    source: Icons.settings
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: menu.pageTitle()
                    color: Overlay.text
                    font.pixelSize: Theme.fontSizeLarge
                    font.weight: Theme.fontWeightHeavy
                }
            }
            Rectangle {
                width: parent.width
                height: 1
                color: Overlay.divider
            }

            // The list.
            Column {
                width: parent.width
                visible: menu.section.length === 0
                spacing: 2
                topPadding: Theme.spacingTiny

                SettingRow {
                    objectName: "tuneQuality"
                    text: qsTr("Quality")
                    iconSource: PlayerIcons.quality
                    value: menu.qualityText(PlayerSession.maxBitrate)
                    onClicked: menu.show("quality", visualFocus)
                }
                SettingRow {
                    objectName: "tuneSubtitles"
                    text: qsTr("Subtitle style")
                    iconSource: PlayerIcons.subtitleStyle
                    value: menu.sizeText(PlayerSession.subtitleSize)
                    onClicked: menu.show("subtitles", visualFocus)
                }
                // The audio delay is changed right in its row.
                Item {
                    objectName: "tuneAudio"
                    width: content.width
                    implicitHeight: Theme.controlHeight + Theme.spacingTiny
                    Icon {
                        id: audioIcon
                        x: Theme.spacing
                        anchors.verticalCenter: parent.verticalCenter
                        source: PlayerIcons.audioDelay
                        size: 20
                        color: Overlay.textSecondary
                    }
                    Text {
                        anchors.left: audioIcon.right
                        anchors.leftMargin: Theme.spacing
                        anchors.right: audioDelay.left
                        anchors.rightMargin: Theme.spacingSmall
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Audio delay")
                        color: Overlay.text
                        font.pixelSize: Theme.fontSizeBody
                        elide: Text.ElideRight
                    }
                    DelayRow {
                        id: audioDelay
                        objectName: "audioDelayRow"
                        anchors.right: parent.right
                        anchors.rightMargin: Theme.spacingTiny
                        anchors.verticalCenter: parent.verticalCenter
                        value: PlayerSession.audioDelay
                        onAdjusted: (value) => PlayerSession.audioDelay = value
                    }
                }
                SettingRow {
                    objectName: "tuneStableVolume"
                    text: qsTr("Stable volume")
                    iconSource: Icons.stableVolume
                    toggle: true
                    checked: PlayerSession.stableVolume
                    onClicked: PlayerSession.stableVolume = !PlayerSession.stableVolume
                }
                SettingRow {
                    objectName: "tuneClearDialogue"
                    text: qsTr("Clear dialogue")
                    iconSource: Icons.message
                    toggle: true
                    checked: PlayerSession.clearDialogue
                    onClicked: PlayerSession.clearDialogue = !PlayerSession.clearDialogue
                }
                SettingRow {
                    objectName: "tuneAutoSkip"
                    text: qsTr("Skip intros")
                    iconSource: PlayerIcons.skipIntro
                    toggle: true
                    checked: PlayerSession.autoSkip
                    onClicked: PlayerSession.autoSkip = !PlayerSession.autoSkip
                }
                SettingRow {
                    objectName: "tuneStats"
                    text: menu.statsShown ? qsTr("Hide stats") : qsTr("Stats")
                    iconSource: PlayerIcons.stats
                    keyHint: "I"
                    chevron: false
                    onClicked: menu.statsToggled()
                }
            }

            // Quality.
            Column {
                width: parent.width
                visible: menu.section === "quality"
                spacing: 2
                topPadding: Theme.spacingTiny
                Repeater {
                    model: menu.section === "quality" ? menu.qualities : []
                    ChoiceRow {
                        required property real modelData
                        objectName: "quality" + modelData
                        text: menu.qualityText(modelData)
                        selected: PlayerSession.maxBitrate === modelData
                        onClicked: PlayerSession.maxBitrate = modelData
                    }
                }
            }

            // The subtitles: size, position and delay, live on the video.
            Column {
                width: parent.width
                visible: menu.section === "subtitles"
                spacing: Theme.spacingSmall
                topPadding: Theme.spacingSmall

                // Styled or picture subtitles keep their own size and
                // place: the choices are off for them.
                Caption { text: qsTr("Size"); enabled: !menu.styledSubtitles }
                Segmented {
                    objectName: "subtitleSizes"
                    enabled: !menu.styledSubtitles
                    options: menu.sizes
                    current: PlayerSession.subtitleSize
                    namePrefix: "subtitleSize"
                    onPicked: (value) => PlayerSession.subtitleSize = value
                }
                // 16 px between the groups, 8 inside one.
                Caption { text: qsTr("Position"); enabled: !menu.styledSubtitles; topPadding: Theme.spacingSmall }
                Segmented {
                    objectName: "subtitlePlacements"
                    enabled: !menu.styledSubtitles
                    options: [
                        { value: "", label: qsTr("Bottom") },
                        { value: "center,top", label: qsTr("Top") },
                    ]
                    current: PlayerSession.subtitlePlacement
                    onPicked: (value) => PlayerSession.subtitlePlacement = value
                }
                Caption { text: qsTr("Delay"); topPadding: Theme.spacingSmall }
                DelayRow {
                    objectName: "subtitleDelayRow"
                    value: PlayerSession.subtitleDelay
                    onAdjusted: (value) => PlayerSession.subtitleDelay = value
                }
            }

        }
    }

    // A row of the list: its name, its value and a chevron, or a switch.
    component SettingRow: T.ItemDelegate {
        id: row
        property string value
        // The key that does the same, as a key chip.
        property string keyHint
        property url iconSource
        property bool toggle: false
        property bool chevron: !toggle
        width: content.width
        implicitHeight: Theme.controlHeight + Theme.spacingTiny
        leftPadding: Theme.spacing
        rightPadding: Theme.spacing
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        checkable: false
        Accessible.name: text
        Keys.onReturnPressed: row.clicked()
        Keys.onEnterPressed: row.clicked()

        contentItem: Item {
            Icon {
                id: rowIcon
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                visible: row.iconSource.toString().length > 0
                source: row.iconSource
                size: 20
                color: Overlay.textSecondary
            }
            Text {
                anchors.left: rowIcon.visible ? rowIcon.right : parent.left
                anchors.leftMargin: rowIcon.visible ? Theme.spacing : 0
                anchors.right: trailing.left
                anchors.rightMargin: Theme.spacing
                anchors.verticalCenter: parent.verticalCenter
                text: row.text
                color: Overlay.text
                font.pixelSize: Theme.fontSizeBody
                elide: Text.ElideRight
            }
            Row {
                id: trailing
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.spacingSmall
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !row.toggle && row.value.length > 0
                    text: row.value
                    color: Overlay.textSecondary
                    font.pixelSize: Theme.fontSizeBody
                }
                KeyCap {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.keyHint.length > 0
                    text: row.keyHint
                }
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.chevron
                    source: Icons.right
                    size: 16
                    color: Overlay.textSecondary
                }
                ToggleSwitch {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.toggle
                    checked: row.checked
                    focusPolicy: Qt.NoFocus
                    onToggled: row.clicked()
                }
            }
        }
        background: Rectangle {
            radius: Theme.radius
            color: row.hovered || row.visualFocus ? Overlay.surfaceHover : "transparent"
            FocusFrame { shown: row.visualFocus }
        }
    }

    // One choice of a page, with a check on the one in use.
    // One row height in every player menu (the settings rows, these, the
    // speed menu).
    component ChoiceRow: ListItem {
        property bool selected: false
        width: content.width
        implicitHeight: Theme.controlHeight + Theme.spacingTiny
        iconSource: selected ? Icons.check : ""
        reserveIcon: true
        highlighted: selected
    }

    component Caption: Text {
        opacity: enabled ? 1 : 0.45
        color: Overlay.textSecondary
        font.pixelSize: Theme.fontSizeSmall
        font.weight: Theme.fontWeightBold
    }

    // One choice of a few, side by side: the one in use filled.
    component Segmented: Rectangle {
        id: segmented
        property var options: []
        property var current
        // Each segment's objectName: the prefix and its value.
        property string namePrefix
        signal picked(var value)
        width: parent.width
        implicitHeight: Theme.controlHeight
        radius: Theme.radius
        color: Overlay.surfaceRaised
        opacity: enabled ? 1 : 0.45
        Row {
            anchors.fill: parent
            anchors.margins: 3
            spacing: 2
            Repeater {
                model: segmented.options
                T.Button {
                    id: segment
                    required property var modelData
                    readonly property bool selected: segmented.current === modelData.value
                    objectName: segmented.namePrefix.length > 0 ? segmented.namePrefix + modelData.value : ""
                    width: (segmented.width - 6 - (segmented.options.length - 1) * 2) / segmented.options.length
                    height: parent.height
                    focusPolicy: Qt.StrongFocus
                    hoverEnabled: true
                    checkable: false
                    checked: selected
                    text: modelData.label
                    Accessible.name: text
                    Keys.onReturnPressed: segment.clicked()
                    Keys.onEnterPressed: segment.clicked()
                    onClicked: segmented.picked(modelData.value)
                    contentItem: Text {
                        text: segment.text
                        color: segment.selected ? Overlay.text : Overlay.textSecondary
                        font.pixelSize: Theme.fontSizeSmall
                        font.weight: segment.selected ? Theme.fontWeightBold : Theme.fontWeightNormal
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                    background: Rectangle {
                        radius: Theme.radius - 2
                        color: segment.selected ? Overlay.surfaceHover
                             : segment.hovered ? Qt.alpha(Overlay.surfaceHover, 0.5) : "transparent"
                        border.width: segment.selected ? 1 : 0
                        border.color: Overlay.border
                        FocusFrame { shown: segment.visualFocus }
                    }
                }
            }
        }
    }

    // A round button with a sign in it: − or +.
    component SignButton: IconButton {
        id: signButton
        property string sign
        focusPolicy: Qt.StrongFocus
        contentItem: Text {
            text: signButton.sign
            color: Overlay.text
            font.pixelSize: Theme.fontSizeLarge
            font.weight: Theme.fontWeightBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: width / 2
            color: signButton.down || signButton.hovered ? Overlay.surfaceHover : Overlay.surfaceRaised
            FocusFrame { shown: signButton.visualFocus; radius: width / 2 }
        }
    }

    // A delay: − value +, and a way back to none.
    component DelayRow: Row {
        id: delay
        property real value
        signal adjusted(real value)
        spacing: Theme.spacingTiny
        SignButton {
            objectName: "delayLess"
            sign: "−"
            toolTipText: "−0.1 " + qsTr("s")
            onClicked: delay.adjusted(delay.value - 0.1)
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: 72
            horizontalAlignment: Text.AlignHCenter
            text: menu.delayText(delay.value)
            color: Overlay.text
            font.pixelSize: Theme.fontSizeBody
            font.weight: Theme.fontWeightBold
            font.features: { "tnum": 1 }
        }
        SignButton {
            objectName: "delayMore"
            sign: "+"
            toolTipText: "+0.1 " + qsTr("s")
            onClicked: delay.adjusted(delay.value + 0.1)
        }
        IconButton {
            objectName: "delayReset"
            focusPolicy: Qt.StrongFocus
            enabled: delay.value !== 0
            iconSource: Icons.undo
            toolTipText: qsTr("Reset")
            onClicked: delay.adjusted(0)
        }
    }
}

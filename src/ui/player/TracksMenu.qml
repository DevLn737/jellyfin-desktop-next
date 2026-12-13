pragma ComponentBehavior: Bound

import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls

// Audio and subtitles in one panel: the audio tracks beside the subtitles
// (with "Off"), a check on the one playing, and at the bottom the subtitle
// style (a page of the player settings). A track's codec shows only where
// two tracks would otherwise read the same. `tracks` lists are PlayerSession track entries. `focusSubtitles`
// puts the focus on the subtitles part first (opened as Subtitles).
Rectangle {
    id: menu

    property var audioTracks: []
    property var subtitleTracks: []
    property int audioIndex: -1
    property int subtitleIndex: -1
    property bool focusSubtitles: false

    signal audioChosen(int streamIndex)
    signal subtitleChosen(int streamIndex)
    signal tuneRequested()

    // The track's own name on the first line, whole (a long one takes more
    // lines), and its language, channels and kind under it.
    function label(track) {
        if (track.off) return qsTr("Off")
        if (track.name.length > 0) return track.name
        if (track.languageName.length > 0) return track.languageName
        return qsTr("Track %1").arg(track.index)
    }
    function details(track) {
        if (track.off) return ""
        const parts = []
        const name = track.name.toLowerCase()
        // The name often says so already ("full - Russian").
        if (track.name.length > 0 && track.languageName.length > 0
                && name.indexOf(track.languageName.toLowerCase()) < 0)
            parts.push(track.languageName)
        if (track.channels.length > 0) parts.push(track.channels)
        if (track.isForced) parts.push(qsTr("forced"))
        if (track.isHearingImpaired && !/\bSDH\b/i.test(track.name)) parts.push("SDH")
        if (track.isExternal) parts.push(qsTr("external"))
        return parts.join(" · ")
    }

    // The codec, for a track that another of `list` names the same way.
    function codecText(track, list) {
        if (track.off) return ""
        const same = list.filter(other => label(other) === label(track) && details(other) === details(track))
        return same.length > 1 ? (track.codec || "").toUpperCase() : ""
    }

    // Where the focus goes when the menu opens (TV mode).
    function focusFirst() {
        const target = focusSubtitles ? subtitleRows.itemAt(0) : audioRows.itemAt(0)
        if (target)
            target.forceActiveFocus(Qt.TabFocusReason)
    }

    objectName: "tracksMenu"
    // Two columns side by side; one under the other in a narrow window.
    // The room the page has for the menu.
    property real availableWidth: 1000
    readonly property bool narrow: availableWidth < 2 * 300 + 3 * Theme.spacing
    // Wider columns where the window has room, so long names take fewer lines.
    readonly property real columnWidth: narrow
        ? Math.min(380, availableWidth - 2 * Theme.spacing)
        : Math.min(380, (availableWidth - 3 * Theme.spacing) / 2)
    width: (narrow ? columnWidth : 2 * columnWidth + Theme.spacing) + 2 * Theme.spacing
    // The height the page has for the menu: long names take more lines.
    property real availableHeight: 520
    height: Math.min(body.implicitHeight + footer.height + 3 * Theme.spacing, Math.max(320, availableHeight))
    radius: Theme.radiusLarge
    color: Overlay.surface
    border.color: Overlay.border

    Flickable {
        id: flick
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: footer.top
        anchors.margins: Theme.spacing
        anchors.bottomMargin: Theme.spacingSmall
        contentHeight: body.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Grid {
            id: body
            columns: menu.narrow ? 1 : 2
            columnSpacing: Theme.spacing
            rowSpacing: Theme.spacingSmall

            Column {
                id: audioColumn
                width: menu.columnWidth
                spacing: 2

                SectionLabel { text: qsTr("Audio") }
                Repeater {
                    id: audioRows
                    model: menu.audioTracks
                    delegate: TrackRow {
                        objectName: "audioTrack_" + index
                        width: audioColumn.width
                        text: menu.label(modelData)
                        subtitle: menu.details(modelData)
                        trailingText: menu.codecText(modelData, menu.audioTracks)
                        selected: modelData.index === menu.audioIndex
                        onClicked: menu.audioChosen(modelData.index)
                    }
                }
                Text {
                    visible: menu.audioTracks.length === 0
                    leftPadding: Theme.spacing
                    text: qsTr("No tracks")
                    color: Overlay.textSecondary
                    font.pixelSize: Theme.fontSizeBody
                }
            }

            Column {
                id: subtitleColumn
                width: menu.columnWidth
                spacing: 2

                SectionLabel { text: qsTr("Subtitles") }
                Repeater {
                    id: subtitleRows
                    model: [{ index: -1, off: true, codec: "" }].concat(menu.subtitleTracks)
                    delegate: TrackRow {
                        objectName: "subtitleTrack_" + index
                        width: subtitleColumn.width
                        text: menu.label(modelData)
                        subtitle: menu.details(modelData)
                        trailingText: menu.codecText(modelData, menu.subtitleTracks)
                        selected: modelData.index === menu.subtitleIndex
                        onClicked: menu.subtitleChosen(modelData.index)
                    }
                }
            }
        }
    }

    Column {
        id: footer
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.spacing
        anchors.topMargin: 0
        spacing: Theme.spacingSmall
        Rule { width: footer.width }
        ListItem {
            objectName: "subtitleTune"
            width: footer.width
            text: qsTr("Subtitle style")
            onClicked: menu.tuneRequested()
            Icon {
                anchors.right: parent.right
                anchors.rightMargin: Theme.spacing
                anchors.verticalCenter: parent.verticalCenter
                source: Icons.right
                size: 16
                color: Overlay.textSecondary
            }
        }
    }

    component SectionLabel: Text {
        leftPadding: Theme.spacing
        topPadding: Theme.spacingSmall
        bottomPadding: Theme.spacingTiny
        color: Overlay.textSecondary
        font.pixelSize: Theme.fontSizeSmall - 1
        font.weight: Theme.fontWeightBold
        font.letterSpacing: 1.2
        font.capitalization: Font.AllUppercase
    }

    component Rule: Rectangle {
        height: 1
        color: Overlay.border
    }

    component TrackRow: ListItem {
        required property var modelData
        required property int index
        property bool selected: false
        iconSource: selected ? Icons.check : ""
        reserveIcon: true
        wrapText: true
        highlighted: selected
    }
}

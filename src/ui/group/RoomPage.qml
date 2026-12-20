import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
import Jfd.Ui.Group

// Inside a room (GroupPage shows it while GroupSession.inGroup): its
// members, the speed for everyone (changed in the player), the queue, how well we keep up, and
// leaving.
FocusScope {
    id: root

    readonly property var group: GroupSession
    // The entry of the queue that plays now (null for none).
    readonly property var current: {
        for (const entry of group.queue)
            if (entry.current) return entry
        return null
    }
    readonly property string posterUrl: current && current.imageUrl
        ? String(current.imageUrl) : ""

    function stateText(state) {
        switch (state) {
        case "playing": return qsTr("Playing")
        case "paused": return qsTr("Paused")
        case "waiting": return qsTr("Waiting for everyone")
        default: return qsTr("Nothing playing")
        }
    }

    // Per member (by name): whether "ahead/behind" shows, and the widest
    // their chip has been. Positions update every second; the chips must
    // not breathe or jump with them.
    property var offsetShown: ({})
    property var chipWidths: ({})

    // One member's line under the name (Room Members plugin): where they
    // are, how far from us, whether the room waits for them, with one
    // separator ("you · 1:58 · paused"). The ping is in the player's stats,
    // not here.
    function memberDetail(member) {
        const parts = []
        if (member.self)
            parts.push(qsTr("you"))
        if (member.buffering) {
            parts.push(qsTr("loading"))
        } else if (member.hasPosition) {
            parts.push(member.positionText)
            if (member.paused)
                parts.push(qsTr("paused"))
        }
        // Positions come from reports every few seconds: smaller gaps are
        // noise. Shown from 2 s, hidden again only under 1 s, so a gap
        // around 2 s does not flicker in and out.
        const gap = member.hasOffset ? Math.abs(member.offsetMs) : 0
        const key = member.name || ""
        const shown = offsetShown[key] === true ? gap >= 1000 : gap >= 2000
        offsetShown[key] = shown
        if (shown) {
            const seconds = Math.max(1, Math.round(gap / 1000))
            parts.push(member.offsetMs > 0 ? qsTr("%1 s ahead").arg(seconds) : qsTr("%1 s behind").arg(seconds))
        }
        return parts.join(" · ")
    }

    function syncText() {
        if (!group.connected)
            return qsTr("Connection lost, rejoining…")
        if (!group.hasDrift)
            return ""
        const ms = Math.abs(group.driftMs)
        if (group.correction === "skip")
            return qsTr("Catching up: jumping %1 ms").arg(ms)
        if (group.correction === "speed")
            return qsTr("Catching up: %1 ms").arg(ms)
        return qsTr("In sync (%1 ms)").arg(ms)
    }

    // A Flickable, not a ScrollView: ScrollView takes the arrow keys to
    // scroll, so they would never reach the shell's SpatialNavigation.
    Flickable {
        SmoothWheel {}
        anchors.fill: parent
        contentHeight: content.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        Column {
            id: content
            x: Theme.pageMargin
            width: parent.width - 2 * Theme.pageMargin
            topPadding: Theme.spacingLarge
            bottomPadding: Theme.spacingHuge
            spacing: Theme.spacingLarge

            Heading {
                width: parent.width
                text: qsTr("Rooms")
            }

            Text {
                objectName: "errorText"
                width: parent.width
                visible: text.length > 0
                text: root.group.errorText
                color: Theme.error
                font.pixelSize: Theme.fontSizeBody
                wrapMode: Text.Wrap
            }

            // The room beside its queue on a wide window (the queue under it
            // on a narrow one), so neither leaves half the page empty.
            Flow {
                id: roomBody
                objectName: "roomBody"
                width: parent.width
                spacing: Theme.spacingLarge
                readonly property bool sideBySide: width >= (Theme.tvMode ? 1400 : 1000)
                readonly property real queueWidth: sideBySide ? Math.round(Math.min(560, Math.max(360, width * 0.34))) : width

                // The room we are in: what it does, who is in it, and the way
                // to the player or out.
                Rectangle {
                    objectName: "roomPanel"
                    width: roomBody.sideBySide ? roomBody.width - roomBody.queueWidth - roomBody.spacing : roomBody.width
                    height: Math.max(panel.implicitHeight, poster.visible ? poster.height : 0) + 2 * Theme.spacingLarge
                    radius: Theme.radiusLarge + 4
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.glassBorder

                    // What the room plays: its poster (through the library's
                    // image provider, "jfd", as every other poster).
                    Rectangle {
                        id: poster
                        objectName: "roomPoster"
                        x: Theme.spacingLarge + 4
                        y: Theme.spacingLarge
                        visible: root.posterUrl.length > 0 && parent.width >= 560
                        width: visible ? (Theme.tvMode ? 160 : 112) : 0
                        height: Math.round(width * 1.5)
                        radius: Theme.radius
                        color: Theme.surfaceRaised
                        clip: true
                        Image {
                            anchors.fill: parent
                            source: root.posterUrl.length > 0 ? "image://jfd/" + encodeURIComponent(root.posterUrl) : ""
                            sourceSize.width: parent.width
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                        }
                    }

                    Column {
                        id: panel
                        x: poster.visible ? poster.x + poster.width + Theme.spacingLarge : Theme.spacingLarge + 4
                        y: Theme.spacingLarge
                        width: parent.width - x - (Theme.spacingLarge + 4)
                        spacing: Theme.spacing

                        Row {
                            spacing: Theme.spacingSmall
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 10
                                height: 10
                                radius: 5
                                color: root.group.connected ? Theme.success : Theme.error
                            }
                            Text {
                                objectName: "groupState"
                                anchors.verticalCenter: parent.verticalCenter
                                text: (qsTr("You are in the room") + " · " + root.stateText(root.group.state)).toUpperCase()
                                color: root.group.connected ? Theme.success : Theme.error
                                font.pixelSize: Theme.fontSizeSmall
                                font.weight: Theme.fontWeightHeavy
                                font.letterSpacing: 0.8
                            }
                        }

                        Text {
                            objectName: "roomName"
                            width: parent.width
                            text: qsTr("Room «%1»").arg(root.group.groupName)
                            color: Theme.text
                            font.pixelSize: Theme.fontSizeHeadline
                            font.weight: Theme.fontWeightHeavy
                            elide: Text.ElideRight
                        }

                        // What plays, the speed and how well we keep up.
                        Text {
                            width: parent.width
                            visible: text.length > 0
                            text: {
                                const parts = []
                                for (const entry of root.group.queue)
                                    if (entry.current && entry.name.length > 0) parts.push(entry.name)
                                const sync = root.syncText()
                                if (sync.length > 0) parts.push(sync)
                                return parts.join(" · ")
                            }
                            color: root.group.connected ? Theme.textSecondary : Theme.error
                            font.pixelSize: Theme.fontSizeBody
                            elide: Text.ElideRight
                        }
                        // The speed is changed in the player, by anyone in the
                        // room; here it is only shown.
                        Text {
                            objectName: "rateText"
                            // Only an unusual speed is worth a line.
                            visible: root.group.rateSupported && Math.abs(root.group.rate - 1) > 0.001
                            text: qsTr("Speed for everyone: %1").arg(Theme.speedText(root.group.rate))
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontSizeBody
                        }

                        // The members: initials and names. With the server's Room
                        // Members plugin also where each one is (stock Jellyfin
                        // shares no other member's). Delays are in the stats.
                        Flow {
                            width: parent.width
                            spacing: Theme.spacingSmall
                            Repeater {
                                objectName: "memberList"
                                model: root.group.members.length > 0 ? root.group.members : root.group.participants
                                Rectangle {
                                    id: chip
                                    required property var modelData
                                    required property int index
                                    readonly property string name: typeof modelData === "string" ? modelData : modelData.name
                                    readonly property string detail: typeof modelData === "string" ? "" : root.memberDetail(modelData)
                                    readonly property real natural: chipRow.implicitWidth + 2 * 6 + 8
                                    // Never narrower than it has been: a
                                    // shorter line does not pull the chips
                                    // after it back and forth.
                                    width: Math.max(natural, root.chipWidths[name] || 0)
                                    onNaturalChanged: if (natural > (root.chipWidths[name] || 0)) root.chipWidths[name] = natural
                                    height: detail.length > 0 ? 48 : 36
                                    radius: height / 2
                                    color: Qt.alpha(Theme.text, 0.06)
                                    Accessible.role: Accessible.StaticText
                                    Accessible.name: detail.length > 0 ? name + ", " + detail : name
                                    Row {
                                        id: chipRow
                                        x: 4
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: Theme.spacingSmall
                                        Rectangle {
                                            width: 28
                                            height: 28
                                            radius: 14
                                            anchors.verticalCenter: parent.verticalCenter
                                            color: Theme.avatarColor(chip.name)
                                            Text {
                                                anchors.centerIn: parent
                                                text: chip.name.charAt(0).toUpperCase()
                                                color: "white"
                                                font.pixelSize: Theme.fontSizeSmall
                                                font.weight: Theme.fontWeightHeavy
                                            }
                                        }
                                        Column {
                                            anchors.verticalCenter: parent.verticalCenter
                                            Text {
                                                text: chip.name
                                                color: Theme.text
                                                font.pixelSize: Theme.fontSizeBody
                                                font.weight: Theme.fontWeightBold
                                            }
                                            Text {
                                                objectName: "memberDetail"
                                                visible: chip.detail.length > 0
                                                text: chip.detail
                                                color: Theme.textSecondary
                                                font.pixelSize: Theme.fontSizeSmall
                                                // Even digits: times tick without
                                                // the line changing width.
                                                font.features: { "tnum": 1 }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        Flow {
                            width: parent.width
                            spacing: Theme.spacingSmall
                            topPadding: Theme.spacingSmall
                            // Back to the room's film after looking around the
                            // library: Back from the player leaves the playback
                            // (the room plays on), this returns to it where the
                            // room is now, without pausing anyone.
                            ActionButton {
                                objectName: "openPlayerButton"
                                visible: queue.count > 0 && root.group.state !== "idle" && root.group.state !== ""
                                // The safe default for a gamepad's A: never Leave.
                                focus: visible
                                primary: true
                                iconSource: Icons.play
                                text: qsTr("Watch")
                                onClicked: {
                                    if (root.group.watching)
                                        Navigator.navigate("player")
                                    else
                                        root.group.returnToWatching()
                                }
                            }
                            // Something else for everyone: pick it in the
                            // library, Play starts it for the whole room.
                            ActionButton {
                                objectName: "chooseButton"
                                iconSource: Icons.library
                                text: queue.count > 0 ? qsTr("Choose another") : qsTr("Choose")
                                onClicked: Navigator.navigate("home")
                            }
                            ActionButton {
                                objectName: "nextButton"
                                text: qsTr("Next")
                                visible: queue.count > 1
                                onClicked: root.group.next()
                            }
                            ActionButton {
                                id: leaveButton
                                objectName: "leaveButton"
                                text: qsTr("Leave room")
                                enabled: !root.group.busy
                                onClicked: root.group.leaveGroup()
                            }
                        }
                    }
                }

                Column {
                    objectName: "roomQueue"
                    width: roomBody.queueWidth
                    spacing: Theme.spacingSmall
                    SectionHeader {
                        width: parent.width
                        text: qsTr("Queue")
                    }
                    Column {
                        width: parent.width
                        Repeater {
                            id: queue
                            objectName: "queueList"
                            model: root.group.queue
                            ListItem {
                                required property var modelData
                                width: parent.width
                                iconSource: modelData.current ? Icons.play : ""
                                text: modelData.name.length > 0 ? modelData.name : qsTr("Loading…")
                                highlighted: modelData.current
                                // Shown, not pressed: no hover, no focus.
                                hoverEnabled: false
                                focusPolicy: Qt.NoFocus
                            }
                        }
                        Text {
                            visible: queue.count === 0
                            width: parent.width
                            text: qsTr("Queue is empty")
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontSizeBody
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
        }
    }
}

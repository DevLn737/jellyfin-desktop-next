pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell

// The settings screen, generated from the registered sections: on the left
// a search field and the list of sections, on the right the settings of
// the section chosen, in a card with a row per setting and an editor for
// its type. Nothing here knows individual settings; modules add theirs by
// registering a section. The field (Ctrl+F) leaves the settings of every
// section whose words match, in either language, with the match marked;
// Esc in it clears it, Down goes to the list. While searching, a section
// in the list scrolls to its card.
RoutePage {
    id: page

    title: qsTr("Settings")

    // Narrow windows drop the section list; the search field stays on top.
    readonly property bool wide: width >= 900
    readonly property int sideWidth: wide ? Math.min(300, Math.round(width * 0.24)) : 0
    // The cards stop growing at this width; on a wider window the sections
    // and the cards sit together in the middle, not against the left edge.
    readonly property int cardsMaxWidth: 1100
    readonly property real groupX: wide
        ? Math.max(Theme.pageMargin, Math.round((width - sideWidth - Theme.spacingHuge - cardsMaxWidth) / 2))
        : Theme.pageMargin
    readonly property bool searching: searchField.text.trim().length > 0
    readonly property string versionLabel: qsTr("Version %1").arg(Qt.application.version)
    // The section shown; while searching, the one whose card is at the top.
    property string currentSection: ""
    // The section chosen in the list, shown again when the search is cleared.
    property string chosenSection: search.allSections.length > 0 ? search.allSections[0].id : ""
    onSearchingChanged: if (!searching) currentSection = chosenSection

    function choose(id) {
        page.chosenSection = id
        page.currentSection = id
        list.positionViewAtBeginning()
        list.currentIndex = 0
    }

    function iconFor(id) {
        switch (id) {
        case "playback": return Icons.play
        case "subtitles": return Icons.subtitles
        case "audio": return Icons.audio
        case "interface": return Icons.tune
        case "appearance": return Icons.palette
        case "window": return Icons.window
        case "library": return Icons.library
        case "music": return Icons.music
        case "input": return Icons.gamepad
        case "syncplay": return Icons.group
        case "downloads": return Icons.download
        case "integrations": return Icons.discord
        case "links": return Icons.link
        case "remote": return Icons.remote
        case "updates": return Icons.update
        case "account": return Icons.user
        case "diagnostics": return Icons.bug
        case "legacy": return Icons.history
        default: return Icons.settings
        }
    }

    function showSection(row) {
        list.positionViewAtIndex(row, ListView.Beginning)
        // The card's header is above its first row.
        list.contentY = Math.max(list.originY - list.topMargin, list.contentY - Theme.spacingHuge - 28)
        list.currentIndex = row
    }

    function updateCurrent() {
        if (!page.searching) {
            page.currentSection = page.chosenSection
            return
        }
        // At the end, the section chosen last stays (the last ones cannot
        // reach the top).
        if (list.atYEnd && page.currentSection.length > 0 && list.contentY > list.originY) return
        const item = list.itemAt(list.width / 2, list.contentY + list.topMargin + 40)
        const sections = search.sections
        if (item && item.sectionId) page.currentSection = item.sectionId
        else if (sections.length > 0 && page.currentSection.length === 0) page.currentSection = sections[0].id
    }

    Shortcut {
        sequences: [StandardKey.Find]
        onActivated: searchField.forceActiveFocus()
    }

    SettingsSearch {
        id: search
        settings: AppSettings.model
        text: searchField.text
        section: page.chosenSection
        onCountChanged: Qt.callLater(page.updateCurrent)
    }

    // The wheel anywhere on the page scrolls the settings: beside the
    // cards and under the section list too, not only over the cards.
    Item {
        anchors.fill: parent
        SmoothWheel { view: list }
    }

    // The left side: search and sections.
    Item {
        id: side
        x: page.groupX
        y: Theme.spacingLarge
        width: page.wide ? page.sideWidth : page.width - 2 * Theme.pageMargin
        height: page.wide ? page.height - y : searchField.height

        InputField {
            id: searchField
            objectName: "settingsSearch"
            width: parent.width
            field.leftPadding: Theme.spacing + Theme.iconSizeSmall + 12
            placeholderText: qsTr("Search settings")
            Accessible.name: qsTr("Search settings")
            Icon {
                anchors.left: parent.left
                anchors.leftMargin: Theme.spacing
                anchors.verticalCenter: parent.verticalCenter
                source: Icons.search
                size: Theme.iconSizeSmall
                color: Theme.textSecondary
            }
            Keys.onEscapePressed: (event) => {
                event.accepted = text.length > 0
                text = ""
            }
            Keys.onDownPressed: page.wide && sectionList.count > 0 ? sectionList.focusCurrent() : list.forceActiveFocus()
            onAccepted: list.forceActiveFocus()
        }

        // The running version, under the sections (on a narrow window
        // under the cards).
        Text {
            id: versionText
            objectName: "settingsVersion"
            visible: page.wide
            anchors.left: parent.left
            anchors.leftMargin: Theme.spacing
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Theme.spacingLarge
            width: parent.width - Theme.spacing
            text: page.versionLabel
            elide: Text.ElideRight
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSizeSmall
        }

        Flickable {
            id: sectionList
            objectName: "settingsSections"
            readonly property int count: sectionRepeater.count
            visible: page.wide
            anchors.top: searchField.bottom
            anchors.topMargin: Theme.spacingLarge
            anchors.bottom: versionText.top
            anchors.bottomMargin: Theme.spacing
            width: parent.width
            clip: true
            contentHeight: sectionColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds

            function focusAt(index) {
                const item = sectionRepeater.itemAt(Math.max(0, Math.min(index, sectionRepeater.count - 1)))
                if (item) item.forceActiveFocus(Qt.TabFocusReason)
            }
            function focusCurrent() {
                let index = 0
                for (let i = 0; i < sectionRepeater.count; ++i)
                    if (sectionRepeater.itemAt(i).current) index = i
                focusAt(index)
            }

            Column {
                id: sectionColumn
                width: parent.width
                spacing: 2
                Repeater {
                    id: sectionRepeater
                    model: page.searching ? search.sections : search.allSections
                    delegate: T.ItemDelegate {
                        id: sectionTab
                        required property var modelData
                        required property int index
                        readonly property bool current: page.currentSection === modelData.id
                        objectName: "settingsSection_" + modelData.id
                        width: sectionColumn.width
                        // 15 sections fit a 1280×800 window.
                        implicitHeight: Theme.tvMode ? Theme.controlHeight + 6 : 40
                        leftPadding: Theme.spacing
                        rightPadding: Theme.spacing
                        focusPolicy: Qt.StrongFocus
                        hoverEnabled: true
                        text: modelData.title
                        Keys.onUpPressed: index > 0 ? sectionList.focusAt(index - 1) : searchField.forceActiveFocus()
                        Keys.onDownPressed: sectionList.focusAt(index + 1)
                        Keys.onRightPressed: list.forceActiveFocus()
                        Accessible.name: modelData.title
                        Keys.onReturnPressed: sectionTab.clicked()
                        Keys.onEnterPressed: sectionTab.clicked()
                        // By keys and gamepad the section under the focus
                        // is shown, as tabs do.
                        onActiveFocusChanged: if (activeFocus && !page.searching && !current) page.choose(modelData.id)
                        onClicked: {
                            if (page.searching) {
                                page.showSection(modelData.row)
                                page.currentSection = modelData.id
                            } else {
                                page.choose(modelData.id)
                            }
                        }
                        contentItem: Row {
                            spacing: Theme.spacing
                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                source: page.iconFor(sectionTab.modelData.id)
                                size: Theme.iconSizeSmall
                                color: sectionTab.current ? Theme.text : Theme.textSecondary
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: sectionTab.availableWidth - Theme.iconSizeSmall - Theme.spacing
                                text: sectionTab.text
                                elide: Text.ElideRight
                                color: sectionTab.current || sectionTab.hovered ? Theme.text : Theme.textSecondary
                                font.pixelSize: Theme.fontSizeBody
                                font.weight: sectionTab.current ? Theme.fontWeightHeavy : Theme.fontWeightBold
                            }
                        }
                        background: RowHighlight {
                            lit: sectionTab.visualFocus
                            restColor: sectionTab.current ? Qt.alpha(Theme.text, 0.09)
                                     : sectionTab.hovered ? Qt.alpha(Theme.text, 0.04) : "transparent"
                        }
                    }
                }
            }
        }
    }

    // The right side: a card per section.
    ListView {
        SmoothWheel {}
        id: list
        objectName: "settingsList"
        x: page.wide ? side.x + side.width + Theme.spacingHuge : 0
        y: page.wide ? 0 : side.y + side.height + Theme.spacingSmall
        width: page.wide ? Math.min(page.width - x - Theme.pageMargin, page.cardsMaxWidth) : page.width
        height: page.height - y
        leftMargin: page.wide ? 0 : Theme.pageMargin
        rightMargin: page.wide ? 0 : Theme.pageMargin
        topMargin: Theme.spacingLarge
        bottomMargin: Theme.spacingHuge
        clip: true
        focus: true
        keyNavigationEnabled: true
        footer: Text {
            objectName: "settingsVersionFooter"
            visible: !page.wide
            height: visible ? implicitHeight + Theme.spacingLarge : 0
            verticalAlignment: Text.AlignBottom
            leftPadding: Theme.spacing
            text: page.versionLabel
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSizeSmall
        }
        boundsBehavior: Flickable.StopAtBounds
        spacing: 0
        model: search
        Keys.onLeftPressed: (event) => {
            event.accepted = page.wide
            if (page.wide) sectionList.focusCurrent()
        }
        // A window widened past `wide` drops the side margins: no sideways
        // offset is left over.
        onLeftMarginChanged: contentX = -leftMargin
        onContentYChanged: page.updateCurrent()
        onCurrentIndexChanged: if (currentItem && currentItem.activeFocus) page.updateCurrent()

        section.property: "sectionTitle"
        section.delegate: Item {
            required property string section
            width: ListView.view.width - ListView.view.leftMargin - ListView.view.rightMargin
            implicitHeight: title.implicitHeight + Theme.spacingLarge + Theme.spacing
            Text {
                id: title
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Theme.spacing
                text: parent.section
                color: Theme.text
                font.pixelSize: Theme.fontSizeTitle
                font.weight: Theme.fontWeightHeavy
            }
        }

        delegate: Item {
            id: cell
            required property int index
            required property string sectionId
            required property string key
            required property string type
            required property string label
            required property string description
            required property var value
            required property var choices
            required property real minimum
            required property real maximum
            required property real step
            required property string unit
            required property bool requiresRestart
            required property bool isDefault
            required property string confirmation
            required property string actionText
            required property bool available
            readonly property bool first: ListView.previousSection !== ListView.section
            readonly property bool last: ListView.nextSection !== ListView.section

            width: ListView.view.width - ListView.view.leftMargin - ListView.view.rightMargin
            implicitHeight: settingRow.implicitHeight + (first ? Theme.spacingSmall : 0) + (last ? Theme.spacingSmall : 0)
            focus: ListView.isCurrentItem
            Accessible.ignored: true

            // The section's card, drawn a piece per row.
            Rectangle {
                anchors.fill: parent
                color: Theme.surface
                topLeftRadius: cell.first ? Theme.radiusLarge : 0
                topRightRadius: cell.first ? Theme.radiusLarge : 0
                bottomLeftRadius: cell.last ? Theme.radiusLarge : 0
                bottomRightRadius: cell.last ? Theme.radiusLarge : 0
            }
            Rectangle {
                visible: !cell.first
                x: Theme.spacingLarge
                width: parent.width - 2 * Theme.spacingLarge
                height: 1
                color: Theme.divider
            }

            SettingRow {
                id: settingRow
                x: Theme.spacingSmall
                y: cell.first ? Theme.spacingSmall : 0
                width: parent.width - Theme.spacingSmall - Theme.spacingLarge
                focus: true
                highlight: search.text
                key: cell.key
                type: cell.type
                label: cell.label
                description: cell.description
                value: cell.value
                choices: cell.choices
                minimum: cell.minimum
                maximum: cell.maximum
                step: cell.step
                unit: cell.unit
                requiresRestart: cell.requiresRestart
                confirmation: cell.confirmation
                actionText: cell.actionText
                available: cell.available
            }
        }
    }

    StateMessage {
        objectName: "settingsNothingFound"
        anchors.centerIn: list
        visible: searchField.text.trim().length > 0 && search.count === 0
        kind: "empty"
        iconSource: Icons.search
        title: qsTr("No settings match “%1”.").arg(searchField.text.trim())
    }
}

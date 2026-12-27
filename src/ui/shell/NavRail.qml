pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell

// The navigation rail on the left of every page with chrome: icons with
// short names under them. From the top: the app's sign (Back in its place
// while there is somewhere to go back to), Search, the main destinations
// (Navigator navEntries placed "primary": Home, Rooms), Downloads while the
// server is out of reach or downloads run, then the server's libraries
// (given by the application: the shell does not know the library module),
// and at the bottom the room (a module puts it in roomSlot) and the
// account, whose menu holds Settings, the other "account" destinations,
// TV mode and Sign out.
//
// The whole rail scrolls when it does not fit (a low window, TV mode).
// Keys: Up and Down move along the rail; Right leaves it for the page
// (`leaveRight`, the page takes its focus back); a page enters it at the
// current entry (focusCurrentEntry).
FocusScope {
    id: rail

    property string accountName
    // Under the name in the menu: the server and its address.
    property string accountDetail
    // Without the server the libraries cannot open, and Downloads come in.
    property bool offline: false
    // Downloads running: how far the queue is (0 to 1); below 0 none run.
    property real downloadProgress: -1
    // The server's libraries: a model with itemId, name and collectionType
    // roles (HomeModel.libraries), and the route each opens.
    property var libraries: null
    property var libraryRoute: (itemId, collectionType) => "library/" + itemId
    // The library the current page shows when its route does not say
    // (a bare "library" opens the last one used).
    property string currentLibraryId: ""
    // A module's item at the bottom, above the account (the room).
    readonly property alias roomSlot: roomSlot
    signal signOutRequested()
    // Right from the rail: the page takes the focus back.
    signal leaveRight()

    readonly property var primaryEntries: Navigator.navEntries.filter(
        (entry) => entry.placement === "primary" && entry.route !== "library"
                   && entry.route !== "music" && entry.route !== "search")
    readonly property var accountEntries: Navigator.navEntries.filter(
        (entry) => entry.placement === "account" && !(rail.showDownloads && entry.route === "downloads"))
    readonly property bool hasDownloadsRoute: Navigator.navEntries.some((entry) => entry.route === "downloads")
    readonly property bool showDownloads: hasDownloadsRoute && (offline || downloadProgress >= 0)
    // Whether a route of the music or Live TV screens is open to this user.
    function routeListed(route) {
        return Navigator.navEntries.some((entry) => entry.route === route)
    }

    // A listed route's name as the navigator gives it (translated there).
    function entryText(route, fallback) {
        const entry = Navigator.navEntries.find((e) => e.route === route)
        return entry ? (entry.shortText || entry.text) : fallback
    }
    function iconFor(name) { return Icons[name] !== undefined ? Icons[name] : name }
    // The icon of a library by its kind.
    function libraryIcon(collectionType) {
        switch (collectionType) {
        case "movies": return Icons.movie
        case "tvshows": return Icons.tv
        case "music": return Icons.music
        case "livetv": return Icons.liveTv
        case "boxsets": return Icons.collections
        case "homevideos":
        case "photos": return Icons.folder
        default: return Icons.sparkles
        }
    }

    // Every entry that can take the focus, top to bottom.
    function entries() {
        const out = []
        const walk = (item) => {
            for (const child of item.children) {
                if (!child.visible)
                    continue
                if (child.railEntry === true && child.enabled)
                    out.push(child)
                else
                    walk(child)
            }
        }
        walk(column)
        walk(bottom)
        return out
    }
    function focusCurrentEntry() {
        const list = rail.entries()
        const target = list.find((item) => item.current === true)
            || list.find((item) => item.objectName === "nav_home") || list[0]
        if (target)
            target.forceActiveFocus(Qt.TabFocusReason)
    }
    function move(step) {
        const list = rail.entries()
        const at = list.findIndex((item) => item.activeFocus)
        const next = at < 0 ? 0 : at + step
        if (next < 0 || next >= list.length)
            return
        list[next].forceActiveFocus(Qt.TabFocusReason)
        flick.show(list[next])
    }
    function openAccountMenu() { accountMenu.open() }

    implicitWidth: Theme.railWidth
    activeFocusOnTab: true

    Keys.onUpPressed: (event) => { rail.move(-1); event.accepted = true }
    Keys.onDownPressed: (event) => { rail.move(1); event.accepted = true }
    Keys.onRightPressed: (event) => { rail.leaveRight(); event.accepted = true }
    // Spatial navigation enters the rail here, at the current page's entry,
    // whichever entry was nearest.
    readonly property Item entryItem: {
        // Depends on what is current and on the entries made.
        void Navigator.currentRoute
        void rail.currentLibraryId
        void libraryList.count
        void rail.primaryEntries
        const list = rail.entries()
        return list.find((item) => item.current === true)
            || list.find((item) => item.objectName === "nav_home") || list[0] || null
    }

    Rectangle {
        objectName: "navRailFill"
        anchors.fill: parent
        // Reaches the window's edges also in TV mode (the items keep to
        // the safe area).
        anchors.leftMargin: -rail.parent.x
        anchors.topMargin: -rail.parent.y
        anchors.bottomMargin: -rail.parent.y
        color: Theme.surface
        Rectangle {
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: Theme.divider
        }
    }

    // One entry: an icon over its name (two lines at most).
    component RailButton: T.AbstractButton {
        id: button
        readonly property bool railEntry: true
        property url iconSource
        property bool current: false
        // A library's entry: dimmed while the server is out of reach.
        property Item iconItem: icon
        width: rail.width
        implicitHeight: Math.max(Theme.tvMode ? 84 : 58, label.y + label.height + (Theme.tvMode ? 10 : 7))
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Accessible.name: text
        Accessible.role: Accessible.Button
        Keys.onReturnPressed: button.clicked()
        Keys.onEnterPressed: button.clicked()
        opacity: enabled ? 1 : 0.4

        background: Rectangle {
            x: Theme.tvMode ? 10 : 7
            width: parent.width - 2 * x
            height: parent.height
            radius: Theme.radius
            color: button.current ? Qt.alpha(Theme.text, 0.11)
                 : button.hovered || button.down ? Qt.alpha(Theme.text, 0.06) : "transparent"
            FocusFrame { shown: button.visualFocus; inset: 0 }
        }
        contentItem: Item {
            Icon {
                id: icon
                anchors.horizontalCenter: parent.horizontalCenter
                y: Theme.tvMode ? 12 : 9
                source: button.iconSource
                size: Theme.tvMode ? 32 : 22
                color: button.current || button.hovered ? Theme.text : Theme.textSecondary
            }
            Text {
                id: label
                objectName: "railLabel"
                anchors.horizontalCenter: parent.horizontalCenter
                y: icon.y + icon.height + (Theme.tvMode ? 6 : 4)
                width: button.width - (Theme.tvMode ? 20 : 12)
                text: button.text
                color: button.current || button.hovered ? Theme.text : Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall
                font.weight: Theme.fontWeightBold
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                lineHeight: 0.95
            }
        }
        ToolTipLabel {
            shown: button.hovered && label.truncated
            text: button.text
        }
    }

    Flickable {
        id: flick
        objectName: "navRailFlick"
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.height + bottom.height
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        // Scrolls an entry reached by keys into view.
        function show(item) {
            const top = item.mapToItem(flick.contentItem, 0, 0).y
            if (top < contentY)
                contentY = top
            else if (top + item.height > contentY + height)
                contentY = Math.min(contentHeight - height, top + item.height - height)
        }

        Column {
            id: column
            width: rail.width
            topPadding: Theme.tvMode ? 20 : 14
            spacing: 2

            // The app's sign, or Back while there is somewhere to go back
            // to: the same room either way, so nothing below moves.
            Item {
                width: rail.width
                height: Theme.tvMode ? 64 : 48
                AppLogo {
                    objectName: "navRailLogo"
                    anchors.centerIn: parent
                    visible: !Navigator.canGoBack
                    size: Theme.tvMode ? 40 : 32
                }
                IconButton {
                    id: backButton
                    objectName: "backButton"
                    readonly property bool railEntry: true
                    anchors.centerIn: parent
                    visible: Navigator.canGoBack
                    iconSource: Icons.back
                    toolTipText: qsTr("Back")
                    onClicked: Navigator.back()
                }
            }

            RailButton {
                objectName: "nav_search"
                text: rail.entryText("search", "Search")
                iconSource: Icons.search
                current: Navigator.currentName === "search"
                onClicked: Navigator.navigate("search")
            }

            Repeater {
                model: rail.primaryEntries
                delegate: RailButton {
                    required property var modelData
                    objectName: "nav_" + modelData.route
                    text: modelData.shortText || modelData.text
                    iconSource: rail.iconFor(modelData.icon)
                    current: Navigator.currentName === modelData.route
                    onClicked: Navigator.navigate(modelData.route)
                }
            }

            // Downloads: while offline (what there is to watch) or while
            // they run, with a ring that fills as the queue goes.
            RailButton {
                id: downloadsButton
                objectName: "nav_downloads"
                visible: rail.showDownloads
                text: rail.entryText("downloads", "Downloads")
                iconSource: Icons.download
                current: Navigator.currentName === "downloads"
                onClicked: Navigator.navigate("downloads")
                Canvas {
                    id: ring
                    objectName: "downloadsRing"
                    visible: rail.downloadProgress >= 0
                    x: downloadsButton.iconItem.x + downloadsButton.iconItem.width / 2 - width / 2
                    y: downloadsButton.iconItem.y + downloadsButton.iconItem.height / 2 - height / 2
                    width: downloadsButton.iconItem.width + 12
                    height: width
                    readonly property real value: Math.max(0.02, Math.min(1, rail.downloadProgress))
                    readonly property color track: Qt.alpha(Theme.text, 0.18)
                    readonly property color fill: Theme.accent
                    onValueChanged: requestPaint()
                    onFillChanged: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.reset()
                        const r = width / 2 - 2
                        ctx.lineWidth = 2.5
                        ctx.strokeStyle = track
                        ctx.beginPath()
                        ctx.arc(width / 2, height / 2, r, 0, 2 * Math.PI)
                        ctx.stroke()
                        ctx.strokeStyle = fill
                        ctx.lineCap = "round"
                        ctx.beginPath()
                        ctx.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + 2 * Math.PI * value)
                        ctx.stroke()
                    }
                }
            }

            Rectangle {
                objectName: "navRailDivider"
                visible: libraryList.count > 0
                x: Theme.tvMode ? 28 : 22
                width: rail.width - 2 * x
                height: 1
                color: Theme.divider
                // Room above and below the line.
                Item { y: -6; width: 1; height: 13 }
            }
            Item { width: 1; height: 6; visible: libraryList.count > 0 }

            Repeater {
                id: libraryList
                model: rail.libraries
                delegate: RailButton {
                    required property string itemId
                    required property string name
                    required property string collectionType
                    readonly property string route: rail.libraryRoute(itemId, collectionType)
                    objectName: "lib_" + itemId
                    // Playlists have their own screens; music and Live TV
                    // only while the user may open them.
                    visible: collectionType !== "playlists"
                             && (route !== "music" || rail.routeListed("music"))
                             && (route !== "livetv" || rail.routeListed("livetv"))
                    enabled: !rail.offline
                    text: name
                    iconSource: rail.libraryIcon(collectionType)
                    current: Navigator.currentRoute === route
                             || (route.startsWith("library/") && Navigator.currentName === "library"
                                 && Navigator.currentRoute === "library" && rail.currentLibraryId === itemId)
                    onClicked: Navigator.navigate(route)
                }
            }
            Item { width: 1; height: Theme.spacing }
        }

        // The room and the account, kept to the bottom while the rail fits.
        Column {
            id: bottom
            width: rail.width
            y: Math.max(column.height, flick.height - height)
            bottomPadding: Theme.tvMode ? 16 : 12
            spacing: 2

            Item {
                id: roomSlot
                objectName: "navRailRoomSlot"
                width: rail.width
                height: childrenRect.height
            }

            RailButton {
                id: account
                objectName: "railAccount"
                visible: rail.accountName.length > 0
                text: rail.accountName
                current: accountMenu.visible
                onClicked: accountMenu.open()
                // The person's own colour, as on the sign-in page, in place
                // of an icon.
                Rectangle {
                    x: (account.width - width) / 2
                    y: Theme.tvMode ? 10 : 7
                    width: Theme.tvMode ? 36 : 26
                    height: width
                    radius: width / 2
                    color: Theme.avatarColor(rail.accountName)
                    Text {
                        anchors.centerIn: parent
                        text: rail.accountName.charAt(0).toUpperCase()
                        color: "white"
                        font.pixelSize: Theme.fontSizeBody
                        font.weight: Theme.fontWeightBold
                    }
                }
            }
        }
    }

    // The account's menu: Settings and the other "account" destinations,
    // TV mode (on or off) and Sign out.
    PopupMenu {
        id: accountMenu
        objectName: "accountMenu"
        anchorItem: account
        minimumWidth: 260
        title: rail.accountName
        subtitle: rail.accountDetail
        readonly property int tvIndex: rail.accountEntries.length
        entries: rail.accountEntries.map((entry) => entry.text)
                 .concat([Theme.tvMode ? qsTr("Leave TV mode") : qsTr("TV mode"), qsTr("Sign out")])
        icons: rail.accountEntries.map((entry) => rail.iconFor(entry.icon)).concat([Icons.tv, Icons.logout])
        currentIndex: {
            for (let i = 0; i < rail.accountEntries.length; ++i) {
                if (rail.accountEntries[i].route === Navigator.currentName)
                    return i
            }
            return -1
        }
        onActivated: (index) => {
            if (index < tvIndex)
                Navigator.navigate(rail.accountEntries[index].route)
            else if (index === tvIndex)
                CommandRegistry.run("interface.tvMode")
            else
                signOutConfirm.open()
        }
    }

    AppDialog {
        id: signOutConfirm
        objectName: "signOutConfirm"
        title: qsTr("Sign out")
        text: qsTr("Sign out of this server? Playback stops and the password is asked for again.")
        acceptText: qsTr("Sign out")
        destructive: true
        onAccepted: rail.signOutRequested()
    }
}

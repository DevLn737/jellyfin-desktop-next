import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls

// Shown for routes whose screen is not built yet.
RoutePage {
    id: page

    // The route's name is an internal one ("group"): not shown.
    title: qsTr("Not ready yet")

    StateMessage {
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.pageMargin, 420)
        kind: "empty"
        iconSource: Icons.info
        title: page.title
        retryVisible: false
    }
}

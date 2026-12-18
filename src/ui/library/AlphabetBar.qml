pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Controls

// The letters beside a library listed by name: choosing one scrolls to the
// first title starting with it (`letterChosen`). "#" is the start. The
// letters are the language's own alphabet; where that is not the Latin one
// (Russian), a switch at the top changes between the two, since a library
// holds titles in both. The letters take the focus too (Right from the
// grid's last column, then Up and Down); typing a letter on the grid does
// the same.
Item {
    id: bar

    readonly property string latin: "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    //: The letters titles start with, in order, for the library's
    //: alphabet bar; leave out letters no word starts with.
    readonly property string localLetters: qsTr("ABCDEFGHIJKLMNOPQRSTUVWXYZ")
    readonly property bool twoAlphabets: localLetters !== latin
    property bool showLatin: false
    readonly property var letters: ["#"].concat((twoAlphabets && !showLatin ? localLetters : latin).split(""))
    // A letter is never shorter than this (a pointer target). On a short
    // window only every second (third...) letter shows, the first and last
    // always; typing a letter on the grid still reaches the others.
    readonly property int minimumStep: 16
    // The last letter keeps a margin from the window's bottom edge.
    readonly property real space: height - switchButton.height - Theme.spacing
    readonly property var shown: {
        const fitting = Math.floor(Math.max(0, space) / minimumStep)
        for (let every = 1; every < letters.length; ++every) {
            const picked = letters.filter((letter, index) => index % every === 0 || index === letters.length - 1)
            if (picked.length <= fitting)
                return picked
        }
        return [letters[0], letters[letters.length - 1]]
    }
    readonly property int step: Math.max(minimumStep, Math.min(26, Math.floor(space / Math.max(1, shown.length))))
    // Too short for even a handful of letters: the bar steps aside.
    readonly property bool fits: space >= minimumStep * 4

    signal letterChosen(string letter)

    implicitWidth: 36
    opacity: fits ? 1 : 0
    enabled: fits

    T.AbstractButton {
        id: switchButton
        objectName: "alphabetSwitch"
        anchors.horizontalCenter: parent.horizontalCenter
        visible: bar.twoAlphabets
        width: bar.width
        height: visible ? 28 : 0
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Accessible.name: qsTr("Switch alphabet")
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        onClicked: bar.showLatin = !bar.showLatin
        FocusFrame { shown: switchButton.visualFocus; inset: 0 }
        Text {
            anchors.centerIn: parent
            readonly property string other: bar.showLatin ? bar.localLetters : bar.latin
            text: other.charAt(0) + "–" + other.charAt(other.length - 1)
            color: switchButton.hovered ? Theme.text : Theme.accent
            font.pixelSize: Theme.fontSizeSmall
            font.weight: Theme.fontWeightBold
        }
    }

    Column {
        anchors.top: switchButton.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        Repeater {
            model: bar.shown
            T.AbstractButton {
                id: letter
                required property string modelData
                objectName: "letter_" + modelData
                width: bar.width
                height: bar.step
                focusPolicy: Qt.StrongFocus
                hoverEnabled: true
                Accessible.name: modelData
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                onClicked: bar.letterChosen(modelData)
                Rectangle {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, parent.height + 6)
                    height: parent.height
                    radius: Theme.radiusSmall
                    color: letter.hovered ? Theme.surfaceHover : "transparent"
                    FocusFrame { shown: letter.visualFocus; inset: 0 }
                }
                Text {
                    anchors.centerIn: parent
                    text: letter.modelData
                    color: letter.hovered ? Theme.text : Theme.textSecondary
                    font.pixelSize: Math.min(Theme.fontSizeSmall, bar.step - 2)
                    font.weight: Theme.fontWeightNormal
                }
            }
        }
    }
}

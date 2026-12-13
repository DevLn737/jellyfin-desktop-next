import QtQuick
import QtQuick.Templates as T
import Jfd.Ui.Theme
import Jfd.Ui.Shell

// The music keys on every screen while there is music in the queue: Space
// plays and pauses, Ctrl+Right and Ctrl+Left go to the next and previous
// track, Ctrl+Up and Ctrl+Down change the volume. Not in a text field, not
// over a dialog or menu, not while a video plays or its player is open (it
// has its own keys). Space stays with a control that has the keyboard focus
// (its focus frame shows), so it still presses that button.
Item {
    id: keys

    // Volume change per press.
    property int volumeStep: 5

    readonly property Item focusItem: Window.activeFocusItem
    readonly property bool active: MusicSession.queueSize > 0 && !MusicSession.videoActive
                                   && Navigator.currentName !== "player"
                                   && !isTextField(focusItem) && !inPopup(focusItem)

    function isTextField(item) {
        return item !== null && item.cursorPosition !== undefined && item.selectedText !== undefined
    }
    // A dialog, a menu, the command palette or the on-screen keyboard.
    function inPopup(item) {
        const overlay = T.Overlay.overlay
        for (let p = item; p; p = p.parent)
            if (p === overlay) return true
        return false
    }

    Shortcut {
        sequences: ["Space"]
        enabled: keys.active && !(keys.focusItem && keys.focusItem.visualFocus === true)
        onActivated: MusicSession.active ? MusicSession.togglePause() : MusicSession.resume()
    }
    Shortcut {
        sequences: ["Ctrl+Right"]
        enabled: keys.active
        onActivated: if (MusicSession.hasNext) MusicSession.next()
    }
    Shortcut {
        sequences: ["Ctrl+Left"]
        enabled: keys.active
        onActivated: MusicSession.previous()
    }
    Shortcut {
        sequences: ["Ctrl+Up"]
        enabled: keys.active
        onActivated: MusicSession.volume = Math.min(100, MusicSession.volume + keys.volumeStep)
    }
    Shortcut {
        sequences: ["Ctrl+Down"]
        enabled: keys.active
        onActivated: MusicSession.volume = Math.max(0, MusicSession.volume - keys.volumeStep)
    }
}

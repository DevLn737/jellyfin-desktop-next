import QtQuick

// The mouse wheel on a value (the speed, the volume): one step per notch,
// up for more. A touchpad's exact scroll adds up to a step every 40 px;
// natural scrolling counts the way the fingers move. Put it inside the
// control and handle `stepped`.
WheelHandler {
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
    }
}

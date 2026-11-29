pragma ComponentBehavior: Bound

import QtQuick
import GameScrcpy.Theme

// A thin rail beside a flickable that shows how much of the list is on screen and lets it be
// dragged. A list of a thousand files gives no clue that nine hundred of them are further down; the
// rail is that clue, and where the thumb sits is the answer to "how far am I".
Item {
    id: rail

    required property Flickable target

    // A long list is exactly the case this is for, but a rail over three rows is noise.
    readonly property bool needed: rail.target !== null
                                   && rail.target.contentHeight > rail.target.height + Theme.size.stroke
    readonly property real ratio: rail.needed
                                  ? Math.max(0.06, rail.target.height / rail.target.contentHeight) : 1
    readonly property real maxContentY: rail.target !== null
                                        ? Math.max(0, rail.target.contentHeight - rail.target.height) : 0
    readonly property real progress: rail.maxContentY > 0
                                     ? Math.min(1, Math.max(0, rail.target.contentY / rail.maxContentY)) : 0

    implicitWidth: Theme.size.scrollBar
    implicitHeight: Theme.size.scrollThumb
    width: Theme.size.scrollBar
    visible: rail.needed

    readonly property real thumbHeight: Math.max(Theme.size.scrollThumb, rail.height * rail.ratio)

    function scrub(y) {
        if (!rail.needed)
            return
        const travel = Math.max(Theme.size.stroke, rail.height - rail.thumbHeight)
        const wanted = Math.min(1, Math.max(0, (y - rail.thumbHeight / 2) / travel))
        rail.target.contentY = wanted * rail.maxContentY
    }

    Rectangle {
        id: track

        anchors.fill: parent
        radius: width / 2
        color: Theme.colors.stateHover
    }

    Rectangle {
        id: thumb

        objectName: "scrollThumb"
        width: parent.width
        height: rail.thumbHeight
        radius: width / 2
        y: (rail.height - rail.thumbHeight) * rail.progress
        color: drag.containsMouse || drag.pressed ? Theme.colors.textSecondary
                                                  : Theme.colors.strokeStrong
    }

    MouseArea {
        id: drag

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.ArrowCursor
        onPressed: mouse => rail.scrub(mouse.y)
        onPositionChanged: mouse => {
            if (drag.pressed)
                rail.scrub(mouse.y)
        }
    }
}

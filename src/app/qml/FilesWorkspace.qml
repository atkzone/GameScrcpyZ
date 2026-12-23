pragma ComponentBehavior: Bound

import QtQuick
import GameScrcpy.Theme
import GameScrcpy.App

// Holds the one or two file panes. The page itself knows nothing about splitting: it is given a
// pane number and a back end, so the same file serves the left and the right side.
Item {
    id: workspace

    required property string serial
    // The phone the second split pane shows. Empty keeps both panes on `serial`; pointing it at
    // another connected phone is what moves and copies between phones go through.
    property string secondSerial: ""

    // Vertical means a vertical divider, so the panes sit side by side.
    readonly property bool sideBySide: FilePanes.orientation === "vertical"
    readonly property bool split: FilePanes.split
    readonly property int grip: Theme.space.sm

    signal back()

    Loader {
        id: first

        objectName: "filesPaneFirst"
        x: 0
        y: 0
        width: workspace.split && workspace.sideBySide
               ? Math.round(parent.width * FilePanes.ratio - workspace.grip / 2) : parent.width
        height: workspace.split && !workspace.sideBySide
                ? Math.round(parent.height * FilePanes.ratio - workspace.grip / 2) : parent.height
        active: true
        sourceComponent: FilesPage {
            serial: workspace.serial
            primarySerial: workspace.serial
            pane: 0
            files: FilePanes.firstPane
            onBack: workspace.back()
        }
    }

    // Only built when the split is on, so an unsplit page does not keep a second listing going.
    Loader {
        id: second

        objectName: "filesPaneSecond"
        active: workspace.split
        visible: workspace.split
        x: workspace.sideBySide ? first.width + workspace.grip : 0
        y: workspace.sideBySide ? 0 : first.height + workspace.grip
        width: Math.max(0, parent.width - x)
        height: Math.max(0, parent.height - y)
        sourceComponent: FilesPage {
            serial: workspace.secondSerial !== "" ? workspace.secondSerial : workspace.serial
            primarySerial: workspace.serial
            pane: 1
            files: FilePanes.secondPane
            compact: true
            onDeviceRequested: chosen => workspace.secondSerial = chosen === workspace.serial ? "" : chosen
        }
    }

    Rectangle {
        id: gripBar

        objectName: "filesSplitGrip"
        visible: workspace.split
        x: workspace.sideBySide ? Math.round(parent.width * FilePanes.ratio - width / 2) : 0
        y: workspace.sideBySide ? 0 : Math.round(parent.height * FilePanes.ratio - height / 2)
        width: workspace.sideBySide ? workspace.grip : parent.width
        height: workspace.sideBySide ? parent.height : workspace.grip
        color: gripMouse.containsMouse || gripMouse.pressed ? Theme.colors.accentLine
                                                            : Theme.colors.strokeSubtle

        MouseArea {
            id: gripMouse

            property bool moving: false

            anchors.fill: parent
            hoverEnabled: true
            cursorShape: workspace.sideBySide ? Qt.SplitHCursor : Qt.SplitVCursor
            onPressed: gripMouse.moving = true
            onReleased: {
                gripMouse.moving = false
                FilePanes.setRatio(FilePanes.ratio)
            }
            onCanceled: gripMouse.moving = false
            onPositionChanged: mouse => {
                if (!gripMouse.moving)
                    return
                const at = gripMouse.mapToItem(workspace, mouse.x, mouse.y)
                if (workspace.sideBySide)
                    FilePanes.previewRatio(at.x / Math.max(1, workspace.width))
                else
                    FilePanes.previewRatio(at.y / Math.max(1, workspace.height))
            }
            onDoubleClicked: FilePanes.setRatio(0.5)
        }
    }
}

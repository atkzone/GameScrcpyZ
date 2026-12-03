pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.Icons
import GameScrcpy.App

// Pointing at a subfolder instead of typing a pattern. The list walks down the pair's own folder,
// because the rules are relative to it: what is picked here reads the same on both sides.
Dialog {
    id: picker

    objectName: "syncFilterPicker"
    title: picker.forInclude ? qsTr("Only sync these") : qsTr("Never sync these")
    acceptText: qsTr("Add to the list")
    rejectText: qsTr("Cancel")
    width: Theme.size.dialogWidth

    // Which pair's folder is being walked, and which of its two lists the choices go to.
    property string pairId: ""
    property bool forInclude: true
    // Where the list is now, as a path below the pair's root; empty at the top.
    property string path: ""
    property var items: []
    // rel -> whether it is a folder, for everything ticked so far. Kept across folders so that a
    // folder and a file two levels apart can be picked in one go.
    property var checked: ({})
    property string problem: ""

    readonly property int chosenCount: Object.keys(picker.checked).length
    readonly property string here: picker.path === "" ? qsTr("the whole folder") : picker.path

    function start(id: string, include: bool) {
        picker.pairId = id
        picker.forInclude = include
        picker.path = ""
        picker.checked = ({})
        picker.problem = ""
        picker.reload()
        picker.open()
    }

    function reload() {
        picker.items = picker.pairId === "" ? [] : FolderSync.browsePair(picker.pairId, picker.path)
    }

    function openFolder(rel: string) {
        picker.path = rel
        picker.reload()
    }

    // One level up, or the top when already there: the line at the top says where the walk is.
    function goUp() {
        const cut = picker.path.lastIndexOf("/")
        picker.path = cut < 0 ? "" : picker.path.slice(0, cut)
        picker.reload()
    }

    function ticked(rel: string): bool {
        return picker.checked[rel] !== undefined
    }

    function toggle(rel: string, directory: bool) {
        const next = Object.assign({}, picker.checked)
        if (next[rel] !== undefined)
            delete next[rel]
        else
            next[rel] = directory
        picker.checked = next
    }

    onAccepted: {
        const chosen = Object.keys(picker.checked)
        if (chosen.length === 0)
            return
        let refused = ""
        for (const rel of chosen) {
            const directory = picker.checked[rel] === true
            const wanted = picker.forInclude
                ? FolderSync.addInclude(picker.pairId, rel, directory)
                : FolderSync.addExclude(picker.pairId, rel, directory)
            if (wanted !== "" && refused === "")
                refused = wanted
        }
        if (refused !== "") {
            picker.problem = refused
            picker.open()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.space.sm

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space.xs

            Button {
                tone: "ghost"
                small: true
                iconName: "arrow-left"
                text: qsTr("Up")
                enabled: picker.path !== ""
                onClicked: picker.goUp()
            }

            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: picker.here
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
                elide: Text.ElideMiddle
            }
        }

        ListView {
            id: rows

            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 320)
            clip: true
            model: picker.items
            spacing: Theme.space.xxs

            delegate: Rectangle {
                id: entryRow

                required property var modelData

                readonly property bool folder: modelData.directory === true

                width: rows.width
                height: Theme.size.listItem
                radius: Theme.radius.sm
                color: picker.ticked(modelData.rel) ? Theme.colors.accentSubtle : "transparent"

                // The tick is drawn here rather than taken from Checkbox: a bound `checked` loses its
                // binding the first time it is pressed, and the row would then stop following the
                // picker's own map.
                Rectangle {
                    id: tick

                    anchors.left: parent.left
                    anchors.leftMargin: Theme.space.sm
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.size.iconSmall
                    height: width
                    radius: Theme.radius.sm
                    color: picker.ticked(entryRow.modelData.rel) ? Theme.colors.accent : "transparent"
                    border.width: Theme.size.stroke
                    border.color: picker.ticked(entryRow.modelData.rel) ? Theme.colors.accent
                                                                        : Theme.colors.strokeStrong

                    Icon {
                        anchors.centerIn: parent
                        visible: picker.ticked(entryRow.modelData.rel)
                        name: "check"
                        size: Theme.size.iconSmall - 2
                        color: Theme.colors.textOnAccent
                    }
                }

                Icon {
                    anchors.left: tick.right
                    anchors.leftMargin: Theme.space.sm
                    anchors.verticalCenter: parent.verticalCenter
                    name: entryRow.folder ? "folder-open" : "doc-page"
                    size: Theme.size.iconSmall
                    color: Theme.colors.textTertiary
                }

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.space.sm + Theme.size.iconSmall * 2 + Theme.space.sm
                    anchors.right: enterButton.left
                    anchors.rightMargin: Theme.space.sm
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: entryRow.modelData.name
                    color: Theme.colors.textPrimary
                    font.pixelSize: Theme.type.body.size
                    elide: Text.ElideRight
                }

                Button {
                    id: enterButton

                    visible: entryRow.folder
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.space.sm
                    anchors.verticalCenter: parent.verticalCenter
                    tone: "ghost"
                    small: true
                    iconName: "chevron-right"
                    toolTip: qsTr("Open this folder")
                    onClicked: picker.openFolder(entryRow.modelData.rel)
                }

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    onClicked: {
                        if (entryRow.folder)
                            picker.openFolder(entryRow.modelData.rel)
                        else
                            picker.toggle(entryRow.modelData.rel, false)
                    }
                    // Below the tick and the open button, which take their own clicks first.
                    z: -1
                }
            }

            Text {
                anchors.centerIn: parent
                visible: rows.count === 0
                textFormat: Text.PlainText
                text: qsTr("Nothing in here")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.caption.size
            }
        }

        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: picker.problem !== ""
                ? picker.problem
                : qsTr("%n chosen", "", picker.chosenCount)
            color: picker.problem !== "" ? Theme.colors.warningText : Theme.colors.textTertiary
            font.pixelSize: Theme.type.caption.size
            wrapMode: Text.Wrap
        }
    }
}

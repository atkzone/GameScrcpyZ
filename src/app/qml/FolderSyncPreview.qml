pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.Icons
import GameScrcpy.App

// The "what would this run do" screen, as the two-column comparison the user compares by: the
// computer's folder on the left, the phone's on the right, one action between them, and the rows
// that need attention coloured the way a file manager colours them. Every row starts at the plan's
// own answer, which is the one thing a preview is for: seeing a file and deciding about it before
// anything is copied or removed.
Dialog {
    id: dialog

    objectName: "syncPreviewDialog"
    title: qsTr("Preview")
    acceptText: qsTr("Run this plan")
    rejectText: qsTr("Cancel")

    width: Theme.size.compareWidth

    // rel -> choice name, only for rows the user changed.
    property var decisions: ({})
    property string pairId: ""
    property string menuRel: ""

    readonly property var preview: FolderSync.preview
    readonly property var counts: preview.counts !== undefined ? preview.counts : ({})
    readonly property var items: preview.items !== undefined ? preview.items : []
    readonly property bool ready: preview.pairId === dialog.pairId && dialog.pairId !== ""
    readonly property bool compares: FolderSync.compareTool !== ""

    readonly property int gap: Theme.space.xs
    readonly property int sizeWidth: 74
    readonly property int timeWidth: 92
    readonly property int actionWidth: 118
    readonly property int extWidth: 44
    // What is left after the fixed columns, split between the two sides.
    readonly property int nameWidth: Math.max(90, Math.floor((dialog.availableWidth - dialog.sizeWidth * 2
                                                              - dialog.timeWidth * 2 - dialog.actionWidth
                                                              - dialog.extWidth - dialog.gap * 7) / 2))

    signal toastRequested(string message, string tone)

    function openFor(id) {
        dialog.pairId = id
        dialog.decisions = ({})
        FolderSync.previewPair(id)
        dialog.open()
    }

    function decided(rel) {
        return dialog.decisions[rel] !== undefined ? dialog.decisions[rel] : "follow"
    }

    function decide(rel, choice) {
        const next = Object.assign({}, dialog.decisions)
        if (choice === "follow")
            delete next[rel]
        else
            next[rel] = choice
        dialog.decisions = next
    }

    function choiceList() {
        const out = []
        for (const rel in dialog.decisions)
            out.push({ rel: rel, choice: dialog.decisions[rel] })
        return out
    }

    // Only the choices that make sense for this row: there is nothing to copy here from a side that
    // does not hold the file, and the run would drop such a decision anyway.
    function optionNames(item) {
        const out = ["follow"]
        if (item.hasLocal)
            out.push("push")
        if (item.hasRemote)
            out.push("pull")
        if (item.hasLocal || item.hasRemote)
            out.push("delete-both")
        out.push("skip")
        return out
    }

    function optionLabel(name) {
        switch (name) {
        case "push":
            return qsTr("Copy to the phone")
        case "pull":
            return qsTr("Copy here")
        case "delete-both":
            return qsTr("Delete both copies")
        case "skip":
            return qsTr("Leave it alone")
        default:
            return qsTr("Follow the plan")
        }
    }

    // What the action column says before the user changes anything, worded the way the plan reads:
    // "Copy to the phone" rather than "Push", with an arrow that points the way the bytes go.
    function actionText(item) {
        switch (item.action) {
        case "push":
            return qsTr("Copy to the phone")
        case "pull":
            return qsTr("Copy here")
        case "adopt":
            return qsTr("Copy to the phone")
        case "conflict":
            return qsTr("Conflict")
        case "quarantine-local":
        case "delete-local":
            return qsTr("Delete here")
        case "trash-remote":
        case "delete-remote":
            return qsTr("Delete on the phone")
        case "skipped":
            return qsTr("Skipped")
        case "forget":
            return qsTr("Forgotten")
        default:
            return qsTr("Same on both")
        }
    }

    function actionIcon(item) {
        switch (item.group) {
        case "copy":
            return item.action === "pull" ? "arrow-left" : "chevron-right"
        case "conflict":
            return "triangle-alert"
        case "remove":
            return "trash-2"
        case "skip":
            return "minus"
        default:
            return "check"
        }
    }

    function rowInk(item) {
        switch (item.group) {
        case "conflict":
            return Theme.colors.warningText
        case "copy":
            return Theme.colors.successText
        case "remove":
            return Theme.colors.dangerText
        case "skip":
            return Theme.colors.textTertiary
        default:
            return Theme.colors.textSecondary
        }
    }

    function rowTint(item) {
        switch (item.group) {
        case "conflict":
            return Theme.colors.warningSubtle
        case "copy":
            return Theme.colors.successSubtle
        case "remove":
            return Theme.colors.dangerSubtle
        default:
            return "transparent"
        }
    }

    function sizeText(bytes, present) {
        if (!present)
            return ""
        if (bytes < 1024)
            return bytes.toString()
        if (bytes < 1048576)
            return (bytes / 1024).toFixed(0) + "K"
        return (bytes / 1048576).toFixed(1) + "M"
    }

    // The listing gives UTC seconds; the list reads it the way the file manager on this computer
    // shows it, so the two timestamps can be compared at a glance.
    function timeText(seconds, present) {
        if (!present || seconds <= 0)
            return ""
        const when = new Date(seconds * 1000)
        const pad = value => (value < 10 ? "0" : "") + value
        return when.getFullYear() + "-" + pad(when.getMonth() + 1) + "-" + pad(when.getDate()) + " "
               + pad(when.getHours()) + ":" + pad(when.getMinutes())
    }

    function nameText(item, side) {
        const has = side === "local" ? item.hasLocal : item.hasRemote
        if (!has)
            return ""
        const cut = item.rel.lastIndexOf("/")
        return cut >= 0 ? item.rel.substring(cut + 1) : item.rel
    }

    function rowHolds(item) {
        return dialog.menuRel === item.rel
    }

    function openChoices(item, anchor) {
        dialog.menuRel = item.rel
        choiceMenu.popup(anchor, 0, anchor.height)
    }

    onAccepted: {
        // Nothing was read, or the read failed: the buttons did their job by closing the dialog, but
        // there is no plan to run.
        if (!dialog.ready || dialog.preview.problem !== "")
            return
        const problem = FolderSync.syncChosen(dialog.pairId, dialog.choiceList())
        if (problem !== "")
            dialog.toastRequested(problem, "warn")
    }

    // A plain child column, the same shape the options dialog uses: the dialog owns the padding and
    // the buttons, this only lays out the table.
    Column {
        id: body

        width: dialog.availableWidth
        spacing: Theme.space.md

        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: dialog.ready ? dialog.preview.pairName : qsTr("Reading both folders…")
            color: Theme.colors.textPrimary
            font.pixelSize: Theme.type.label.size
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }

        Row {
            width: parent.width
            spacing: dialog.gap

            StatusPill {
                text: qsTr("Copy %1").arg(dialog.counts.copies ?? 0)
                tone: (dialog.counts.copies ?? 0) > 0 ? "live" : "idle"
            }

            StatusPill {
                text: qsTr("Delete %1").arg(dialog.counts.removals ?? 0)
                tone: (dialog.counts.removals ?? 0) > 0 ? "bad" : "idle"
            }

            StatusPill {
                text: qsTr("Conflicts %1").arg(dialog.counts.conflicts ?? 0)
                tone: (dialog.counts.conflicts ?? 0) > 0 ? "warn" : "idle"
            }

            StatusPill {
                text: qsTr("Same %1").arg(dialog.counts.same ?? 0)
                tone: "idle"
            }
        }

        InlineAlert {
            width: parent.width
            visible: dialog.ready && dialog.preview.problem !== ""
            tone: "bad"
            title: qsTr("Nothing can be planned")
            detail: dialog.preview.problem
        }

        // The two folder names over their half of the table, so a row reads "this here, that there".
        Row {
            width: parent.width
            spacing: dialog.gap
            visible: dialog.ready && dialog.preview.problem === ""

            Text {
                width: dialog.nameWidth + dialog.sizeWidth + dialog.timeWidth + dialog.gap * 2
                textFormat: Text.PlainText
                text: dialog.preview.local
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
            }

            Text {
                width: dialog.actionWidth
                textFormat: Text.PlainText
                text: qsTr("Action")
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
                font.weight: Font.DemiBold
                horizontalAlignment: Text.AlignHCenter
            }

            Text {
                width: dialog.nameWidth + dialog.sizeWidth + dialog.timeWidth + dialog.extWidth + dialog.gap * 2
                textFormat: Text.PlainText
                text: dialog.preview.remote
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
            }
        }

        Row {
            width: parent.width
            spacing: dialog.gap
            visible: dialog.ready && dialog.preview.problem === ""

            Text {
                width: dialog.nameWidth
                textFormat: Text.PlainText
                text: qsTr("Name")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
            }

            Text {
                width: dialog.sizeWidth
                textFormat: Text.PlainText
                text: qsTr("Bytes")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
                horizontalAlignment: Text.AlignRight
            }

            Text {
                width: dialog.timeWidth
                textFormat: Text.PlainText
                text: qsTr("Modified")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
            }

            Item {
                width: dialog.actionWidth
                height: 1
            }

            Text {
                width: dialog.nameWidth
                textFormat: Text.PlainText
                text: qsTr("Name")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
            }

            Text {
                width: dialog.sizeWidth
                textFormat: Text.PlainText
                text: qsTr("Bytes")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
                horizontalAlignment: Text.AlignRight
            }

            Text {
                width: dialog.timeWidth
                textFormat: Text.PlainText
                text: qsTr("Modified")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
            }

            Text {
                width: dialog.extWidth
                textFormat: Text.PlainText
                text: qsTr("Type")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
            }
        }

        ListView {
            id: rows

            objectName: "syncPreviewList"
            width: parent.width
            height: dialog.ready ? Theme.size.listItem * 8 : 0
            visible: dialog.ready && dialog.preview.problem === ""
            clip: true
            spacing: 1
            boundsBehavior: Flickable.StopAtBounds
            model: dialog.ready ? dialog.items : []

            delegate: Item {
                id: line

                required property var modelData
                required property int index

                readonly property bool changed: dialog.decided(line.modelData.rel) !== "follow"

                width: ListView.view.width
                height: Theme.size.listItem

                Rectangle {
                    anchors.fill: parent
                    color: line.changed ? Theme.colors.accentSubtle : dialog.rowTint(line.modelData)
                }

                Row {
                    anchors.fill: parent
                    spacing: dialog.gap

                    Row {
                        width: dialog.nameWidth
                        height: parent.height
                        spacing: Theme.space.xxs

                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: line.modelData.directory
                            name: "folder-open"
                            size: Theme.type.caption.size
                            color: Theme.colors.textTertiary
                        }

                        Text {
                            width: parent.width - (line.modelData.directory ? Theme.type.caption.size : 0)
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: dialog.nameText(line.modelData, "local")
                            color: dialog.rowInk(line.modelData)
                            font.pixelSize: Theme.type.caption.size
                            elide: Text.ElideMiddle
                        }
                    }

                    Text {
                        width: dialog.sizeWidth
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: dialog.sizeText(line.modelData.localSize, line.modelData.hasLocal)
                        color: Theme.colors.textSecondary
                        font.pixelSize: Theme.type.micro.size
                        horizontalAlignment: Text.AlignRight
                    }

                    Text {
                        width: dialog.timeWidth
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: dialog.timeText(line.modelData.localMtime, line.modelData.hasLocal)
                        color: Theme.colors.textSecondary
                        font.pixelSize: Theme.type.micro.size
                    }

                    // The action cell is the one control on the row: it says what will happen and
                    // opens the choices when it is clicked.
                    Rectangle {
                        id: actionCell

                        width: dialog.actionWidth
                        height: parent.height
                        radius: Theme.radius.md
                        color: actionTap.containsMouse || dialog.rowHolds(line.modelData)
                               ? Theme.colors.stateHover : "transparent"

                        Row {
                            anchors.centerIn: parent
                            spacing: Theme.space.xxs

                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: dialog.actionIcon(line.modelData)
                                size: Theme.type.caption.size
                                color: dialog.rowInk(line.modelData)
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, actionCell.width - Theme.type.caption.size * 2
                                                           - Theme.space.xxs)
                                textFormat: Text.PlainText
                                text: dialog.actionText(line.modelData)
                                color: dialog.rowInk(line.modelData)
                                font.pixelSize: Theme.type.micro.size
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            id: actionTap

                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: dialog.openChoices(line.modelData, actionCell)
                        }
                    }

                    Text {
                        width: dialog.nameWidth
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: dialog.nameText(line.modelData, "remote")
                        color: dialog.rowInk(line.modelData)
                        font.pixelSize: Theme.type.caption.size
                        elide: Text.ElideMiddle
                    }

                    Text {
                        width: dialog.sizeWidth
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: dialog.sizeText(line.modelData.remoteSize, line.modelData.hasRemote)
                        color: Theme.colors.textSecondary
                        font.pixelSize: Theme.type.micro.size
                        horizontalAlignment: Text.AlignRight
                    }

                    Text {
                        width: dialog.timeWidth
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: dialog.timeText(line.modelData.remoteMtime, line.modelData.hasRemote)
                        color: Theme.colors.textSecondary
                        font.pixelSize: Theme.type.micro.size
                    }

                    Row {
                        width: dialog.extWidth
                        height: parent.height
                        spacing: Theme.space.xxs

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: line.modelData.ext
                            color: Theme.colors.textTertiary
                            font.pixelSize: Theme.type.micro.size
                        }

                        Button {
                            objectName: "syncCompareButton"
                            anchors.verticalCenter: parent.verticalCenter
                            iconName: "file-diff"
                            tone: "ghost"
                            // Comparing needs both copies on this computer, so it is only offered
                            // where both exist and a program was pointed at.
                            visible: dialog.compares && line.modelData.hasLocal && line.modelData.hasRemote
                            toolTip: qsTr("Compare both copies")
                            Accessible.name: qsTr("Compare both copies")
                            onClicked: {
                                const problem = FolderSync.compareFile(dialog.pairId, line.modelData.rel)
                                if (problem !== "")
                                    dialog.toastRequested(problem, "warn")
                            }
                        }
                    }
                }
            }
        }

        Text {
            width: parent.width
            textFormat: Text.PlainText
            visible: dialog.ready && dialog.preview.truncated
            text: qsTr("Only the first rows are listed; the rest follows the plan.")
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.micro.size
            wrapMode: Text.WordWrap
        }

        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: qsTr("Click an action to decide about that file alone. Nothing is copied or removed "
                       + "until Run this plan.")
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.micro.size
            wrapMode: Text.WordWrap
        }
    }

    // One menu for the whole list: it opens next to the action cell of whichever row was clicked.
    Menu {
        id: choiceMenu

        objectName: "syncPreviewChoices"

        Instantiator {
            model: {
                const found = dialog.items.find(item => item.rel === dialog.menuRel)
                return found !== undefined ? dialog.optionNames(found) : []
            }
            delegate: MenuItem {
                required property string modelData

                choice: true
                chosen: dialog.decided(dialog.menuRel) === modelData
                text: dialog.optionLabel(modelData)
                onTriggered: dialog.decide(dialog.menuRel, modelData)
            }
            onObjectAdded: (index, object) => choiceMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => choiceMenu.removeItem(object)
        }
    }
}

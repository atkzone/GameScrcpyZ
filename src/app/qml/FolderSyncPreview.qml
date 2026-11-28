pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.Icons
import GameScrcpy.App

// The "what would this run do" screen. Every row is the plan's own answer until the user picks
// another, which is the one thing a preview is for: seeing a file and deciding about it before
// anything is copied or removed.
Dialog {
    id: dialog

    objectName: "syncPreviewDialog"
    title: qsTr("Preview")
    acceptText: qsTr("Run this plan")
    rejectText: qsTr("Cancel")

    // rel -> choice name, only for rows the user changed.
    property var decisions: ({})
    property string pairId: ""

    readonly property var preview: FolderSync.preview
    readonly property var counts: preview.counts !== undefined ? preview.counts : ({})
    readonly property var items: preview.items !== undefined ? preview.items : []
    readonly property bool ready: preview.pairId === dialog.pairId && dialog.pairId !== ""
    readonly property bool busy: FolderSync.running && !dialog.ready
    readonly property bool compares: FolderSync.compareTool !== ""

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

    function optionLabels(item) {
        return optionNames(item).map(name => {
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
        })
    }

    function groupLabel(group) {
        switch (group) {
        case "conflict":
            return qsTr("Both changed")
        case "copy":
            return qsTr("Copy")
        case "remove":
            return qsTr("Delete")
        case "skip":
            return qsTr("Skipped")
        default:
            return qsTr("Same")
        }
    }

    function groupTone(group) {
        switch (group) {
        case "conflict":
            return "warn"
        case "copy":
            return "live"
        case "remove":
            return "bad"
        default:
            return "idle"
        }
    }

    function sizeText(bytes) {
        if (bytes < 1024)
            return bytes + " B"
        if (bytes < 1048576)
            return (bytes / 1024).toFixed(0) + " KB"
        return (bytes / 1048576).toFixed(1) + " MB"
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
    // the buttons, this only lays out the list.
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

        Text {
            width: parent.width
            visible: dialog.ready
            textFormat: Text.PlainText
            text: dialog.preview.local + "  →  " + dialog.preview.remote
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.micro.size
            elide: Text.ElideMiddle
        }

        InlineAlert {
            width: parent.width
            visible: dialog.ready && dialog.preview.problem !== ""
            tone: "bad"
            title: qsTr("Nothing can be planned")
            detail: dialog.preview.problem
        }

        RowLayout {
            width: parent.width
            spacing: Theme.space.xs
            visible: dialog.ready && dialog.preview.problem === ""

            Repeater {
                model: dialog.ready ? [
                    { label: qsTr("Only here"), value: dialog.counts.onlyLocal, tone: "live" },
                    { label: qsTr("Only on the phone"), value: dialog.counts.onlyRemote, tone: "live" },
                    { label: qsTr("Conflicts"), value: dialog.counts.conflicts, tone: "warn" },
                    { label: qsTr("Copy"), value: dialog.counts.copies, tone: "idle" },
                    { label: qsTr("Delete"), value: dialog.counts.removals, tone: "bad" },
                    { label: qsTr("Same"), value: dialog.counts.same, tone: "idle" }
                ] : []

                delegate: StatusPill {
                    required property var modelData

                    text: modelData.label + " " + modelData.value
                    tone: modelData.value === 0 ? "idle" : modelData.tone
                }
            }
        }

        ListView {
            id: rows

            objectName: "syncPreviewList"
            width: parent.width
            height: dialog.ready ? Theme.size.listItem * 6 : 0
            visible: dialog.ready && dialog.preview.problem === ""
            clip: true
            spacing: Theme.space.xxs
            boundsBehavior: Flickable.StopAtBounds
            model: dialog.ready ? dialog.items : []

            delegate: RowLayout {
                id: line

                required property var modelData

                readonly property var names: dialog.optionNames(modelData)
                readonly property string chosen: dialog.decided(modelData.rel)

                width: ListView.view.width
                spacing: Theme.space.sm

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: line.modelData.rel
                        color: Theme.colors.textPrimary
                        font.pixelSize: Theme.type.caption.size
                        elide: Text.ElideMiddle
                    }

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: line.modelData.hasLocal ? dialog.sizeText(line.modelData.localSize)
                                                      : qsTr("not here")
                              + " · " + (line.modelData.hasRemote ? dialog.sizeText(line.modelData.remoteSize)
                                                                  : qsTr("not on the phone"))
                        color: Theme.colors.textTertiary
                        font.pixelSize: Theme.type.micro.size
                        elide: Text.ElideRight
                    }
                }

                StatusPill {
                    text: dialog.groupLabel(line.modelData.group)
                    tone: dialog.groupTone(line.modelData.group)
                }

                Button {
                    objectName: "syncCompareButton"
                    iconName: "file-diff"
                    tone: "ghost"
                    // Comparing needs both copies on this computer, so it is only offered where both
                    // exist and a program was pointed at.
                    visible: dialog.compares && line.modelData.hasLocal && line.modelData.hasRemote
                    toolTip: qsTr("Compare both copies")
                    Accessible.name: qsTr("Compare both copies")
                    onClicked: {
                        const problem = FolderSync.compareFile(dialog.pairId, line.modelData.rel)
                        if (problem !== "")
                            dialog.toastRequested(problem, "warn")
                    }
                }

                Select {
                    objectName: "syncPreviewChoice"
                    Layout.preferredWidth: Theme.size.readableWidth / 4
                    model: dialog.optionLabels(line.modelData)
                    currentIndex: Math.max(0, line.names.indexOf(line.chosen))
                    onActivated: index => {
                        dialog.decide(line.modelData.rel, line.names[index])
                        currentIndex = Qt.binding(() => Math.max(0, line.names.indexOf(line.chosen)))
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
    }
}

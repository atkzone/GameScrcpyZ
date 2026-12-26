pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.Icons
import GameScrcpy.App

// The sync board: "what would this run do", as the two-column comparison the user compares by. The
// computer's folder on the left, the phone's on the right, one action between them, and the rows that
// need attention coloured the way a file manager colours them.
//
// It is the sync page's list rather than a dialog over it. A run is decided per file, so the screen
// where that decision is made is the screen the page shows while a pair is being synced: the counts
// on top double as filters, the rows can be picked the way a file manager picks them, and one choice
// can be given to everything picked at once. Nothing is copied or removed until Run this plan.
Item {
    id: board

    objectName: "syncBoard"

    property string pairId: ""
    // rel -> choice name, only for rows the user changed.
    property var decisions: ({})
    // rel -> true, the rows picked for a bulk decision.
    property var selected: ({})
    property string anchorRel: ""
    property string menuRel: ""
    // "" shows every row; otherwise one of the plan's groups.
    property string filterGroup: ""

    readonly property var preview: FolderSync.preview
    readonly property var counts: preview.counts !== undefined ? preview.counts : ({})
    readonly property var allItems: preview.items !== undefined ? preview.items : []
    readonly property var items: board.filterGroup === ""
                                  ? board.allItems
                                  : board.allItems.filter(each => each.group === board.filterGroup)
    readonly property bool ready: board.preview.pairId === board.pairId && board.pairId !== ""
    readonly property bool compares: FolderSync.compareTool !== ""
    readonly property bool showing: board.pairId !== ""
    readonly property bool leftIsPhone: board.preview.leftKind === "phone"
    readonly property int selectedCount: Object.keys(board.selected).length

    function sideTitle(kind, serial, path) {
        if (kind !== "phone")
            return path
        const device = DeviceManager.deviceName(serial)
        return device !== "" ? device + " · " + path : path
    }

    readonly property int gap: Theme.space.xs
    readonly property int inset: Theme.space.lg
    readonly property int sizeWidth: 74
    readonly property int timeWidth: 92
    readonly property int actionWidth: 118
    readonly property int extWidth: 44
    readonly property int railWidth: Theme.size.scrollBar + Theme.space.xs
    // What is left after the fixed columns and the rail, split between the two sides.
    readonly property int nameWidth: Math.max(90, Math.floor((board.width - board.inset * 2
                                                              - board.sizeWidth * 2 - board.timeWidth * 2
                                                              - board.actionWidth - board.extWidth
                                                              - board.railWidth - board.gap * 7) / 2))

    signal toastRequested(string message, string tone)
    signal closed()

    function openFor(id) {
        board.pairId = id
        board.decisions = ({})
        board.selected = ({})
        board.anchorRel = ""
        board.filterGroup = ""
        board.menuRel = ""
        FolderSync.previewPair(id)
    }

    function close() {
        board.pairId = ""
        board.closed()
    }

    function decided(rel) {
        return board.decisions[rel] !== undefined ? board.decisions[rel] : "follow"
    }

    function decide(rel, choice) {
        const next = Object.assign({}, board.decisions)
        if (choice === "follow")
            delete next[rel]
        else
            next[rel] = choice
        board.decisions = next
    }

    function choiceList() {
        const out = []
        for (const rel in board.decisions)
            out.push({ rel: rel, choice: board.decisions[rel] })
        return out
    }

    // The counts above the table are the filters: clicking one narrows the list to those rows, and
    // clicking it again shows them all. A folder of two hundred changes is read one kind at a time.
    function toggleGroup(group) {
        board.filterGroup = board.filterGroup === group ? "" : group
        // The rows that scroll away are no longer visible, and a bulk decision must only ever reach
        // what the person can see -- the same rule the file list uses.
        board.selected = ({})
        board.anchorRel = ""
    }

    function isSelected(rel) {
        return board.selected[rel] === true
    }

    function clearSelection() {
        board.selected = ({})
        board.anchorRel = ""
    }

    // Ctrl+A takes every row the board is currently showing, respecting the active group filter the
    // same way the file list's select-all only takes the visible rows.
    function selectAllRows() {
        if (board.items.length === 0)
            return
        const next = {}
        for (const item of board.items)
            next[item.rel] = true
        board.selected = next
        board.anchorRel = ""
    }

    // Picking rows the way a file manager does: a click takes one, Ctrl adds and removes, Shift takes
    // the run from the last click to this one.
    function pick(item, modifiers) {
        const add = (modifiers & Qt.ControlModifier) !== 0
        const range = (modifiers & Qt.ShiftModifier) !== 0
        if (range && board.anchorRel !== "") {
            const rels = board.items.map(each => each.rel)
            const from = rels.indexOf(board.anchorRel)
            const to = rels.indexOf(item.rel)
            if (from >= 0 && to >= 0) {
                const next = add ? Object.assign({}, board.selected) : ({})
                for (let index = Math.min(from, to); index <= Math.max(from, to); ++index)
                    next[rels[index]] = true
                board.selected = next
                return
            }
        }
        if (add) {
            const next = Object.assign({}, board.selected)
            if (next[item.rel])
                delete next[item.rel]
            else
                next[item.rel] = true
            board.selected = next
            board.anchorRel = item.rel
            return
        }
        const next = {}
        next[item.rel] = true
        board.selected = next
        board.anchorRel = item.rel
    }

    // One choice for every picked row, skipping the rows it cannot mean -- there is nothing to copy
    // from a side that does not hold the file. The run would drop those decisions anyway; doing it
    // here keeps the table honest about what the buttons did.
    function applyToSelection(choice) {
        const next = Object.assign({}, board.decisions)
        let applied = 0
        let skipped = 0
        for (const rel in board.selected) {
            const found = board.allItems.find(each => each.rel === rel)
            if (found === undefined) {
                ++skipped
                continue
            }
            if (!board.optionNames(found).includes(choice)) {
                ++skipped
                continue
            }
            if (choice === "follow")
                delete next[rel]
            else
                next[rel] = choice
            ++applied
        }
        board.decisions = next
        if (applied === 0)
            board.toastRequested(qsTr("This choice does not apply to anything selected"), "warn")
        else if (skipped > 0)
            board.toastRequested(qsTr("%n change(s) made; the rest do not apply", "", applied), "info")
    }

    // The choices every picked row can take, in the order the first row offers them. Asking each row
    // keeps the right-click menu from offering something half the selection cannot do.
    function selectionChoices() {
        let common = null
        for (const rel in board.selected) {
            const found = board.allItems.find(each => each.rel === rel)
            if (found === undefined)
                continue
            const names = board.optionNames(found)
            common = common === null ? names : common.filter(one => names.includes(one))
        }
        return common === null ? [] : common
    }

    function copySelectionPaths() {
        const lines = Object.keys(board.selected).sort()
        if (lines.length === 0) {
            board.toastRequested(qsTr("Nothing is selected"), "warn")
            return
        }
        pathClipboard.text = lines.join("\n")
        pathClipboard.selectAll()
        pathClipboard.copy()
        board.toastRequested(qsTr("%n path(s) copied", "", lines.length), "info")
    }

    // Adds every selected row to the pair's "never sync" list: a file by its path below the pair's
    // root, a folder by that path plus `/**`, so the folder and everything under it stay put. Each
    // call re-plans the preview in the background, so the rows disappear from the table on their own.
    function applyIgnoreToSelection() {
        let applied = 0
        let firstProblem = ""
        for (const rel in board.selected) {
            const found = board.allItems.find(each => each.rel === rel)
            if (found === undefined)
                continue
            const problem = FolderSync.addExclude(board.pairId, rel, found.directory)
            if (problem === "")
                ++applied
            else if (firstProblem === "")
                firstProblem = problem
        }
        if (applied === 0 && firstProblem === "")
            board.toastRequested(qsTr("Nothing is selected to ignore"), "warn")
        else if (firstProblem !== "")
            board.toastRequested(firstProblem, "warn")
    }

    // Only the choices that make sense for this row. The plan already answered which those are --
    // a side that does not hold the file has nothing to copy, and a one-way pair forbids the copy
    // that goes against it -- so the menu reads that answer instead of keeping a second copy of the
    // rule. A row read before the answer existed still offers the safe one.
    function optionNames(item) {
        const out = ["follow"]
        const offered = item.choices !== undefined ? item.choices : ["skip"]
        for (const name of offered)
            out.push(name)
        return out
    }

    function optionLabel(name) {
        switch (name) {
        case "push":
            return board.leftIsPhone ? qsTr("Copy to the right") : qsTr("Copy to the phone")
        case "pull":
            return board.leftIsPhone ? qsTr("Copy to the left") : qsTr("Copy here")
        case "delete-both":
            return qsTr("Delete both copies")
        case "skip":
            return qsTr("Leave it alone")
        default:
            return qsTr("Follow the plan")
        }
    }

    // What the action column says before the user changes anything, worded the way the plan reads:
    // "Copy to the phone" rather than "Push", with an arrow that points the way the bytes go. A pair
    // of two phones names the sides instead.
    function actionText(item) {
        switch (item.action) {
        case "push":
            return board.leftIsPhone ? qsTr("Copy to the right") : qsTr("Copy to the phone")
        case "pull":
            return board.leftIsPhone ? qsTr("Copy to the left") : qsTr("Copy here")
        case "adopt":
            // Both sides already hold the same file; the run only records the baseline and moves
            // nothing, so this reads as "same" rather than "copy".
            return qsTr("Same on both")
        case "conflict":
            return qsTr("Conflict")
        case "quarantine-local":
        case "delete-local":
            return board.leftIsPhone ? qsTr("Delete on the left") : qsTr("Delete here")
        case "trash-remote":
        case "delete-remote":
            return board.leftIsPhone ? qsTr("Delete on the right") : qsTr("Delete on the phone")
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

    // What the action cell says once the person has spoken. A row the user changed reads its own
    // choice; every other row reads the plan's answer. Keeping this in one place is what makes the
    // cell follow the decision instead of staying stuck on the plan's default.
    function effectiveText(item) {
        const choice = board.decided(item.rel)
        if (choice !== "follow")
            return board.optionLabel(choice)
        return board.actionText(item)
    }

    function effectiveIcon(item) {
        const choice = board.decided(item.rel)
        switch (choice) {
        case "push":
            return "chevron-right"
        case "pull":
            return "arrow-left"
        case "delete-both":
            return "trash-2"
        case "skip":
            return "minus"
        default:
            return board.actionIcon(item)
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
        // The full path below the pair's root: what makes two same-named files in different folders
        // tellable apart at a glance, and what an ignore rule or a compare needs to name the row.
        return item.rel
    }

    function rowHolds(item) {
        return board.menuRel === item.rel
    }

    function openChoices(item, anchor) {
        board.menuRel = item.rel
        choiceMenu.popup(anchor, 0, anchor.height)
    }

    function run() {
        // Nothing was read, or the read failed: there is no plan to run.
        if (!board.ready || board.preview.problem !== "")
            return
        const problem = FolderSync.syncChosen(board.pairId, board.choiceList())
        if (problem !== "") {
            board.toastRequested(problem, "warn")
            return
        }
        board.close()
    }

    Rectangle {
        id: panel

        anchors.fill: parent
        radius: Theme.radius.lg
        color: Theme.colors.bgRaised
        border.width: Theme.size.stroke
        border.color: Theme.colors.strokeSubtle
    }

    ColumnLayout {
        id: body

        anchors.fill: parent
        anchors.margins: board.inset
        spacing: Theme.space.md

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space.sm

            Button {
                objectName: "syncBoardBack"
                text: qsTr("Back")
                iconName: "arrow-left"
                tone: "ghost"
                onClicked: board.close()
            }

            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: board.ready ? board.preview.pairName : qsTr("Reading both folders…")
                color: Theme.colors.textPrimary
                font.pixelSize: Theme.type.label.size
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }

            Button {
                objectName: "syncBoardRun"
                text: qsTr("Run this plan")
                iconName: "play"
                tone: "primary"
                enabled: board.ready && board.preview.problem === "" && !FolderSync.running
                onClicked: board.run()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: board.gap

            GroupPill {
                objectName: "syncFilterCopies"
                label: qsTr("Copy %1").arg(board.counts.copies ?? 0)
                tone: (board.counts.copies ?? 0) > 0 ? "live" : "idle"
                group: "copy"
            }

            GroupPill {
                objectName: "syncFilterRemovals"
                label: qsTr("Delete %1").arg(board.counts.removals ?? 0)
                tone: (board.counts.removals ?? 0) > 0 ? "bad" : "idle"
                group: "remove"
            }

            GroupPill {
                objectName: "syncFilterConflicts"
                label: qsTr("Conflicts %1").arg(board.counts.conflicts ?? 0)
                tone: (board.counts.conflicts ?? 0) > 0 ? "warn" : "idle"
                group: "conflict"
            }

            GroupPill {
                objectName: "syncFilterSame"
                label: qsTr("Same %1").arg(board.counts.same ?? 0)
                tone: "idle"
                group: "same"
            }

            Item {
                Layout.fillWidth: true
            }

            Text {
                textFormat: Text.PlainText
                visible: board.filterGroup !== ""
                text: qsTr("%1 of %2 shown").arg(board.items.length).arg(board.allItems.length)
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
            }
        }

        InlineAlert {
            Layout.fillWidth: true
            visible: board.ready && board.preview.problem !== ""
            tone: "bad"
            title: qsTr("Nothing can be planned")
            detail: board.preview.problem
        }

        // A damaged record does not stop the plan, but without it every file reads as "same" only
        // because the run has no history to compare against, so the person is told why.
        InlineAlert {
            Layout.fillWidth: true
            visible: board.ready && board.preview.problem === ""
                     && (board.preview.baselineProblem ?? "") !== ""
            tone: "warn"
            title: qsTr("The last sync record could not be read")
            detail: board.preview.baselineProblem
        }

        // The two folder names over their half of the table, so a row reads "this here, that there".
        Row {
            Layout.fillWidth: true
            spacing: board.gap
            visible: board.ready && board.preview.problem === ""

            Text {
                width: board.nameWidth + board.sizeWidth + board.timeWidth + board.gap * 2
                textFormat: Text.PlainText
                text: board.sideTitle(board.preview.leftKind ?? "local",
                                      board.preview.leftSerial ?? "", board.preview.local)
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
            }

            Text {
                width: board.actionWidth
                textFormat: Text.PlainText
                text: qsTr("Action")
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
                font.weight: Font.DemiBold
                horizontalAlignment: Text.AlignHCenter
            }

            Text {
                width: board.nameWidth + board.sizeWidth + board.timeWidth + board.extWidth + board.gap * 2
                textFormat: Text.PlainText
                text: board.sideTitle(board.preview.rightKind ?? "phone",
                                      board.preview.rightSerial ?? "", board.preview.remote)
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
            }
        }

        Row {
            Layout.fillWidth: true
            spacing: board.gap
            visible: board.ready && board.preview.problem === ""

            HeadCell {
                width: board.nameWidth
                label: qsTr("Path")
            }

            HeadCell {
                width: board.sizeWidth
                label: qsTr("Bytes")
                alignRight: true
            }

            HeadCell {
                width: board.timeWidth
                label: qsTr("Modified")
            }

            Item {
                width: board.actionWidth
                height: 1
            }

            HeadCell {
                width: board.nameWidth
                label: qsTr("Path")
            }

            HeadCell {
                width: board.sizeWidth
                label: qsTr("Bytes")
                alignRight: true
            }

            HeadCell {
                width: board.timeWidth
                label: qsTr("Modified")
            }

            HeadCell {
                width: board.extWidth
                label: qsTr("Type")
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: rows

                objectName: "syncPreviewList"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.rightMargin: board.railWidth
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                visible: board.ready && board.preview.problem === ""
                clip: true
                spacing: 1
                boundsBehavior: Flickable.StopAtBounds
                model: board.ready ? board.items : []

                // Ctrl+A takes every visible row, the way the file list does. It needs the list to
                // hold focus, which a row click hands over.
                focus: board.ready
                Shortcut {
                    sequence: StandardKey.SelectAll
                    enabled: rows.activeFocus && board.ready
                    onActivated: board.selectAllRows()
                }

                delegate: Item {
                    id: line

                    required property var modelData
                    required property int index

                    readonly property bool changed: board.decided(line.modelData.rel) !== "follow"
                    readonly property bool picked: board.isSelected(line.modelData.rel)

                    width: ListView.view.width
                    height: Theme.size.listItem

                    Rectangle {
                        anchors.fill: parent
                        color: line.picked ? Theme.colors.accentSubtle : board.rowTint(line.modelData)
                    }

                    // The picked rows say so on the left edge too, where the eye already is when it
                    // runs down the list looking for what a bulk choice will touch.
                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: Theme.size.edgeLine
                        visible: line.picked
                        color: Theme.colors.accentLine
                    }

                    // Picking is a click on the row anywhere but the action cell, which has its own
                    // job. Declared first so the controls drawn over it win the click.
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: mouse => {
                            rows.forceActiveFocus()
                            if (mouse.button === Qt.RightButton) {
                                // A row outside the selection is taken first, the way a file manager
                                // does it, so the menu never acts on rows nobody is looking at.
                                if (!line.picked)
                                    board.pick(line.modelData, Qt.NoModifier)
                                rowMenu.popup()
                                return
                            }
                            board.pick(line.modelData, mouse.modifiers)
                        }
                    }

                    Row {
                        anchors.fill: parent
                        spacing: board.gap

                        Row {
                            width: board.nameWidth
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
                                text: board.nameText(line.modelData, "local")
                                color: board.rowInk(line.modelData)
                                font.pixelSize: Theme.type.caption.size
                                elide: Text.ElideMiddle
                            }
                        }

                        Text {
                            width: board.sizeWidth
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: board.sizeText(line.modelData.localSize, line.modelData.hasLocal)
                            color: Theme.colors.textSecondary
                            font.pixelSize: Theme.type.micro.size
                            horizontalAlignment: Text.AlignRight
                        }

                        Text {
                            width: board.timeWidth
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: board.timeText(line.modelData.localMtime, line.modelData.hasLocal)
                            color: Theme.colors.textSecondary
                            font.pixelSize: Theme.type.micro.size
                        }

                        // The action cell is the row's own decision: it says what will happen and
                        // opens the choices when it is clicked.
                        Rectangle {
                            id: actionCell

                            width: board.actionWidth
                            height: parent.height
                            radius: Theme.radius.md
                            color: actionTap.containsMouse || board.rowHolds(line.modelData)
                                   ? Theme.colors.stateHover : "transparent"

                            Row {
                                anchors.centerIn: parent
                                spacing: Theme.space.xxs

                                Icon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: board.effectiveIcon(line.modelData)
                                    size: Theme.type.caption.size
                                    color: board.rowInk(line.modelData)
                                }

                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Math.min(implicitWidth, actionCell.width - Theme.type.caption.size * 2
                                                               - Theme.space.xxs)
                                    textFormat: Text.PlainText
                                    text: board.effectiveText(line.modelData)
                                    color: board.rowInk(line.modelData)
                                    font.pixelSize: Theme.type.micro.size
                                    font.weight: line.changed ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                            }

                            MouseArea {
                                id: actionTap

                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: board.openChoices(line.modelData, actionCell)
                            }
                        }

                        Text {
                            width: board.nameWidth
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: board.nameText(line.modelData, "remote")
                            color: board.rowInk(line.modelData)
                            font.pixelSize: Theme.type.caption.size
                            elide: Text.ElideMiddle
                        }

                        Text {
                            width: board.sizeWidth
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: board.sizeText(line.modelData.remoteSize, line.modelData.hasRemote)
                            color: Theme.colors.textSecondary
                            font.pixelSize: Theme.type.micro.size
                            horizontalAlignment: Text.AlignRight
                        }

                        Text {
                            width: board.timeWidth
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: board.timeText(line.modelData.remoteMtime, line.modelData.hasRemote)
                            color: Theme.colors.textSecondary
                            font.pixelSize: Theme.type.micro.size
                        }

                        Row {
                            width: board.extWidth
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
                                visible: board.compares && line.modelData.hasLocal && line.modelData.hasRemote
                                toolTip: qsTr("Compare both copies")
                                Accessible.name: qsTr("Compare both copies")
                                onClicked: {
                                    const problem = FolderSync.compareFile(board.pairId, line.modelData.rel)
                                    if (problem !== "")
                                        board.toastRequested(problem, "warn")
                                }
                            }
                        }
                    }
                }
            }

            ScrollRail {
                anchors.top: rows.top
                anchors.bottom: rows.bottom
                anchors.right: parent.right
                target: rows
            }

            Text {
                anchors.centerIn: rows
                width: rows.width - Theme.space.lg
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                visible: board.ready && board.preview.problem === "" && board.items.length === 0
                text: board.filterGroup === "" ? qsTr("Both folders are the same.") : qsTr("Nothing of this kind.")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.body.size
                wrapMode: Text.WordWrap
            }
        }

        // What a bulk choice will reach, and the way to reach it. It is only there when rows are
        // picked, so the table stays a table until the person says they want to act on several.
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space.sm
            visible: board.selectedCount > 0

            Text {
                textFormat: Text.PlainText
                text: qsTr("%n file(s) selected", "", board.selectedCount)
                color: Theme.colors.textPrimary
                font.pixelSize: Theme.type.caption.size
            }

            Button {
                objectName: "syncBulkChoice"
                text: qsTr("Set them to…")
                iconName: "sliders-horizontal"
                onClicked: bulkMenu.popup()
            }

            Button {
                objectName: "syncBulkClear"
                text: qsTr("Clear selection")
                tone: "ghost"
                onClicked: board.clearSelection()
            }

            Item {
                Layout.fillWidth: true
            }
        }

        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            visible: board.ready && board.preview.truncated
            text: qsTr("Only the first rows are listed; the rest follows the plan.")
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.micro.size
            wrapMode: Text.WordWrap
        }

        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: qsTr("Click an action to decide about that file alone, or pick rows with Ctrl and Shift "
                       + "to decide about several at once. Nothing is copied or removed until Run this plan.")
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.micro.size
            wrapMode: Text.WordWrap
        }
    }

    // A count that is also a filter.
    component GroupPill: Item {
        id: pillItem

        property string label
        property string tone
        property string group

        readonly property bool active: board.filterGroup === pillItem.group

        implicitWidth: pill.implicitWidth + Theme.size.stroke * 2
        implicitHeight: pill.implicitHeight + Theme.size.stroke * 2

        StatusPill {
            id: pill

            anchors.centerIn: parent
            text: pillItem.label
            tone: pillItem.tone
        }

        Rectangle {
            anchors.fill: pill
            radius: pill.radius
            color: "transparent"
            border.width: Theme.size.stroke
            border.color: Theme.colors.accentLine
            visible: pillItem.active
        }

        MouseArea {
            anchors.fill: parent
            enabled: pillItem.tone !== "idle"
            cursorShape: pillItem.tone !== "idle" ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: board.toggleGroup(pillItem.group)
        }
    }

    component HeadCell: Text {
        property string label
        property bool alignRight: false

        textFormat: Text.PlainText
        text: label
        color: Theme.colors.textTertiary
        font.pixelSize: Theme.type.micro.size
        horizontalAlignment: alignRight ? Text.AlignRight : Text.AlignLeft
    }

    // One menu for the whole list: it opens next to the action cell of whichever row was clicked.
    Menu {
        id: choiceMenu

        objectName: "syncPreviewChoices"

        Instantiator {
            model: {
                const found = board.allItems.find(each => each.rel === board.menuRel)
                return found !== undefined ? board.optionNames(found) : []
            }
            delegate: MenuItem {
                required property string modelData

                choice: true
                chosen: board.decided(board.menuRel) === modelData
                text: board.optionLabel(modelData)
                onTriggered: board.decide(board.menuRel, modelData)
            }
            onObjectAdded: (index, object) => choiceMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => choiceMenu.removeItem(object)
        }
    }

    Menu {
        id: bulkMenu

        objectName: "syncBulkChoices"

        MenuItem {
            text: board.optionLabel("push")
            onTriggered: board.applyToSelection("push")
        }

        MenuItem {
            text: board.optionLabel("pull")
            onTriggered: board.applyToSelection("pull")
        }

        MenuItem {
            text: board.optionLabel("delete-both")
            onTriggered: board.applyToSelection("delete-both")
        }

        MenuItem {
            text: board.optionLabel("skip")
            onTriggered: board.applyToSelection("skip")
        }

        MenuSeparator {}

        MenuItem {
            text: board.optionLabel("follow")
            onTriggered: board.applyToSelection("follow")
        }

        MenuSeparator {}

        MenuItem {
            text: qsTr("Never sync the selection")
            onTriggered: board.applyIgnoreToSelection()
        }
    }

    // What the right mouse button brings up: every choice the picked rows share, then the two things
    // that are about the rows themselves rather than about a sync.
    Menu {
        id: rowMenu

        objectName: "syncRowMenu"

        Instantiator {
            model: board.selectionChoices()
            delegate: MenuItem {
                required property string modelData

                text: board.optionLabel(modelData)
                onTriggered: board.applyToSelection(modelData)
            }
            onObjectAdded: (index, object) => rowMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => rowMenu.removeItem(object)
        }

        MenuSeparator {}

        MenuItem {
            objectName: "syncRowIgnore"
            text: qsTr("Add to the ignore list")
            onTriggered: board.applyIgnoreToSelection()
        }

        MenuItem {
            text: qsTr("Copy the paths")
            onTriggered: board.copySelectionPaths()
        }

        MenuSeparator {}

        MenuItem {
            text: qsTr("Select every row")
            onTriggered: board.selectAllRows()
        }

        MenuItem {
            text: qsTr("Clear the selection")
            onTriggered: board.clearSelection()
        }

        // The run itself, with the keys it answers to, so the board does not hide the page's own
        // commands behind a trip back to the toolbar.
        MenuSeparator {}

        MenuItem {
            objectName: "syncMenuPreview"
            iconName: "doc-page"
            text: Commands.title("sync.preview")
            shortcut: Commands.shortcutText("sync.preview")
            onTriggered: Commands.trigger("sync.preview")
        }

        MenuItem {
            objectName: "syncMenuRun"
            iconName: "sync"
            text: Commands.title("sync.runPair")
            shortcut: Commands.shortcutText("sync.runPair")
            onTriggered: Commands.trigger("sync.runPair")
        }

        MenuItem {
            objectName: "syncMenuCompare"
            iconName: "refresh-cw"
            text: Commands.title("sync.compare")
            shortcut: Commands.shortcutText("sync.compare")
            onTriggered: Commands.trigger("sync.compare")
        }

        MenuItem {
            objectName: "syncMenuStop"
            iconName: "x"
            text: Commands.title("sync.stop")
            shortcut: Commands.shortcutText("sync.stop")
            onTriggered: Commands.trigger("sync.stop")
        }

        MenuSeparator {}

        MenuItem {
            objectName: "syncMenuShortcuts"
            iconName: "keyboard"
            text: qsTr("Change shortcut keys…")
            onTriggered: syncShortcuts.start(qsTr("Folder sync"), "sync")
        }
    }

    MenuShortcutsDialog {
        id: syncShortcuts

        objectName: "syncMenuShortcutsDialog"
    }

    TextEdit {
        id: pathClipboard

        visible: false
    }
}

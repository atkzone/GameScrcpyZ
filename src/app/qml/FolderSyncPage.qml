pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.Icons
import GameScrcpy.App

Item {
    id: page

    readonly property var rows: FolderSync.pairs
    readonly property var report: FolderSync.lastReport
    readonly property bool hasRows: rows.length > 0
    property var chosenIds: []
    // The runs this pair still has on disk, newest first. Loaded on demand rather than bound, because
    // reading them means opening files.
    property var history: []
    property string detailId: ""
    property string toastText: ""
    property string toastTone: "info"

    function indexOf(id) {
        for (let index = 0; index < rows.length; ++index) {
            if (rows[index].id === id)
                return index
        }
        return -1
    }

    // One field of the pair the details pane is showing, with the value a broken row would have.
    function pairField(id, key, fallback) {
        const index = page.indexOf(id)
        if (index < 0)
            return fallback
        const value = page.rows[index][key]
        return value !== undefined ? value : fallback
    }

    readonly property string detailSerial: page.pairField(page.detailId, "serial", "")
    readonly property bool detailLeftPhone: page.pairField(page.detailId, "leftKind", "local") === "phone"

    // The rules as separate lines, which is what the chips show and what a click takes back off.
    // A '#' line is a note to the reader, so it is not something to remove.

    function ignoreLines(id) {
        const text = page.pairField(id, "ignore", "")
        return text.split("\n").map(one => one.trim()).filter(one => one !== "" && !one.startsWith("#"))
    }

    function commitIgnore(text) {
        const problem = FolderSync.setPairIgnore(page.detailId, text)
        if (problem !== "")
            page.toast(problem, "warn")
    }

    function dropRule(line) {
        const problem = FolderSync.removeIgnore(page.detailId, line)
        if (problem !== "")
            page.toast(problem, "warn")
    }

    // The clock reading only speaks for the phone it was taken from, so a pair of another phone
    // shows nothing rather than a number about somebody else's device.
    function clockFor(id) {
        const reading = FolderSync.clock
        if (reading.checked === undefined || reading.serial !== page.pairField(id, "serial", ""))
            return null
        return reading
    }

    function durationText(seconds) {
        if (seconds < 60)
            return qsTr("%1 s").arg(seconds)
        const minutes = Math.round(seconds / 60)
        if (minutes < 60)
            return qsTr("%1 min").arg(minutes)
        return qsTr("%1 h").arg(Math.round(minutes / 60))
    }

    function clockText(id) {
        const reading = page.clockFor(id)
        if (reading === null)
            return qsTr("The clocks have not been compared yet")
        if (!reading.checked)
            return reading.problem
        const drift = Math.abs(reading.drift)
        if (drift === 0)
            return qsTr("The two clocks agree to the second")
        return reading.drift > 0
                ? qsTr("The phone is %1 ahead of this computer").arg(page.durationText(drift))
                : qsTr("The phone is %1 behind this computer").arg(page.durationText(drift))
    }

    function checkClock(id) {
        const problem = FolderSync.checkClock(page.pairField(id, "serial", ""))
        if (problem !== "")
            page.toast(problem, "warn")
    }

    function fixPhoneClock(id) {
        const problem = FolderSync.correctPhoneClock(page.pairField(id, "serial", ""))
        if (problem !== "")
            page.toast(problem, "warn")
        else
            page.checkClock(id)
    }

    function fixLocalClock(id) {
        const problem = FolderSync.correctLocalClock(page.pairField(id, "serial", ""))
        if (problem !== "")
            page.toast(problem, "warn")
    }

    function duplicatePair(id) {
        const copy = FolderSync.duplicatePair(id)
        if (copy === "") {
            page.toast(qsTr("That pair could not be copied"), "warn")
            return
        }
        page.detailId = copy
        FolderSync.showLastReport(copy)
        page.refreshHistory()
        page.toast(qsTr("Copied, switched off. Point it somewhere and switch it on."), "ok")
    }

    // The stored names are the ones in folder-sync.json; these are the ones a person reads. Index 0
    // of each list is the default, so an unknown value from a hand-edited file lands on it.
    readonly property var directionNames: ["two-way", "up", "down"]
    readonly property var conflictNames: ["keep-both", "local-wins", "remote-wins", "newer-wins"]
    readonly property var deleteNames: ["quarantine", "propagate", "keep"]

    function directionLabel(name) {
        switch (name) {
        case "up":
            return qsTr("Up only")
        case "down":
            return qsTr("Down only")
        default:
            return qsTr("Both ways")
        }
    }

    function conflictLabel(name) {
        switch (name) {
        case "local-wins":
            return page.detailLeftPhone ? qsTr("The left side wins") : qsTr("This computer wins")
        case "remote-wins":
            return page.detailLeftPhone ? qsTr("The right side wins") : qsTr("The phone wins")
        case "newer-wins":
            return qsTr("Newer wins")
        default:
            return qsTr("Keep both")
        }
    }

    function deleteLabel(name) {
        switch (name) {
        case "propagate":
            return qsTr("Delete it on both sides")
        case "keep":
            return qsTr("Only report the deletion")
        default:
            return qsTr("Move it to the trash")
        }
    }

    function indexIn(list, name) {
        const found = list.indexOf(name)
        return found >= 0 ? found : 0
    }

    function refreshHistory() {
        page.history = page.detailId === "" ? [] : FolderSync.reportHistory(page.detailId)
    }

    function historyLabel(name) {
        // "<pairId>-20261128-001234.json". The stamp is always the last fifteen characters, so a pair
        // named with dashes cannot shift it.
        const stamp = name.slice(-20, -5)
        return stamp.slice(0, 4) + "-" + stamp.slice(4, 6) + "-" + stamp.slice(6, 8) + " "
                + stamp.slice(9, 11) + ":" + stamp.slice(11, 13)
    }

    function historyIndex() {
        const name = page.report.name !== undefined ? page.report.name : ""
        for (let index = 0; index < page.history.length; ++index) {
            if (page.history[index].name === name)
                return index
        }
        return 0
    }

    function selectedIds() {
        return chosenIds.filter(id => page.indexOf(id) >= 0)
    }

    function choose(id, on) {
        const next = chosenIds.filter(each => each !== id)
        if (on)
            next.push(id)
        chosenIds = next
    }

    function toast(message, tone) {
        page.toastText = message
        page.toastTone = tone !== undefined ? tone : "info"
        toastBox.open()
    }

    function applyCompareTool(path) {
        const problem = FolderSync.setCompareTool(path)
        if (problem !== "")
            page.toast(problem, "warn")
        else if (path.trim() === "")
            page.toast(qsTr("Comparison is off"), "info")
        else
            page.toast(qsTr("The comparison program is set"), "ok")
    }

    function openBoard(id) {
        if (page.indexOf(id) < 0)
            return
        board.openFor(id)
    }

    function requestSelected() {
        const ids = page.selectedIds()
        if (ids.length === 0) {
            page.toast(qsTr("Tick at least one folder pair first"), "warn")
            return
        }
        const problem = FolderSync.syncSelection(ids)
        if (problem !== "")
            page.toast(problem, "warn")
    }

    function reportFor(id) {
        return page.report.pairId === id ? page.report : null
    }

    // The phone's trash is swept after a run, and it is the one part of a run that touches nothing
    // this computer can show; the report is the only place it is visible, so the page reads it back
    // from the same map rather than asking the service for a second state.
    function trashedDaysFor(id) {
        const found = page.reportFor(id)
        return found !== null && found.trashedDays !== undefined ? found.trashedDays.length : 0
    }

    function trashProblemFor(id) {
        const found = page.reportFor(id)
        return found !== null && found.trashProblem !== undefined ? found.trashProblem : ""
    }

    function outcomeTone(outcome) {
        switch (outcome) {
        case "failed":
            return Theme.colors.dangerText
        case "locked":
            return Theme.colors.warningText
        case "skipped":
        case "cancelled":
            return Theme.colors.textTertiary
        default:
            return Theme.colors.textSecondary
        }
    }

    Component.onCompleted: {
        FolderSync.reload()
        if (FolderSync.pairs.length > 0) {
            page.detailId = FolderSync.pairs[0].id
            FolderSync.showLastReport(page.detailId)
        }
        page.refreshHistory()
    }

    // The page's own keys arrive here: the shortcut table knows the chords and the scope, and the
    // work stays with the page, which is the only place that knows which pair is on screen.
    Connections {
        target: Commands

        function onUiRequested(id, target) {
            const pair = page.detailId
            if (pair === "")
                return
            if (id === "sync.preview") {
                page.openBoard(pair)
            } else if (id === "sync.runPair") {
                const problem = FolderSync.syncPair(pair)
                if (problem !== "")
                    page.toast(problem, "warn")
            } else if (id === "sync.compare") {
                const problem = FolderSync.previewPair(pair)
                if (problem !== "")
                    page.toast(problem, "warn")
            } else if (id === "sync.stop") {
                FolderSync.cancel()
            }
        }
    }

    Connections {
        target: FolderSync

        function onPairsChanged() {
            if (page.detailId === "" && FolderSync.pairs.length > 0)
                page.detailId = FolderSync.pairs[0].id
            if (page.detailId !== "" && page.indexOf(page.detailId) < 0)
                page.detailId = FolderSync.pairs.length > 0 ? FolderSync.pairs[0].id : ""
            page.refreshHistory()
        }

        function onReportChanged() {
            const id = FolderSync.lastReport.pairId !== undefined ? FolderSync.lastReport.pairId : ""
            if (id !== "")
                page.detailId = id
            page.refreshHistory()
        }

        // A comparison that could not be opened says so here rather than in a preview dialog the
        // user may already have closed.
        function onCompareProblem(problem) {
            page.toast(problem, "warn")
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space.lg
        spacing: Theme.space.md
        visible: !board.showing

        // Toolbar: the page's own actions. Everything else lives in the per-pair row.
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space.sm

            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: qsTr("Folder sync")
                color: Theme.colors.textPrimary
                font.pixelSize: Theme.type.title.size
                font.weight: Theme.type.title.weight
            }

            Button {
                objectName: "syncSelectedButton"
                text: qsTr("Sync selected")
                iconName: "refresh-cw"
                tone: "primary"
                enabled: page.selectedIds().length > 0 && !FolderSync.running && FolderSync.problem === ""
                // The batch path runs without stopping at each board: the person ticked the pairs and
                // said run, and stopping at every one of them is not what "run these" means.
                toolTip: qsTr("Run every ticked pair, one after another, without stopping at each plan")
                onClicked: page.requestSelected()
            }

            Button {
                objectName: "cancelSyncButton"
                text: qsTr("Stop")
                iconName: "x"
                tone: "danger"
                visible: FolderSync.running
                toolTip: qsTr("Stop the pair that is running")
                onClicked: FolderSync.cancel()
            }

            Button {
                objectName: "syncOptionsButton"
                iconName: "sliders-horizontal"
                toolTip: qsTr("How much history to keep, how long to wait for a busy file")
                Accessible.name: qsTr("Sync options")
                onClicked: optionsDialog.open()
            }

            Button {
                objectName: "addPairButton"
                text: qsTr("Add pair")
                iconName: "plus"
                onClicked: addDialog.start()
            }
        }

        InlineAlert {
            objectName: "syncProblem"
            Layout.fillWidth: true
            visible: FolderSync.problem !== ""
            tone: "bad"
            title: qsTr("The folder list cannot be read")
            detail: FolderSync.problem
            actionText: qsTr("Try again")
            onActionTriggered: FolderSync.reload()
        }

        InlineAlert {
            objectName: "syncRunning"
            Layout.fillWidth: true
            visible: FolderSync.running
            tone: "info"
            title: qsTr("Syncing %1").arg(FolderSync.runningName)
            detail: FolderSync.queued > 0
                    ? qsTr("%1 more waiting").arg(FolderSync.queued)
                    : qsTr("Reading both sides, then copying what changed")
            actionText: qsTr("Stop")
            onActionTriggered: FolderSync.cancel()
        }

        InlineAlert {
            objectName: "syncEmpty"
            Layout.fillWidth: true
            visible: !page.hasRows && FolderSync.problem === ""
            tone: "info"
            title: qsTr("No folder pairs yet")
            detail: qsTr("A pair is one folder here and one folder on the phone. Once it is set up, "
                         + "Sync copies what changed on either side.")
            actionText: qsTr("Add the first pair")
            onActionTriggered: addDialog.start()
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.space.md

            ContentPanel {
                Layout.preferredWidth: Theme.size.readableWidth / 3
                Layout.fillHeight: true
                visible: page.hasRows

                ListView {
                    id: pairList

                    objectName: "syncPairList"
                    anchors.fill: parent
                    anchors.margins: Theme.space.xs
                    clip: true
                    spacing: Theme.space.xxs
                    model: page.rows
                    boundsBehavior: Flickable.StopAtBounds

                    delegate: Item {
                        id: rowItem

                        required property var modelData
                        required property int index

                        readonly property bool busy: FolderSync.runningId === modelData.id
                        readonly property bool current: page.detailId === modelData.id

                        width: ListView.view.width
                        height: Theme.size.listItem + Theme.space.xs

                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.radius.md
                            color: rowItem.current ? Theme.colors.stateSelected
                                                   : (rowHover.hovered ? Theme.colors.stateHover : "transparent")
                        }

                        HoverHandler {
                            id: rowHover
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: Theme.space.sm
                            anchors.rightMargin: Theme.space.sm
                            spacing: Theme.space.sm

                            Checkbox {
                                objectName: "pairCheck"
                                checked: page.chosenIds.indexOf(rowItem.modelData.id) >= 0
                                onToggled: {
                                    page.choose(rowItem.modelData.id, checked)
                                    checked = Qt.binding(() => page.chosenIds.indexOf(rowItem.modelData.id) >= 0)
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0

                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: rowItem.modelData.name
                                    color: Theme.colors.textPrimary
                                    font.pixelSize: Theme.type.label.size
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: rowItem.modelData.enabled
                                          ? (rowItem.modelData.leftKind === "phone"
                                             ? DeviceManager.deviceName(rowItem.modelData.leftSerial)
                                               + "  →  "
                                               + DeviceManager.deviceName(rowItem.modelData.serial)
                                             : DeviceManager.deviceName(rowItem.modelData.serial))
                                            + " · "
                                            + page.directionLabel(rowItem.modelData.direction)
                                          : qsTr("Switched off")
                                    color: Theme.colors.textTertiary
                                    font.pixelSize: Theme.type.caption.size
                                    elide: Text.ElideRight
                                }
                            }

                            Icon {
                                visible: rowItem.busy
                                name: "loader-circle"
                                size: Theme.size.iconSmall
                                color: Theme.colors.accentText
                            }
                        }

                        TapHandler {
                            onTapped: {
                                page.detailId = rowItem.modelData.id
                                FolderSync.showLastReport(rowItem.modelData.id)
                                page.refreshHistory()
                            }
                        }
                    }
                }

                ScrollRail {
                    anchors.top: pairList.top
                    anchors.bottom: pairList.bottom
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.space.xxs
                    target: pairList
                }
            }

            ContentPanel {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: page.hasRows

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.space.lg
                    spacing: Theme.space.md

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space.sm

                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: {
                                const index = page.indexOf(page.detailId)
                                return index >= 0 ? page.rows[index].name : qsTr("Details")
                            }
                            color: Theme.colors.textPrimary
                            font.pixelSize: Theme.type.subtitle.size
                            font.weight: Theme.type.subtitle.weight
                            elide: Text.ElideRight
                        }

                        Button {
                            objectName: "syncPairChange"
                            text: qsTr("Change…")
                            iconName: "pencil"
                            enabled: page.indexOf(page.detailId) >= 0 && !FolderSync.running
                            toolTip: qsTr("Change the name, either folder or the phone; the rest of "
                                          + "the pair stays as it is")
                            onClicked: addDialog.startEditing(page.detailId)
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        visible: page.indexOf(page.detailId) >= 0
                        text: {
                            if (page.indexOf(page.detailId) < 0)
                                return ""
                            const pair = page.rows[page.indexOf(page.detailId)]
                            const left = pair.leftKind === "phone"
                                         ? DeviceManager.deviceName(pair.leftSerial) + " · " + pair.leftPath
                                         : pair.leftPath
                            const right = pair.rightKind === "phone"
                                          ? DeviceManager.deviceName(pair.rightSerial) + " · " + pair.rightPath
                                          : pair.rightPath
                            return left + "  →  " + right
                        }
                        color: Theme.colors.textSecondary
                        font.pixelSize: Theme.type.caption.size
                        elide: Text.ElideMiddle
                    }

                    // A phone whose clock is off makes every fresh copy look changed, because "the
                    // same file" is decided by its time. Reading both clocks side by side is the only
                    // way to tell that apart from a real change, and either side can be corrected
                    // from the other.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space.sm
                        visible: page.indexOf(page.detailId) >= 0 && !page.detailLeftPhone

                        Text {
                            Layout.minimumWidth: 0
                            textFormat: Text.PlainText
                            text: qsTr("Phone clock")
                            color: Theme.colors.textTertiary
                            font.pixelSize: Theme.type.micro.size
                            elide: Text.ElideRight
                        }

                        Button {
                            objectName: "syncClockCompare"
                            text: qsTr("Compare")
                            iconName: "refresh-cw"
                            enabled: !FolderSync.running && page.detailSerial !== ""
                            toolTip: qsTr("Read both clocks and say how far apart they are")
                            onClicked: page.checkClock(page.detailId)
                        }

                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: page.clockText(page.detailId)
                            color: {
                                const reading = page.clockFor(page.detailId)
                                if (reading === null)
                                    return Theme.colors.textTertiary
                                if (!reading.checked || reading.matters)
                                    return Theme.colors.warningText
                                return Theme.colors.textSecondary
                            }
                            font.pixelSize: Theme.type.caption.size
                            elide: Text.ElideRight
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space.sm
                        visible: {
                            const reading = page.clockFor(page.detailId)
                            return reading !== null && reading.checked && reading.drift !== 0
                        }

                        Button {
                            objectName: "syncClockPhoneFromLocal"
                            text: qsTr("Use this computer's time")
                            enabled: !FolderSync.running
                            toolTip: qsTr("Set the phone's clock to this computer's")
                            onClicked: page.fixPhoneClock(page.detailId)
                        }

                        Button {
                            objectName: "syncClockLocalFromPhone"
                            text: qsTr("Use the phone's time")
                            enabled: !FolderSync.running
                            toolTip: qsTr("Set this computer's clock to the phone's; Windows only "
                                          + "allows that for an administrator")
                            onClicked: page.fixLocalClock(page.detailId)
                        }

                        Item {
                            Layout.fillWidth: true
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        visible: {
                            const reading = page.clockFor(page.detailId)
                            return reading !== null && reading.matters
                        }
                        text: qsTr("That is wider than the %1 s tolerance, so a file copied between "
                                   + "them would look changed on every run until one of the clocks "
                                   + "is put right.")
                                  .arg(page.clockFor(page.detailId) !== null
                                       ? page.clockFor(page.detailId).slack : 2)
                        color: Theme.colors.warningText
                        font.pixelSize: Theme.type.micro.size
                        wrapMode: Text.WordWrap
                    }

                    // How far this pair is allowed to bend. Both are stored as soon as they are
                    // picked, so a pair can be re-pointed without removing and adding it again.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space.sm
                        visible: page.indexOf(page.detailId) >= 0

                        Text {
                            Layout.minimumWidth: 0
                            textFormat: Text.PlainText
                            text: qsTr("Direction")
                            color: Theme.colors.textTertiary
                            font.pixelSize: Theme.type.micro.size
                            elide: Text.ElideRight
                        }

                        Select {
                            id: directionSelect

                            objectName: "syncPairDirection"
                            Layout.preferredWidth: Theme.size.control * 5
                            model: page.directionNames.map(name => page.directionLabel(name))
                            currentIndex: page.indexIn(page.directionNames,
                                                       page.pairField(page.detailId, "direction", "two-way"))
                            onActivated: index => {
                                FolderSync.setPairDirection(page.detailId, page.directionNames[index])
                                directionSelect.currentIndex = Qt.binding(() => page.indexIn(
                                    page.directionNames,
                                    page.pairField(page.detailId, "direction", "two-way")))
                            }
                        }

                        Text {
                            Layout.minimumWidth: 0
                            textFormat: Text.PlainText
                            text: qsTr("Both changed")
                            color: Theme.colors.textTertiary
                            font.pixelSize: Theme.type.micro.size
                            elide: Text.ElideRight
                        }

                        Select {
                            id: conflictSelect

                            objectName: "syncPairConflicts"
                            Layout.preferredWidth: Theme.size.control * 6
                            model: page.conflictNames.map(name => page.conflictLabel(name))
                            currentIndex: page.indexIn(page.conflictNames,
                                                       page.pairField(page.detailId, "conflicts", "keep-both"))
                            onActivated: index => {
                                FolderSync.setPairConflictPolicy(page.detailId, page.conflictNames[index])
                                conflictSelect.currentIndex = Qt.binding(() => page.indexIn(
                                    page.conflictNames,
                                    page.pairField(page.detailId, "conflicts", "keep-both")))
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                        }
                    }

                    // What a run does when one side removed something, and whether a copy carries the
                    // other side's clock and permissions. Both are stored with the pair, so the
                    // preview and the run read the same answer.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space.sm
                        visible: page.indexOf(page.detailId) >= 0

                        Text {
                            Layout.minimumWidth: 0
                            textFormat: Text.PlainText
                            text: qsTr("Removed there")
                            color: Theme.colors.textTertiary
                            font.pixelSize: Theme.type.micro.size
                            elide: Text.ElideRight
                        }

                        Select {
                            id: deleteSelect

                            objectName: "syncPairDeletePolicy"
                            Layout.preferredWidth: Theme.size.control * 8
                            model: page.deleteNames.map(name => page.deleteLabel(name))
                            currentIndex: page.indexIn(page.deleteNames,
                                                       page.pairField(page.detailId, "deletePolicy",
                                                                      "quarantine"))
                            onActivated: index => {
                                FolderSync.setPairDeletePolicy(page.detailId, page.deleteNames[index])
                                deleteSelect.currentIndex = Qt.binding(() => page.indexIn(
                                    page.deleteNames,
                                    page.pairField(page.detailId, "deletePolicy", "quarantine")))
                            }

                            Tooltip {
                                text: qsTr("What happens when a file is gone on one side")
                                detail: qsTr("Moving it to the trash keeps a copy in the sync "
                                             + "folder, so a mistaken deletion can still be undone.")
                                visible: deleteSelect.hovered && !deleteSelect.activeFocus
                            }
                        }

                        Checkbox {
                            id: attributesCheck

                            objectName: "syncPairPreserveAttributes"
                            Layout.minimumWidth: 0
                            text: qsTr("Keep times and permissions")
                            checked: page.pairField(page.detailId, "preserveAttributes", true)
                            onToggled: {
                                FolderSync.setPairPreserveAttributes(page.detailId, attributesCheck.checked)
                                attributesCheck.checked = Qt.binding(() => page.pairField(
                                    page.detailId, "preserveAttributes", true))
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                        }
                    }

                    // What only travels. An empty field means everything does, which is what a fresh
                    // pair stores as `**`; the field is redrawn from what was stored, so a pattern the
                    // parser dropped becomes visible instead of silently vanishing.
                    // One list, in the syntax of a .gitignore: what stays behind. The two fields it
                    // replaces could only say the same thing twice, and neither could be filled in
                    // by pointing at a folder.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space.sm
                        visible: page.indexOf(page.detailId) >= 0

                        Text {
                            Layout.minimumWidth: 0
                            textFormat: Text.PlainText
                            text: qsTr("Ignore rules")
                            color: Theme.colors.textTertiary
                            font.pixelSize: Theme.type.micro.size
                            elide: Text.ElideRight
                        }

                        Button {
                            objectName: "syncPairIgnoreLeaveOut"
                            tone: "ghost"
                            small: true
                            iconName: "minus"
                            text: qsTr("Leave out…")
                            toolTip: qsTr("Pick subfolders or files that stay where they are")
                            onClicked: filterPicker.start(page.detailId, false)
                        }

                        Button {
                            objectName: "syncPairIgnoreOnly"
                            tone: "ghost"
                            small: true
                            iconName: "check"
                            text: qsTr("Only sync…")
                            toolTip: qsTr("Pick what should travel; everything else stays")
                            onClicked: filterPicker.start(page.detailId, true)
                        }
                    }

                    // The rules as lines, because that is what a .gitignore is: one per line, '#' for a
                    // note, '!' to put something back, a trailing '/' for a folder.
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: Theme.size.control * 3
                        radius: Theme.radius.sm
                        color: Theme.colors.bgSunken
                        border.width: Theme.size.stroke
                        border.color: ignoreEdit.activeFocus ? Theme.colors.accentLine : Theme.colors.strokeSubtle

                        TextEdit {
                            id: ignoreEdit

                            objectName: "syncPairIgnore"
                            anchors.fill: parent
                            anchors.margins: Theme.space.sm
                            textFormat: TextEdit.PlainText
                            color: Theme.colors.textPrimary
                            font.pixelSize: Theme.type.mono.size
                            wrapMode: TextEdit.WrapAnywhere
                            selectByMouse: true
                            text: page.pairField(page.detailId, "ignore", "")
                            onActiveFocusChanged: {
                                if (!activeFocus && text !== page.pairField(page.detailId, "ignore", ""))
                                    page.commitIgnore(text)
                            }
                        }

                        Text {
                            anchors.left: parent.left
                            anchors.bottom: parent.bottom
                            anchors.margins: Theme.space.xs
                            visible: ignoreEdit.text === ""
                            textFormat: Text.PlainText
                            text: qsTr("Nothing is left out")
                            color: Theme.colors.textTertiary
                            font.pixelSize: Theme.type.caption.size
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: Theme.space.xxs
                        visible: page.ignoreLines(page.detailId).length > 0

                        Repeater {
                            model: page.ignoreLines(page.detailId)

                            delegate: Button {
                                required property string modelData

                                tone: "ghost"
                                small: true
                                iconName: "x"
                                text: modelData
                                toolTip: qsTr("Remove this rule")
                                onClicked: page.dropRule(modelData)
                            }
                        }
                    }

                    // Not a rule and not a chip: the quarantine, the kept versions and the run
                    // lock live in there, and none of them may travel. Saying so is what keeps the
                    // folder from looking like something the list forgot.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space.xs

                        Icon {
                            name: "shield"
                            size: Theme.size.iconSmall
                            color: Theme.colors.textTertiary
                        }

                        Text {
                            objectName: "syncBuiltinIgnoreNote"
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: qsTr("Built in: .gamescrcpy-sync and .gamescrcpy-sync.lock are never synced "
                                       + "— they hold the quarantine, the kept versions and the run lock.")
                            color: Theme.colors.textTertiary
                            font.pixelSize: Theme.type.caption.size
                            wrapMode: Text.Wrap
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space.sm
                        visible: page.reportFor(page.detailId) !== null

                        Repeater {
                            model: {
                                const found = page.reportFor(page.detailId)
                                if (found === null)
                                    return []
                                const counts = found.counts
                                return [
                                    { label: qsTr("Up"), value: counts.addedUp + counts.updatedUp },
                                    { label: qsTr("Down"), value: counts.addedDown + counts.updatedDown },
                                    { label: qsTr("Deleted"), value: counts.deletedLocal + counts.deletedRemote },
                                    { label: qsTr("Conflicts"), value: counts.conflicts },
                                    { label: qsTr("Failed"), value: counts.failed },
                                    { label: qsTr("Locked"), value: counts.locked }
                                ]
                            }

                            delegate: StatusPill {
                                required property var modelData

                                text: modelData.label + " " + modelData.value
                                tone: modelData.value === 0 ? "idle" : (modelData.label === qsTr("Failed") ? "bad" : "live")
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        visible: {
                            const found = page.reportFor(page.detailId)
                            return found !== null && found.problem !== ""
                        }
                        text: {
                            const found = page.reportFor(page.detailId)
                            return found !== null ? found.problem : ""
                        }
                        color: Theme.colors.warningText
                        font.pixelSize: Theme.type.caption.size
                        wrapMode: Text.WordWrap
                    }

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        visible: page.trashProblemFor(page.detailId) !== ""
                        text: page.trashProblemFor(page.detailId)
                        color: Theme.colors.warningText
                        font.pixelSize: Theme.type.caption.size
                        wrapMode: Text.WordWrap
                    }

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        visible: page.trashedDaysFor(page.detailId) > 0
                        text: qsTr("Also removed %1 day folders of quarantine from the phone")
                                  .arg(page.trashedDaysFor(page.detailId))
                        color: Theme.colors.textTertiary
                        font.pixelSize: Theme.type.micro.size
                        wrapMode: Text.WordWrap
                    }

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        visible: page.reportFor(page.detailId) === null
                        text: qsTr("No run yet. Sync to see what would change and what did.")
                        color: Theme.colors.textTertiary
                        font.pixelSize: Theme.type.body.size
                        wrapMode: Text.WordWrap
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space.sm
                        visible: page.history.length > 1

                        Text {
                            textFormat: Text.PlainText
                            text: qsTr("Past runs")
                            color: Theme.colors.textTertiary
                            font.pixelSize: Theme.type.caption.size
                        }

                        Select {
                            id: reportPicker

                            objectName: "syncReportPicker"
                            Layout.fillWidth: true
                            model: page.history.map(each => page.historyLabel(each.name))
                            currentIndex: page.historyIndex()
                            onActivated: index => {
                                const chosen = page.history[index]
                                if (chosen !== undefined)
                                    FolderSync.openReport(page.detailId, chosen.name)
                                reportPicker.currentIndex = Qt.binding(() => page.historyIndex())
                            }
                        }
                    }

                    ListView {
                        id: reportList

                        objectName: "syncReportList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: Theme.space.xxs
                        boundsBehavior: Flickable.StopAtBounds
                        model: {
                            const found = page.reportFor(page.detailId)
                            return found !== null ? found.items : []
                        }

                        delegate: RowLayout {
                            id: reportLine

                            required property var modelData

                            width: ListView.view.width
                            spacing: Theme.space.sm

                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: reportLine.modelData.rel
                                color: Theme.colors.textPrimary
                                font.pixelSize: Theme.type.caption.size
                                elide: Text.ElideMiddle
                            }

                            Text {
                                textFormat: Text.PlainText
                                text: reportLine.modelData.action
                                color: Theme.colors.textTertiary
                                font.pixelSize: Theme.type.micro.size
                            }

                            Text {
                                textFormat: Text.PlainText
                                text: reportLine.modelData.detail !== ""
                                      ? reportLine.modelData.outcome + " — " + reportLine.modelData.detail
                                      : reportLine.modelData.outcome
                                color: page.outcomeTone(reportLine.modelData.outcome)
                                font.pixelSize: Theme.type.micro.size
                                elide: Text.ElideRight
                                Layout.maximumWidth: reportList.width / 2
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space.sm

                        Button {
                            objectName: "syncPreviewButton"
                            text: qsTr("Preview")
                            iconName: "doc-page"
                            enabled: page.indexOf(page.detailId) >= 0 && !FolderSync.running
                            toolTip: qsTr("See what a run would do, file by file, before it does it")
                            onClicked: page.openBoard(page.detailId)
                        }

                        Button {
                            objectName: "syncPairButton"
                            text: qsTr("Sync this pair")
                            iconName: "sync"
                            enabled: page.indexOf(page.detailId) >= 0 && !FolderSync.running
                            // The plan comes first: what is about to be copied or removed is worth
                            // one screen before it happens, and it is the same screen either way.
                            toolTip: qsTr("See the plan for this pair, then run it")
                            onClicked: page.openBoard(page.detailId)
                        }

                        Switch {
                            objectName: "pairEnabledSwitch"
                            text: qsTr("Include in Sync all")
                            enabled: page.indexOf(page.detailId) >= 0
                            checked: {
                                const index = page.indexOf(page.detailId)
                                return index >= 0 ? page.rows[index].enabled : false
                            }
                            onToggled: {
                                FolderSync.setPairEnabled(page.detailId, checked)
                                checked = Qt.binding(() => {
                                    const index = page.indexOf(page.detailId)
                                    return index >= 0 ? page.rows[index].enabled : false
                                })
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                        }

                        Button {
                            objectName: "duplicatePairButton"
                            text: qsTr("Copy")
                            iconName: "copy"
                            enabled: page.indexOf(page.detailId) >= 0 && !FolderSync.running
                            toolTip: qsTr("Start a second pair from this one, with the same settings "
                                          + "and another pair of folders")
                            onClicked: page.duplicatePair(page.detailId)
                        }

                        Button {
                            objectName: "removePairButton"
                            text: qsTr("Remove")
                            iconName: "trash-2"
                            tone: "danger"
                            enabled: page.indexOf(page.detailId) >= 0 && !FolderSync.running
                            onClicked: FolderSync.removePair(page.detailId)
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: optionsDialog

        objectName: "syncOptionsDialog"
        title: qsTr("Sync options")
        acceptText: qsTr("Done")
        // Nothing to cancel: every field is stored as soon as it is entered.
        rejectText: ""

        Column {
            width: optionsDialog.availableWidth
            spacing: Theme.space.md

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("Reports kept for each pair")
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
            }

            NumberField {
                objectName: "syncKeepReports"
                width: parent.width
                numbers: NumberScale {
                    minimum: 1
                    maximum: FolderSync.tuning.mostKeepReports
                }
                value: FolderSync.tuning.keepReports
                Accessible.name: qsTr("Reports kept for each pair")
                onSubmitted: value => FolderSync.setTuning(value, FolderSync.tuning.lockRetries,
                                                           FolderSync.tuning.quarantineDays,
                                                           FolderSync.tuning.mtimeSlack,
                                                           FolderSync.tuning.versioning,
                                                           FolderSync.tuning.keepVersions)
            }

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("Older runs are deleted after the next sync, newest first out.")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
                wrapMode: Text.WordWrap
            }

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("Tries before a file open elsewhere is skipped")
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
            }

            NumberField {
                objectName: "syncLockRetries"
                width: parent.width
                numbers: NumberScale {
                    minimum: 0
                    maximum: FolderSync.tuning.mostLockRetries
                }
                value: FolderSync.tuning.lockRetries
                word: value === 0 ? qsTr("Once, no waiting") : ""
                Accessible.name: qsTr("Tries before a file open elsewhere is skipped")
                onSubmitted: value => FolderSync.setTuning(FolderSync.tuning.keepReports, value,
                                                           FolderSync.tuning.quarantineDays,
                                                           FolderSync.tuning.mtimeSlack,
                                                           FolderSync.tuning.versioning,
                                                           FolderSync.tuning.keepVersions)
            }

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("Seconds apart that still mean the same file")
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
            }

            NumberField {
                objectName: "syncMtimeSlack"
                width: parent.width
                numbers: NumberScale {
                    minimum: 0
                    maximum: FolderSync.tuning.mostMtimeSlack
                }
                value: FolderSync.tuning.mtimeSlack
                Accessible.name: qsTr("Seconds apart that still mean the same file")
                onSubmitted: value => FolderSync.setTuning(FolderSync.tuning.keepReports,
                                                           FolderSync.tuning.lockRetries,
                                                           FolderSync.tuning.quarantineDays, value,
                                                           FolderSync.tuning.versioning,
                                                           FolderSync.tuning.keepVersions)
            }

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("Two copies whose times are this close count as one file. adb keeps "
                           + "whole seconds, so two is the smallest value that does not make every "
                           + "fresh copy look changed.")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
                wrapMode: Text.WordWrap
            }

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("Days the quarantine keeps deleted files")
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
            }

            NumberField {
                objectName: "syncQuarantineDays"
                width: parent.width
                numbers: NumberScale {
                    minimum: 0
                    maximum: FolderSync.tuning.mostQuarantineDays
                }
                value: FolderSync.tuning.quarantineDays
                word: value === 0 ? qsTr("Keep until removed by hand") : ""
                Accessible.name: qsTr("Days the quarantine keeps deleted files")
                onSubmitted: value => FolderSync.setTuning(FolderSync.tuning.keepReports,
                                                           FolderSync.tuning.lockRetries, value,
                                                           FolderSync.tuning.mtimeSlack,
                                                           FolderSync.tuning.versioning,
                                                           FolderSync.tuning.keepVersions)
            }

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("Both sides are cleaned: this computer's quarantine and the phone's, "
                           + "after each run.")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
                wrapMode: Text.WordWrap
            }

            Switch {
                id: versioningSwitch

                objectName: "syncVersioningSwitch"
                text: qsTr("Keep a version of every file that is overwritten")
                checked: FolderSync.tuning.versioning
                onToggled: {
                    FolderSync.setTuning(FolderSync.tuning.keepReports,
                                         FolderSync.tuning.lockRetries,
                                         FolderSync.tuning.quarantineDays,
                                         FolderSync.tuning.mtimeSlack,
                                         versioningSwitch.checked,
                                         FolderSync.tuning.keepVersions)
                    versioningSwitch.checked = Qt.binding(() => FolderSync.tuning.versioning)
                }
            }

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("The copy a run is about to overwrite is parked under the sync folder's "
                           + "versions tree first, so a mistaken overwrite can be undone.")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
                wrapMode: Text.WordWrap
            }

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("Versions kept for each file")
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
            }

            NumberField {
                objectName: "syncKeepVersions"
                width: parent.width
                enabled: FolderSync.tuning.versioning
                numbers: NumberScale {
                    minimum: 1
                    maximum: FolderSync.tuning.mostKeepVersions
                }
                value: FolderSync.tuning.keepVersions
                Accessible.name: qsTr("Versions kept for each file")
                onSubmitted: value => FolderSync.setTuning(FolderSync.tuning.keepReports,
                                                           FolderSync.tuning.lockRetries,
                                                           FolderSync.tuning.quarantineDays,
                                                           FolderSync.tuning.mtimeSlack,
                                                           FolderSync.tuning.versioning, value)
            }

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("The oldest versions of a file are dropped after a run that parked a "
                           + "new one.")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
                wrapMode: Text.WordWrap
            }

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("Program used to compare a file")
                color: Theme.colors.textSecondary
                font.pixelSize: Theme.type.caption.size
            }

            RowLayout {
                width: parent.width
                spacing: Theme.space.sm

                TextField {
                    id: compareField

                    objectName: "syncCompareTool"
                    Layout.fillWidth: true
                    // Read-only on purpose: a path is picked, never typed. A mistyped program path is
                    // only discovered when a comparison refuses to start, long after it was saved.
                    readOnly: true
                    text: FolderSync.compareTool
                    placeholderText: qsTr("No program chosen")
                    Accessible.name: qsTr("Program used to compare a file")
                }

                Button {
                    objectName: "syncCompareBrowse"
                    text: qsTr("Change…")
                    iconName: "folder-open"
                    onClicked: compareDialog.open()
                }
            }

            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: qsTr("Beyond Compare and anything else that takes two file paths will do. "
                           + "The phone's copy is fetched for the comparison, so the two can be "
                           + "read side by side.")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.micro.size
                wrapMode: Text.WordWrap
            }
        }
    }

    FileDialog {
        id: compareDialog

        title: qsTr("Choose the comparison program")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Programs (*.exe)")]
        onAccepted: page.applyCompareTool(compareDialog.selectedFile.toString()
                                          .replace(/^file:\/\/\//, ""))
    }

    FolderSyncDialog {
        id: addDialog

        onAdded: function (message) {
            if (message === "")
                page.toast(addDialog.editing ? qsTr("Pair changed") : qsTr("Pair added"), "ok")
            else
                page.toast(message, "warn")
        }
    }

    // The board takes over the page instead of opening over it: a run is decided file by file, so
    // the list of files is what this page is while a pair is being synced.
    FolderSyncPreview {
        id: board

        anchors.fill: parent
        anchors.margins: Theme.space.lg
        z: 2
        visible: board.showing

        onToastRequested: function (message, tone) {
            page.toast(message, tone)
        }
    }

    Toast {
        id: toastBox

        text: page.toastText
        tone: page.toastTone
        iconName: page.toastTone === "ok" ? "circle-check" : "triangle-alert"
    }

    SyncFilterPicker {
        id: filterPicker
    }
}

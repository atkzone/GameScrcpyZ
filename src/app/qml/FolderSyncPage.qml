pragma ComponentBehavior: Bound

import QtQuick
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
    }

    Connections {
        target: FolderSync

        function onPairsChanged() {
            if (page.detailId === "" && FolderSync.pairs.length > 0)
                page.detailId = FolderSync.pairs[0].id
            if (page.detailId !== "" && page.indexOf(page.detailId) < 0)
                page.detailId = FolderSync.pairs.length > 0 ? FolderSync.pairs[0].id : ""
        }

        function onReportChanged() {
            const id = FolderSync.lastReport.pairId !== undefined ? FolderSync.lastReport.pairId : ""
            if (id !== "")
                page.detailId = id
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space.lg
        spacing: Theme.space.md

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
                toolTip: qsTr("Run every ticked pair, one after another")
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
                                          ? rowItem.modelData.serial + " · " + rowItem.modelData.direction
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
                            }
                        }
                    }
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
                    }

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        visible: page.indexOf(page.detailId) >= 0
                        text: {
                            if (page.indexOf(page.detailId) < 0)
                                return ""
                            const pair = page.rows[page.indexOf(page.detailId)]
                            return pair.local + "  →  " + pair.remote
                        }
                        color: Theme.colors.textSecondary
                        font.pixelSize: Theme.type.caption.size
                        elide: Text.ElideMiddle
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
                        visible: page.reportFor(page.detailId) === null
                        text: qsTr("No run yet. Sync to see what would change and what did.")
                        color: Theme.colors.textTertiary
                        font.pixelSize: Theme.type.body.size
                        wrapMode: Text.WordWrap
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
                            required property var modelData

                            width: ListView.view.width
                            spacing: Theme.space.sm

                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: modelData.rel
                                color: Theme.colors.textPrimary
                                font.pixelSize: Theme.type.caption.size
                                elide: Text.ElideMiddle
                            }

                            Text {
                                textFormat: Text.PlainText
                                text: modelData.action
                                color: Theme.colors.textTertiary
                                font.pixelSize: Theme.type.micro.size
                            }

                            Text {
                                textFormat: Text.PlainText
                                text: modelData.detail !== "" ? modelData.outcome + " — " + modelData.detail
                                                              : modelData.outcome
                                color: page.outcomeTone(modelData.outcome)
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
                            objectName: "syncPairButton"
                            text: qsTr("Sync this pair")
                            iconName: "sync"
                            enabled: page.indexOf(page.detailId) >= 0 && !FolderSync.running
                            onClicked: {
                                const problem = FolderSync.syncPair(page.detailId)
                                if (problem !== "")
                                    page.toast(problem, "warn")
                            }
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

    FolderSyncDialog {
        id: addDialog

        onAdded: function (message) {
            if (message === "")
                page.toast(qsTr("Pair added"), "ok")
            else
                page.toast(message, "warn")
        }
    }

    Toast {
        id: toastBox

        text: page.toastText
        tone: page.toastTone
        iconName: page.toastTone === "ok" ? "circle-check" : "triangle-alert"
    }
}

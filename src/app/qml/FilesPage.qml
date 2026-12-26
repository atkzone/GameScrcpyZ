pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import GameScrcpy.Theme
import GameScrcpy.Controls
import GameScrcpy.Icons
import GameScrcpy.App

Item {
    id: page

    // The file manager's keys stay in the file manager: a press that no other control claims (a
    // button, the background) falls back to the list, so Delete/F2/Backspace and the navigation
    // keys keep working even when the list itself does not hold focus.
    Keys.forwardTo: [list]

    // A column head. Clicking one orders the folder by it; the same head again turns the order
    // around. Both panes read the one order FilePanes keeps, so the caret here is never a second
    // opinion about what the list is doing.
    component SortColumn: Item {
        id: column

        property string label
        property int key
        property int slotX
        property int slotWidth
        property bool alignRight: false
        readonly property bool active: FilePanes.sortKey === column.key

        x: column.slotX
        y: 0
        width: column.slotWidth
        height: parent ? parent.height : 0

        Row {
            anchors.verticalCenter: parent.verticalCenter
            anchors.right: column.alignRight ? parent.right : undefined
            layoutDirection: Qt.LeftToRight
            spacing: Theme.space.xxs

            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: column.label
                color: column.active || head.containsMouse ? Theme.colors.textSecondary
                                                           : Theme.colors.textTertiary
                font.pixelSize: Theme.type.caption.size
            }

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: column.active
                name: "chevron-down"
                size: Theme.size.iconSmall
                // Down is the usual "this way", which for a list means the largest or newest on top.
                rotation: FilePanes.sortDescending ? 0 : 180
                color: Theme.colors.textSecondary
            }
        }

        MouseArea {
            id: head

            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: FilePanes.sortBy(column.key)
        }
    }

    required property string serial
    // The phone the page was opened for. The second split pane can instead be pointed at another
    // phone; it then browses that phone, while the tab strip and favorites -- remembered per phone
    // for the device the page was opened on -- stay out of its way.
    property string primarySerial: ""
    readonly property bool foreignPane: page.primarySerial !== "" && page.serial !== page.primarySerial
    // The phone the active tab browses; a tab of another phone outlives page.serial.
    readonly property string activeSerial: page.files.serial !== "" ? page.files.serial : page.serial
    property bool attached: false
    // The phones the split pane can be pointed at, this pane's own first so it is never lost.
    readonly property var deviceSerials: {
        const online = DeviceManager.onlineSerials
        if (page.activeSerial !== "" && online.indexOf(page.activeSerial) < 0)
            return [page.activeSerial].concat(online)
        return online
    }
    // Which pane of the split this page is, and the back end it browses with. Both are handed over
    // by the file workspace, so the same page serves one pane or two.
    required property int pane
    required property PhoneFiles files
    signal deviceRequested(string serial)
    // The second pane keeps the path bar, the tabs and the list, and drops the page chrome that
    // belongs to the view as a whole.
    property bool compact: false
    property bool transfersOpen: false
    property int lastRow: -1
    // Set when a drag left the window: the copies made for it are ready and the chip that carries
    // them out is worth showing. An Alt press only prepares them, so it leaves this false.
    property bool dragOutWanted: false
    // A row drag of its own is in flight. The chip is for the second, deliberate way out, so it stays
    // out of the way while a row already carries the files.
    property bool dragFromRow: false
    // Clicking the current folder in the path bar turns it into a field the person can type a path
    // into. Enter jumps there; Escape goes back to the breadcrumbs; clicking away from the field
    // (losing focus) jumps there too, but only when the path was actually changed.
    property bool addressEditing: false
    // The path the field opened with, so losing focus on an untouched field does not re-open it.
    property string addressInitial: ""
    // The folders the address field can offer for what is typed, and the one the arrow keys are on.
    property var addressSuggestions: []
    property int suggestionIndex: -1
    // Set while a suggestion is being pressed, so losing focus to the popup does not commit the
    // half-typed text and close the list before the click lands.
    property bool choosingSuggestion: false
    readonly property bool canChange: page.files.online && !page.files.busy
    readonly property int tabCount: page.pane === 0 ? FilePanes.count : FilePanes.countSecond
    readonly property int activeTab: page.pane === 0 ? FilePanes.activeIndex : FilePanes.activeIndexSecond
    readonly property bool tabRoom: page.pane === 0 ? FilePanes.canAdd : FilePanes.canAddSecond
    readonly property string folderName: page.files.crumbs.length > 1
                                         ? page.files.crumbs[page.files.crumbs.length - 1].name : qsTr("Phone storage")
    readonly property int nameIndent: 2 * Theme.space.md + Theme.size.icon
    readonly property int dateColumn: Theme.size.fieldWidth
    readonly property int sizeColumn: Theme.size.numberFieldWide
    readonly property int transferRow: Theme.size.listItem + Theme.space.md
    // Whether the list is narrowed to fewer rows than the folder holds. Spaces alone are not a
    // filter, so the count line and the empty state read the trimmed text.
    readonly property bool hasFilter: page.files.filter.trim() !== ""
    // The pane on the other side of the split, when there is one. Carrying files there keeps them on
    // the phone instead of sending them down and back up through this computer.
    readonly property var otherFiles: page.pane === 0 ? FilePanes.secondPane : FilePanes.firstPane
    // Why the menu should not offer to carry anything, empty when it should. The verdict comes from
    // FilePanes, which the carry itself also asks, so the entry cannot be offered for something the
    // action then refuses in silence. The reads below are only there to keep this binding following
    // both panes -- a property read inside an invokable call is not tracked -- and the test on the
    // list is not a second opinion, it only consumes it.
    readonly property string carryProblem: {
        const watched = [FilePanes.split, page.files.selectedCount, page.files.online, page.files.folder,
                         page.otherFiles !== null ? page.otherFiles.folder : "",
                         page.otherFiles !== null ? page.otherFiles.online : false,
                         page.otherFiles !== null ? page.otherFiles.serial : ""]
        return watched.length > 0 ? FilePanes.carryProblem(page.pane) : ""
    }

    signal back()

    // The buttons beside the path take the words when there is room for them and keep only their
    // icons when there is not. The width that decides is this pane's own, so a split narrows each
    // side only as far as that side actually is.
    readonly property int pathLeftWidth: 3 * Theme.size.controlSmall + 2 * Theme.space.xs
    readonly property int actionsFullWidth: Theme.size.fieldWidth
        + 5 * Theme.size.controlSmall + 5 * Theme.space.xxs
    // What the "other pane" entries say: a different phone has to travel through this computer,
    // while the same phone copies or renames directly.
    readonly property bool otherPaneForeign: page.otherFiles !== null
                                             && page.otherFiles.serial !== page.files.serial
    readonly property string carryDescription: page.otherFiles === null ? ""
        : page.otherPaneForeign
          ? qsTr("From this phone to %1").arg(page.otherFiles.phoneName !== "" ? page.otherFiles.phoneName
                                                                                : page.otherFiles.serial)
          : qsTr("Into %1, without going through this computer").arg(page.otherFiles.folder)
    readonly property bool compactActions: pathBar.width < page.pathLeftWidth
        + Theme.size.crumbMinWidth + Theme.space.md + page.actionsFullWidth
    // A drag cannot be read for its modifier keys -- the drop event Qt hands over has none -- so the
    // keys are asked of the keyboard while the drop is being decided, in FilePanes, which both panes
    // read. That way Ctrl or Shift pressed halfway through a drag still counts.
    // The row a drag is currently over and would go into, -1 when it is not over one. The list
    // highlights it, so the drop says where it will land before it lands.
    property int dropRow: -1

    // What the clipboard holds, and where: the pane that copied is the one that has it, and both
    // panes read the same two lists. Every input here is a property with a notify signal -- a value
    // taken from an invokable is not tracked, which is how a menu would stay grey after a copy.
    readonly property var pasteSource: {
        if (page.files.clipboardCount > 0)
            return page.files
        if (page.otherFiles !== null && page.otherFiles.clipboardCount > 0)
            return page.otherFiles
        return null
    }
    readonly property int pasteItems: page.pasteSource !== null ? page.pasteSource.clipboardCount : 0
    readonly property string pasteSummary: page.pasteSource !== null ? page.pasteSource.clipboardText : ""
    readonly property bool pasteAllowed: page.pasteSource !== null && page.files.online

    // Whether a drag that ends on `targetPane` moves or copies. Dragging inside one pane is tidying
    // up, so it moves; dragging to the other pane is carrying a second copy there. Ctrl asks for a
    // copy and Shift for a move, and Ctrl wins when both are held because a copy cannot lose
    // anything. FilePanes holds the one verdict, so the cursor and the drop cannot disagree.
    function dragCutFor(targetPane: int): bool {
        return !FilePanes.dragCopies(targetPane)
    }

    // Applies whatever the path field holds when the person confirms it -- Enter, or clicking away
    // from the field. An empty or unchanged path simply closes the field and stays put.
    function commitAddress() {
        const target = addressField.text.trim()
        page.addressSuggestions = []
        page.suggestionIndex = -1
        page.choosingSuggestion = false
        if (target !== "" && target !== page.files.folder)
            page.files.openFolder(target)
        page.addressEditing = false
    }

    function refreshAddressSuggestions() {
        if (!page.addressEditing)
            return
        if (addressField.text === page.addressInitial) {
            page.addressSuggestions = []
            page.suggestionIndex = -1
            return
        }
        page.addressSuggestions = page.files.addressSuggestions(addressField.text)
        if (page.suggestionIndex >= page.addressSuggestions.length)
            page.suggestionIndex = -1
    }

    function moveAddressSuggestion(step: int) {
        if (page.addressSuggestions.length === 0)
            return
        let next = page.suggestionIndex + step
        if (next < 0)
            next = page.addressSuggestions.length - 1
        else if (next >= page.addressSuggestions.length)
            next = 0
        page.suggestionIndex = next
    }

    function chooseAddressSuggestion(index: int) {
        if (index < 0 || index >= page.addressSuggestions.length)
            return
        const target = page.addressSuggestions[index]
        page.addressSuggestions = []
        page.suggestionIndex = -1
        page.choosingSuggestion = false
        page.addressEditing = false
        if (target !== page.files.folder)
            page.files.openFolder(target)
    }

    function confirmAddress() {
        if (page.suggestionIndex >= 0 && page.suggestionIndex < page.addressSuggestions.length)
            page.chooseAddressSuggestion(page.suggestionIndex)
        else
            page.commitAddress()
    }

    function askDelete() {
        if (page.files.selectedCount > 0 && page.canChange)
            deleteDialog.open()
    }

    function askRename() {
        if (page.files.selectedName !== "" && page.canChange)
            renameDialog.start(page.files.selectedName)
    }

    function askFolder() {
        if (page.canChange)
            folderDialog.start(qsTr("New folder"))
    }

    function chooseDownload() {
        if (page.files.selectedCount > 0 && page.files.online)
            downloadPicker.open()
    }

    function openRow(row: int) {
        page.lastRow = -1
        page.files.enter(row)
    }

    // Whether the copies prepared for dragging out belong to the files selected right now. The copies
    // outlive a selection change, and a drag must never hand Explorer what was asked for last time.
    // The comparison itself lives in the model, so the drag and the copy list cannot drift apart.
    function copiesOfSelection() {
        return page.files.dragMatchesSelection()
    }

    // Whether a drag that starts right now could hand Explorer the files. The copies are made before
    // the drag starts: a drag without them carries only the paths on the phone, which no window
    // outside this program understands. Asking first is what makes dragging out a rule instead of a
    // race -- the answer used to depend on whether the copies happened to be ready in time.
    function dragCarries() {
        return page.files.dragPhase === 2 && page.copiesOfSelection()
    }

    function dragPreparing() {
        return page.files.dragPhase === 1 && page.copiesOfSelection()
    }

    // A drag that has nothing to carry out is started anyway, but only after the copies are asked
    // for: the row then waits for them and begins the drag when they are done, with the button still
    // down. Started before them, the drag would carry the phone's paths alone and Explorer would take
    // nothing -- which is the half of the time this replaces.
    // The one place a row's drag starts from, so the two ways in cannot disagree: the panes are told
    // what is being carried before the flag turns carrying true and the drag itself begins.
    function beginRowDrag(row) {
        FilePanes.beginCarryPaths(page.pane, page.files.selectedPaths())
        page.dragFromRow = true
        row.carrying = true
    }

    // A drag that waited for its copies begins the moment they are there, and only while the button
    // is still down: let go first and the chip stays, which is the deliberate second way out. Two
    // callers, because neither alone is enough -- the model's signal catches a button held still,
    // and a mouse move is the place where starting a drag is known to work.
    function beginWaitingDrag(row, pressed) {
        if (!row.waiting || !pressed || !page.dragCarries())
            return false
        row.waiting = false
        page.beginRowDrag(row)
        return true
    }

    function startRowDrag(row) {
        if (page.dragCarries()) {
            // Told before the drag starts, which happens the moment carrying turns true: the drop
            // reads this to know what is being carried and where from.
            page.beginRowDrag(row)
            return
        }
        if (!page.dragPreparing()) {
            const problem = page.files.prepareDrag()
            if (problem !== "") {
                dragNotice.actionText = page.files.selectedCount > 0 && page.files.online
                        ? qsTr("Download to…") : ""
                dragNotice.show(problem, "warn")
                return
            }
        }
        // The copies are on their way: the chip shows how far along they are, and the row starts the
        // drag itself the moment they are ready (if the button is still down).
        row.waiting = true
        page.dragOutWanted = true
    }

    function dragOut(row: int) {
        if (!page.files.isSelected(row))
            page.files.select(row, Qt.NoModifier)
        // The Alt press may already have made the copies; preparing them again would throw away the
        // ones the drag was about to carry.
        if (page.files.dragPhase === 0) {
            const problem = page.files.prepareDrag()
            if (problem !== "") {
                dragNotice.actionText = page.files.selectedCount > 0 && page.files.online
                        ? qsTr("Download to…") : ""
                dragNotice.show(problem, "warn")
                return
            }
        }
        page.dragOutWanted = true
    }

    // The Alt chord: copy what is selected to a temporary folder so the drag that follows can carry
    // real files out to Explorer. Nothing is said when it works -- the drag is the answer, and the
    // chip only comes up when the copies are wanted after a drag that left the window anyway.
    function armDragOut() {
        if (!page.files.online || page.files.dragPhase !== 0 || page.files.selectedCount === 0)
            return
        page.dragOutWanted = false
        page.files.prepareDrag()
    }

    function moveSelection(step: int, modifiers: int) {
        if (list.count === 0)
            return
        const row = Math.max(0, Math.min(list.count - 1, page.lastRow < 0 ? 0 : page.lastRow + step))
        page.files.select(row, modifiers)
        page.lastRow = row
        list.positionViewAtIndex(row, ListView.Contain)
    }

    function openTab(index: int) {
        if (index !== page.activeTab)
            FilePanes.activateIn(page.pane, index)
        page.followActiveTab()
    }

    // Makes the back end and the list follow the phone the active tab belongs to. The tab strip
    // can hold tabs from several phones, so switching tabs is switching phones.
    function followActiveTab() {
        const target = FilePanes.activeDeviceIn(page.pane)
        const path = FilePanes.activePathIn(page.pane)
        if (page.pane === 1 && target !== "" && page.serial !== target) {
            page.deviceRequested(target)
            return
        }
        if (target !== "" && page.files.serial !== target) {
            page.files.open(target)
            if (path !== "" && page.files.folder !== path)
                page.files.openFolder(path)
            return
        }
        if (path !== "" && page.files.folder !== path)
            page.files.openFolder(path)
    }

    // Opens `serial` in this pane: the tab it already has becomes active, or a new tab opens at
    // the folder that phone was last showing.
    function openDeviceInPane(serial: string) {
        if (serial === "")
            return
        if (page.pane === 1 && page.serial !== serial) {
            page.deviceRequested(serial)
            return
        }
        const target = FilePanes.activatePaneDevice(page.pane, serial)
        if (target === "")
            return
        if (page.files.serial !== serial)
            page.files.open(serial)
        if (target !== page.files.folder)
            page.files.openFolder(target)
    }

    function closeTabAt(index: int) {
        const wasActive = index === page.activeTab
        FilePanes.closeTabIn(page.pane, index)
        if (wasActive)
            page.followActiveTab()
    }

    function stepTab(step: int) {
        if (page.tabCount < 2)
            return
        FilePanes.nextIn(page.pane, step)
        page.followActiveTab()
    }

    function transferText(status: string, done: real, total: real, message: string): string {
        switch (status) {
        case "queued":
            return qsTr("Waiting")
        case "running":
            return total > 0 ? qsTr("%1 of %2").arg(page.files.sizeText(done)).arg(page.files.sizeText(total))
                             : qsTr("Starting…")
        case "done":
            return qsTr("Done")
        case "cancelled":
            return qsTr("Cancelled")
        default:
            return message !== "" ? message : qsTr("Failed")
        }
    }

    // Connects this pane to `target`: when it is the page's own phone, the tab strip and favorites
    // follow it too; a pane pointed at another phone opens a tab for that phone in its own strip.
    function attachDevice(target: string) {
        if (page.pane === 0 || page.primarySerial === "" || target === page.primarySerial) {
            FileBookmarks.openDevice(target)
            FilePanes.openDevice(target)
        }
        if (page.pane === 0) {
            page.files.open(target)
            return
        }
        const folder = FilePanes.activatePaneDevice(page.pane, target)
        page.files.open(target)
        if (folder !== "")
            page.files.openFolder(folder)
    }
    onSerialChanged: {
        if (page.attached)
            page.attachDevice(page.serial)
    }
    Component.onCompleted: {
        page.attached = true
        page.attachDevice(page.serial)
    }
    Component.onDestruction: page.files.close()

    Connections {
        target: page.files

        function onNotice(text: string, tone: string) {
            // A toast is shared by everything on this page, so the action a download put on it must
            // not be left behind for the next message.
            notice.actionText = ""
            notice.pendingFolder = ""
            notice.show(text, tone)
        }

        function onFolderChanged() {
            page.lastRow = -1
            FilePanes.syncFolderIn(page.pane, page.files.folder)
        }

        function onSuggestionsChanged() {
            page.refreshAddressSuggestions()
        }
    }

    Connections {
        target: FilePanes

        function onNotice(text: string, tone: string) {
            // Split view builds this page twice, but one staging area or one carry talks for both:
            // only the pane that owns the keyboard shows the message.
            if (FilePanes.split && page.pane !== FilePanes.focus)
                return
            notice.actionText = ""
            notice.pendingFolder = ""
            notice.show(text, tone)
        }
    }

    Row {
        id: crumbs

        x: Theme.size.panelPaddingH - Theme.space.md
        y: Theme.size.panelPaddingV - Theme.space.sm
        spacing: Theme.space.xs

        Button {
            objectName: "filesBack"
            anchors.verticalCenter: parent.verticalCenter
            small: true
            visible: !page.compact
            tone: "ghost"
            iconName: "arrow-left"
            text: qsTr("Devices")
            onClicked: page.back()
        }

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: "chevron-right"
            size: Theme.size.iconSmall
            color: Theme.colors.textTertiary
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: page.files.phoneName
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.label.size
        }

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: "chevron-right"
            size: Theme.size.iconSmall
            color: Theme.colors.textTertiary
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: qsTr("Files")
            color: Theme.colors.textPrimary
            font.pixelSize: Theme.type.label.size
            font.weight: Font.Medium
        }
    }

    Row {
        id: header

        x: Theme.size.panelPaddingH
        anchors.top: crumbs.bottom
        anchors.topMargin: Theme.space.sm
        spacing: Theme.space.lg

        Text {
            id: title

            textFormat: Text.PlainText
            text: qsTr("Files")
            color: Theme.colors.textPrimary
            font.pixelSize: Theme.type.display.size
            font.weight: Theme.type.display.weight
        }

        Text {
            objectName: "filesSummary"
            anchors.baseline: title.baseline
            visible: page.files.online
            textFormat: Text.PlainText
            text: page.files.selectedCount > 0
                  ? qsTr("%n selected", "", page.files.selectedCount)
                    + (page.files.selectedBytes > 0 ? " · " + page.files.sizeText(page.files.selectedBytes) : "")
                  : page.hasFilter
                    ? qsTr("%1 of %2").arg(page.files.itemCount).arg(page.files.totalCount)
                    : qsTr("%n item(s)", "", page.files.itemCount)
            color: Theme.colors.textTertiary
            font.pixelSize: Theme.type.body.size
        }
    }

    Row {
        id: toolbar

        anchors.right: parent.right
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.verticalCenter: header.verticalCenter
        spacing: Theme.space.sm

        Button {
            objectName: "filesNewFolder"
            anchors.verticalCenter: parent.verticalCenter
            iconName: "plus"
            text: qsTr("New folder")
            enabled: page.canChange
            onClicked: page.askFolder()
        }

        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.size.stroke

            Button {
                objectName: "filesUpload"
                tone: "primary"
                joined: "start"
                iconName: "share"
                text: qsTr("Upload…")
                enabled: page.files.online
                onClicked: uploadPicker.open()
            }

            Button {
                id: uploadMore

                objectName: "filesUploadMenu"
                tone: "primary"
                joined: "end"
                iconName: "chevron-down"
                description: qsTr("More ways to upload")
                enabled: page.files.online
                onClicked: uploadMenu.open()

                Menu {
                    id: uploadMenu

                    objectName: "uploadMenu"
                    x: uploadMore.width - width
                    y: uploadMore.height + Theme.space.xs

                    MenuItem {
                        objectName: "uploadFiles"
                        iconName: "doc-page"
                        text: qsTr("Upload files…")
                        onTriggered: uploadPicker.open()
                    }
                    MenuItem {
                        objectName: "uploadFolder"
                        iconName: "folder-open"
                        text: qsTr("Upload a folder…")
                        onTriggered: uploadFolderPicker.open()
                    }
                }
            }
        }

        Button {
            id: moreButton

            objectName: "filesMore"
            anchors.verticalCenter: parent.verticalCenter
            small: true
            tone: "ghost"
            iconName: "ellipsis"
            toolTip: qsTr("More")
            Accessible.name: qsTr("More")
            onClicked: moreMenu.open()

            Menu {
                id: moreMenu

                objectName: "filesMoreMenu"
                x: moreButton.width - width
                y: moreButton.height + Theme.space.xs

                MenuItem {
                    objectName: "filesGoStorage"
                    iconName: "smartphone"
                    text: qsTr("Phone storage")
                    enabled: page.files.online
                    onTriggered: page.files.openFolder("/sdcard")
                }
                MenuItem {
                    objectName: "filesGoAndroidData"
                    iconName: "folder-open"
                    text: "Android/data"
                    description: qsTr("Game saves and files apps keep for themselves")
                    enabled: page.files.online
                    onTriggered: page.files.openFolder("/sdcard/Android/data")
                }
                MenuItem {
                    objectName: "filesGoAndroidObb"
                    iconName: "layers"
                    text: "Android/obb"
                    enabled: page.files.online
                    onTriggered: page.files.openFolder("/sdcard/Android/obb")
                }
                MenuItem {
                    objectName: "filesGoDownload"
                    iconName: "import"
                    text: qsTr("Download")
                    enabled: page.files.online
                    onTriggered: page.files.openFolder("/sdcard/Download")
                }
                MenuSeparator {
                }
                MenuItem {
                    objectName: "filesSyncThisFolder"
                    iconName: "sync"
                    text: qsTr("Sync this folder…")
                    description: qsTr("Keep it in step with a folder on this computer")
                    enabled: page.files.online
                    onTriggered: {
                        syncPairDialog.presetSerial = page.activeSerial
                        syncPairDialog.presetRemote = page.files.folder
                        syncPairDialog.start()
                    }
                }
                MenuSeparator {
                }
                MenuItem {
                    objectName: "filesFavoriteToggle"
                    visible: !page.foreignPane
                    height: visible ? implicitHeight : 0
                    iconName: "star"
                    text: FileBookmarks.contains(page.files.folder) ? qsTr("Remove from favorites")
                                                                    : qsTr("Add to favorites")
                    enabled: page.files.online
                    onTriggered: FileBookmarks.toggle(page.files.folder)
                }
                MenuItem {
                    objectName: "filesFavoritesOpen"
                    visible: !page.foreignPane
                    height: visible ? implicitHeight : 0
                    iconName: "folder-open"
                    text: qsTr("Favorites…")
                    description: FileBookmarks.favorites.length > 0
                                 ? qsTr("%n saved folder(s)", "", FileBookmarks.favorites.length)
                                 : qsTr("None yet")
                    onTriggered: favoritesDialog.open()
                }
                MenuSeparator {
                    visible: !page.foreignPane
                    height: visible ? implicitHeight : 0
                }
                MenuItem {
                    objectName: "filesFavoritesPinned"
                    visible: !page.foreignPane
                    height: visible ? implicitHeight : 0
                    choice: true
                    chosen: FileBookmarks.pinned
                    iconName: "panel-top"
                    text: qsTr("Show favorites at the top")
                    onTriggered: FileBookmarks.pinned = !FileBookmarks.pinned
                }
                MenuItem {
                    objectName: "filesRememberFolder"
                    choice: true
                    chosen: FileBookmarks.rememberLast
                    iconName: "folder-open"
                    text: qsTr("Remember last folder")
                    onTriggered: FileBookmarks.rememberLast = !FileBookmarks.rememberLast
                }
                MenuSeparator {
                }
                MenuItem {
                    objectName: "filesSplit"
                    choice: true
                    chosen: FilePanes.split
                    iconName: "windows-tile"
                    text: qsTr("Split view")
                    onTriggered: FilePanes.setSplit(!FilePanes.split)
                }
                MenuItem {
                    objectName: "filesSplitSide"
                    iconName: "panel-top"
                    text: FilePanes.orientation === "vertical" ? qsTr("Stack the panes")
                                                               : qsTr("Put the panes side by side")
                    visible: FilePanes.split
                    onTriggered: FilePanes.setOrientation(FilePanes.orientation === "vertical" ? "horizontal"
                                                                                           : "vertical")
                }
            }
        }
    }

    Item {
        id: tabBar

        objectName: "filesTabBar"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: header.bottom
        anchors.topMargin: Theme.space.sm
        anchors.leftMargin: Theme.size.panelPaddingH
        anchors.rightMargin: Theme.size.panelPaddingH
                                 + (page.compact ? Theme.size.control + Theme.space.sm : 0)
        // In the narrow pane this row is kept even without tabs: the "more" button lives on it.
        visible: page.compact || (page.files.online && page.tabCount > 0)
        height: visible ? Theme.size.toolbar : 0

        // Opens another connected phone in this pane. A phone gets a tab in the strip, so several
        // phones can be listed side by side as tabs and switched between without leaving the page.
        Button {
            id: openDeviceButton

            objectName: "filesOpenDevice"
            visible: page.deviceSerials.length > 1
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            small: true
            tone: "ghost"
            iconName: "smartphone"
            description: qsTr("Open another phone in this pane")
            toolTip: qsTr("Open another phone")
            Accessible.name: qsTr("Open another phone")
            onClicked: deviceMenu.popup(openDeviceButton, 0, openDeviceButton.height)
        }

        Menu {
            id: deviceMenu

            objectName: "filesDeviceMenu"
        }

        DeviceMenuItems {
            menu: deviceMenu
            serials: page.deviceSerials
            current: page.files.serial
            onPicked: serial => page.openDeviceInPane(serial)
        }

        ListView {
            id: tabList

            objectName: "filesTabs"
            anchors.left: openDeviceButton.visible ? openDeviceButton.right : parent.left
            anchors.leftMargin: openDeviceButton.visible ? Theme.space.xs : 0
            anchors.right: addTabButton.left
            anchors.rightMargin: Theme.space.xs
            anchors.verticalCenter: parent.verticalCenter
            height: Theme.size.control
            orientation: ListView.Horizontal
            spacing: Theme.space.xs
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: page.pane === 0 ? FilePanes.tabs : FilePanes.tabsSecond

            delegate: Item {
                id: tab

                required property var modelData
                required property int index

                readonly property bool current: index === page.activeTab
                readonly property bool near: tabMouse.containsMouse || current

                objectName: "filesTab"
                width: Math.max(120, Math.min(220, tabLabel.implicitWidth + tabIcon.width + closeTab.width
                                                        + 2 * Theme.space.md))
                height: Theme.size.control
                Accessible.role: Accessible.PageTab
                Accessible.name: tabLabel.text
                Accessible.selected: tab.current

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radius.md
                    color: tab.current ? Theme.colors.bgElevated
                                       : tabMouse.containsMouse ? Theme.colors.stateHover : "transparent"
                }

                Rectangle {
                    objectName: "filesTabUnderline"
                    visible: tab.current
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: Theme.radius.md
                    anchors.rightMargin: Theme.radius.md
                    height: Theme.size.tabIndicator
                    radius: Theme.size.tabIndicator / 2
                    color: Theme.colors.accent
                }

                Icon {
                    id: tabIcon

                    x: Theme.space.md
                    anchors.verticalCenter: parent.verticalCenter
                    name: "folder-open"
                    size: Theme.size.iconSmall
                    color: tab.current ? Theme.colors.accentText : Theme.colors.textTertiary
                }

                Text {
                    id: tabLabel

                    anchors.left: tabIcon.right
                    anchors.leftMargin: Theme.space.xs
                    anchors.right: closeTab.left
                    anchors.rightMargin: Theme.space.xxs
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: (tab.modelData.device ? tab.modelData.device + " · " : "")
                          + (tab.modelData.title !== "" ? tab.modelData.title : qsTr("Phone storage"))
                    elide: Text.ElideMiddle
                    color: tab.current ? Theme.colors.textPrimary : Theme.colors.textSecondary
                    font.pixelSize: Theme.type.label.size
                }

                MouseArea {
                    id: tabMouse

                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                    onClicked: mouse => {
                        if (mouse.button === Qt.MiddleButton)
                            page.closeTabAt(tab.index)
                        else
                            page.openTab(tab.index)
                    }
                }

                // Declared after the tab's mouse area so a click lands on the cross, not the tab.
                Item {
                    id: closeTab

                    objectName: "filesTabClose"
                    width: Theme.size.iconSmall + Theme.space.xs
                    height: width
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.space.xxs
                    anchors.verticalCenter: parent.verticalCenter
                    visible: tab.near

                    Icon {
                        anchors.centerIn: parent
                        name: "x"
                        size: Theme.size.iconSmall
                        color: Theme.colors.textTertiary
                    }

                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: page.closeTabAt(tab.index)
                    }
                }
            }
        }

        Button {
            id: addTabButton

            objectName: "filesNewTab"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            small: true
            tone: "ghost"
            iconName: "plus"
            enabled: page.tabRoom
            description: qsTr("New tab")
            toolTip: qsTr("New tab")
            Accessible.name: qsTr("New tab")
            onClicked: FilePanes.newTabIn(page.pane)
        }
    }

    // The file manager's keys are commands now, so the shortcut page can list them next to the
    // mirror window's and the dispatcher is the one place that decides which module owns a chord.
    // What arrives here is a request; the page still does the work.

    Connections {
        target: Commands

        function onUiRequested(id, target) {
            // Both panes hear the same signal. In a split only the one under the keyboard acts, and
            // with one pane the second instance stays out of the way entirely.
            const owner = FilePanes.split ? FilePanes.focus : 0
            if (page.pane !== owner)
                return
            switch (id) {
            case "files.open":
                if (page.lastRow >= 0)
                    page.openRow(page.lastRow)
                break
            case "files.rename":
                page.askRename()
                break
            case "files.delete":
                page.askDelete()
                break
            case "files.cut":
                page.files.copySelection(true)
                break
            case "files.copy":
                page.files.copySelection(false)
                break
            case "files.paste":
                // What was copied on this computer goes up, unless something was copied inside the
                // phone from this very page: then that is what the user means to put down.
                if (page.pasteAllowed) {
                    FilePanes.pasteIn(page.pane, "")
                } else if (page.files.pasteFromSystemClipboard() > 0) {
                    page.transfersOpen = true
                }
                break
            case "files.selectAll":
                page.files.selectAll()
                break
            case "files.filter":
                filterField.forceActiveFocus()
                filterField.selectAll()
                break
            case "files.up":
                page.files.up()
                break
            case "files.newFolder":
                page.askFolder()
                break
            case "files.refresh":
                page.files.refresh()
                break
            case "files.newTab":
                FilePanes.newTabIn(page.pane)
                break
            case "files.closeTab":
                page.closeTabAt(page.activeTab)
                break
            case "files.nextTab":
                page.stepTab(1)
                break
            case "files.previousTab":
                page.stepTab(-1)
                break
            }
        }
    }

    Item {
        id: pathBar

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: tabBar.bottom
        anchors.leftMargin: Theme.size.panelPaddingH - Theme.space.sm
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.topMargin: Theme.space.lg
        height: Theme.size.control
        // The address suggestions hang below the field; the bar has to sit above the list while the
        // field is open so the popup is not painted underneath the rows.
        z: page.addressEditing ? 20 : 0

        Button {
            id: backButton

            objectName: "filesBackFolder"
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            small: true
            tone: "ghost"
            iconName: "arrow-left"
            toolTip: qsTr("Back to the previous folder")
            Accessible.name: qsTr("Back to the previous folder")
            enabled: page.files.canGoBack
            onClicked: page.files.back()
        }

        Button {
            id: upButton

            objectName: "filesUp"
            anchors.left: backButton.right
            anchors.leftMargin: Theme.space.xs
            anchors.verticalCenter: parent.verticalCenter
            small: true
            tone: "ghost"
            iconName: "go-up"
            toolTip: qsTr("Up one folder")
            Accessible.name: qsTr("Up one folder")
            enabled: page.files.canGoUp
            onClicked: page.files.up()
        }

        // Typing a path works when it is known by heart; the picker is for the folders that are
        // three levels down and two names sideways.
        Button {
            id: browseButton

            objectName: "filesBrowse"
            anchors.left: upButton.right
            anchors.leftMargin: Theme.space.xs
            anchors.verticalCenter: parent.verticalCenter
            small: true
            tone: "ghost"
            iconName: "folder-search"
            toolTip: qsTr("Browse for a folder on the phone")
            Accessible.name: qsTr("Browse for a folder on the phone")
            enabled: page.files.online
            onClicked: folderPicker.start(page.activeSerial, page.files.folder)
        }

        ListView {
            id: crumbList

            objectName: "filesCrumbs"
            visible: !page.addressEditing
            anchors.left: browseButton.right
            anchors.right: actions.left
            anchors.leftMargin: Theme.space.xs
            anchors.rightMargin: Theme.space.md
            anchors.verticalCenter: parent.verticalCenter
            height: Theme.size.controlSmall
            orientation: ListView.Horizontal
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: page.files.crumbs
            onCountChanged: Qt.callLater(crumbList.positionViewAtEnd)
            onWidthChanged: Qt.callLater(crumbList.positionViewAtEnd)

            delegate: Row {
                id: crumb

                required property var modelData
                required property int index
                readonly property bool last: index === crumbList.count - 1
                readonly property string label: modelData.name !== "" ? modelData.name : qsTr("Phone storage")

                height: crumbList.height
                spacing: Theme.space.xxs

                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: crumb.index > 0
                    name: "chevron-right"
                    size: Theme.size.iconSmall
                    color: Theme.colors.textTertiary
                }

                Button {
                    objectName: "filesCrumb"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !crumb.last
                    small: true
                    tone: "ghost"
                    text: crumb.label
                    onClicked: page.files.openFolder(crumb.modelData.path)
                }

                Text {
                    id: hereLabel
                    objectName: "filesCrumbHere"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: crumb.last
                    leftPadding: Theme.space.sm
                    rightPadding: Theme.space.sm
                    textFormat: Text.PlainText
                    text: crumb.label
                    color: Theme.colors.textPrimary
                    font.pixelSize: Theme.type.caption.size
                    font.weight: Font.Medium

                    // Inside the label rather than beside it: a Row places its children itself, so a
                    // sibling filled to this one would break the row's layout.
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.IBeamCursor
                        onClicked: page.addressEditing = true
                    }
                }
            }
        }

        TextField {
            id: addressField

            objectName: "filesAddress"
            visible: page.addressEditing
            anchors.left: browseButton.right
            anchors.right: actions.left
            anchors.leftMargin: Theme.space.xs
            anchors.rightMargin: Theme.space.md
            anchors.verticalCenter: parent.verticalCenter
            height: Theme.size.controlSmall
            mono: true
            text: page.files.folder
            onVisibleChanged: {
                if (visible) {
                    page.addressInitial = page.files.folder
                    text = page.files.folder
                    page.addressSuggestions = []
                    page.suggestionIndex = -1
                    selectAll()
                    forceActiveFocus()
                } else {
                    page.addressSuggestions = []
                    page.suggestionIndex = -1
                }
            }
            onTextChanged: {
                if (visible) {
                    page.suggestionIndex = -1
                    page.refreshAddressSuggestions()
                }
            }
            onAccepted: page.confirmAddress()
            Keys.onEscapePressed: {
                // Put the opening path back before closing, otherwise losing focus would commit the
                // half-typed path and jump after all.
                text = page.addressInitial
                page.addressSuggestions = []
                page.suggestionIndex = -1
                page.choosingSuggestion = false
                page.addressEditing = false
            }
            Keys.onDownPressed: function(event) {
                if (page.addressSuggestions.length > 0) {
                    page.moveAddressSuggestion(1)
                    event.accepted = true
                }
            }
            Keys.onUpPressed: function(event) {
                if (page.addressSuggestions.length > 0) {
                    page.moveAddressSuggestion(-1)
                    event.accepted = true
                }
            }
            onActiveFocusChanged: {
                // Clicking away confirms the path, but only when it was changed and not while a
                // suggestion is being pressed.
                if (!activeFocus && visible && !page.choosingSuggestion)
                    page.commitAddress()
            }
        }

        // What the address field can complete to while a path is being typed. The list hangs under
        // the field; Up and Down move through it and Enter takes the highlighted folder.
        Rectangle {
            id: addressPopup

            objectName: "filesAddressSuggestions"
            visible: page.addressEditing && page.addressSuggestions.length > 0
            anchors.left: addressField.left
            anchors.right: addressField.right
            anchors.top: addressField.bottom
            anchors.topMargin: Theme.space.xxs
            height: suggestionList.contentHeight + 2 * Theme.space.xxs
            radius: Theme.radius.md
            color: Theme.colors.bgOverlay
            border.width: Theme.size.stroke
            border.color: Theme.colors.strokeDefault

            ListView {
                id: suggestionList

                objectName: "filesAddressSuggestionList"
                anchors.fill: parent
                anchors.margins: Theme.space.xxs
                clip: true
                interactive: false
                boundsBehavior: Flickable.StopAtBounds
                model: page.addressSuggestions

                delegate: Rectangle {
                    id: suggestionRow

                    required property string modelData
                    required property int index

                    width: ListView.view.width
                    height: Theme.size.controlSmall
                    radius: Theme.radius.sm
                    color: suggestionRow.index === page.suggestionIndex ? Theme.colors.stateSelected
                         : suggestionMouse.containsMouse ? Theme.colors.stateHover : "transparent"

                    Row {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: Theme.space.sm
                        spacing: Theme.space.xs

                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: "folder-open"
                            size: Theme.size.iconSmall
                            color: Theme.colors.accentText
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: suggestionRow.modelData
                            color: Theme.colors.textPrimary
                            font.pixelSize: Theme.type.caption.size
                            elide: Text.ElideMiddle
                            width: Math.min(implicitWidth,
                                            suggestionRow.width - Theme.size.icon - 4 * Theme.space.sm)
                        }
                    }

                    MouseArea {
                        id: suggestionMouse

                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onPressed: page.choosingSuggestion = true
                        onClicked: page.chooseAddressSuggestion(suggestionRow.index)
                    }
                }
            }
        }

        Row {
            id: actions

            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space.xxs

            // A folder of a thousand photos has no other way to find one file. The button keeps
            // the way in explicit; the field itself appears while it is in use and goes away with
            // Escape, so a pane that is not searching keeps its full width for the path.
            Button {
                objectName: "filesSearch"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "ghost"
                iconName: "search"
                toolTip: qsTr("Search this folder")
                Accessible.name: qsTr("Search this folder")
                enabled: page.files.online
                onClicked: {
                    filterField.forceActiveFocus()
                    filterField.selectAll()
                }
            }

            SearchField {
                id: filterField

                objectName: "filesFilter"
                anchors.verticalCenter: parent.verticalCenter
                width: page.compactActions
                       ? Math.max(3 * Theme.size.controlSmall,
                                  Math.min(Theme.size.fieldWidth,
                                           pathBar.width - page.pathLeftWidth
                                           - page.actionsFullWidth - Theme.size.crumbMinWidth))
                       : Theme.size.fieldWidth
                visible: page.files.filter !== "" || filterField.activeFocus
                placeholderText: qsTr("Search this folder")
                // Follows the command: the key on this hint used to be written here, and would have
                // gone on saying Ctrl+F after the command was rebound.
                shortcut: Commands.shortcutText("files.filter")
                // The binding is not a second opinion: it is what redraws the field after the pane
                // drops the filter itself, which happens when another folder is opened.
                text: page.files.filter
                onTextChanged: page.files.filter = text
                Keys.onEscapePressed: {
                    if (text !== "") {
                        page.files.filter = ""
                    } else {
                        list.forceActiveFocus()
                    }
                }
            }

            Button {
                objectName: "filesDownload"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "ghost"
                iconName: "import"
                text: page.compactActions ? "" : qsTr("Download to…")
                toolTip: qsTr("Download to…")
                Accessible.name: qsTr("Download to…")
                enabled: page.files.online && page.files.selectedCount > 0
                onClicked: page.chooseDownload()
            }

            Button {
                objectName: "filesRename"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "ghost"
                iconName: "pencil"
                text: page.compactActions ? "" : qsTr("Rename…")
                toolTip: qsTr("Rename…")
                Accessible.name: qsTr("Rename…")
                enabled: page.canChange && page.files.selectedName !== ""
                onClicked: page.askRename()
            }

            Button {
                objectName: "filesDelete"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "ghost"
                iconName: "trash-2"
                text: page.compactActions ? "" : qsTr("Delete…")
                toolTip: qsTr("Delete…")
                Accessible.name: qsTr("Delete…")
                enabled: page.canChange && page.files.selectedCount > 0
                onClicked: page.askDelete()
            }

            Button {
                objectName: "filesRefresh"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "ghost"
                iconName: "refresh-cw"
                toolTip: qsTr("Refresh")
                Accessible.name: qsTr("Refresh")
                enabled: page.files.online
                onClicked: page.files.refresh()
            }
        }
    }

    InlineAlert {
        id: alert

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: pathBar.bottom
        anchors.leftMargin: Theme.size.panelPaddingH
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.topMargin: Theme.space.sm
        visible: page.files.alert !== "" || page.files.problem !== ""
        tone: "warn"
        // The protected-folder explanation is more specific than "this folder could not be read",
        // so it wins when the two arrive together.
        title: page.files.alert !== "" ? page.files.alert : page.files.problem
        actionText: page.files.online ? qsTr("Try again") : ""
        onActionTriggered: page.files.refresh()
    }

    Item {
        id: favoritesBar

        objectName: "filesFavoritesBar"
        visible: FileBookmarks.pinned && page.files.online && !page.foreignPane
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: alert.visible ? alert.bottom : pathBar.bottom
        anchors.leftMargin: Theme.size.panelPaddingH
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.topMargin: visible ? Theme.space.sm : 0
        height: visible ? Theme.size.toolbar : 0

        ListView {
            id: favoriteChips

            objectName: "filesFavoriteChips"
            visible: FileBookmarks.favorites.length > 0
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            height: Theme.size.chip
            orientation: ListView.Horizontal
            spacing: Theme.space.xs
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: FileBookmarks.favorites

            delegate: Button {
                id: favoriteChip

                required property var modelData
                readonly property string label: FileBookmarks.title(modelData)

                anchors.verticalCenter: parent.verticalCenter
                height: Theme.size.chip
                small: true
                tone: "ghost"
                iconName: "folder-open"
                text: favoriteChip.label !== "" ? favoriteChip.label : qsTr("Phone storage")
                toolTip: favoriteChip.modelData
                onClicked: page.files.openFolder(favoriteChip.modelData)
            }
        }

        Row {
            visible: FileBookmarks.favorites.length === 0
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space.sm

            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("No favorites yet")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.caption.size
            }

            Button {
                objectName: "filesFavoriteAddHere"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "ghost"
                iconName: "star"
                text: qsTr("Add current folder")
                enabled: page.files.online
                onClicked: FileBookmarks.add(page.files.folder)
            }
        }
    }

    Item {
        id: columns

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: favoritesBar.visible ? favoritesBar.bottom
                                          : alert.visible ? alert.bottom : pathBar.bottom
        anchors.leftMargin: Theme.size.panelPaddingH
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.topMargin: Theme.space.md
        height: Theme.type.caption.lineHeight + Theme.space.sm

        SortColumn {
            objectName: "filesSortName"
            slotX: page.nameIndent
            slotWidth: page.sizeColumn
            label: qsTr("Name")
            key: 0
        }

        SortColumn {
            objectName: "filesSortModified"
            slotX: parent.width - page.sizeColumn - page.dateColumn - Theme.space.md
            slotWidth: page.dateColumn
            label: qsTr("Modified")
            key: 1
        }

        SortColumn {
            objectName: "filesSortSize"
            slotX: parent.width - page.sizeColumn - Theme.space.md
            slotWidth: page.sizeColumn
            alignRight: true
            label: qsTr("Size")
            key: 2
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: Theme.size.stroke
            color: Theme.colors.strokeSubtle
        }
    }

    ListView {
        id: list

        objectName: "filesList"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: columns.bottom
        anchors.bottom: stagingPanel.visible ? stagingPanel.top
                                          : transfersPanel.visible ? transfersPanel.top : parent.bottom
        anchors.leftMargin: Theme.size.panelPaddingH
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.topMargin: Theme.space.xs
        anchors.bottomMargin: stagingPanel.visible || transfersPanel.visible ? Theme.space.md
                                                                               : Theme.size.panelPaddingV
        clip: true
        focus: true
        boundsBehavior: Flickable.StopAtBounds
        model: page.files.entries
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Files on the phone")

        // The pane that was clicked last owns the tab shortcuts and the splitter focus ring.
        onActiveFocusChanged: {
            if (activeFocus)
                FilePanes.setFocus(page.pane)
        }

        // Only moving through the list stays here: it acts on the selection model rather than on a
        // command, and the arrows are not something the shortcut page should hand out. Everything
        // else arrives from the shortcut table, so there is one list of keys and one place that
        // decides which of the two modules owns a chord.
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Escape) {
                // Escape means "never mind": first the words that narrowed the list, then the
                // selection. In that order, because the filter is what hid the rows.
                if (page.files.filter !== "")
                    page.files.filter = ""
                else
                    page.files.clearSelection()
            } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                page.moveSelection(event.key === Qt.Key_Up ? -1 : 1, event.modifiers & Qt.ShiftModifier)
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                // The list keeps Enter itself: it is a row-level move, not a page-level command, and
                // a dialog opened from a command would lose the row that was last touched.
                if (page.lastRow >= 0 && page.files.isSelected(page.lastRow))
                    page.openRow(page.lastRow)
            } else {
                return
            }
            event.accepted = true
        }

        TapHandler {
            onTapped: {
                page.files.clearSelection()
                list.forceActiveFocus()
            }
        }

        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: {
                page.files.clearSelection()
                folderMenu.popup()
            }
        }

        delegate: Item {
            id: row

            required property int index
            required property string name
            required property string path
            required property bool directory
            required property string sizeText
            required property var modified
            required property bool selected

            objectName: "fileRow"
            width: ListView.view.width
            height: Theme.size.listItemTall
            Accessible.role: Accessible.ListItem
            Accessible.name: name
            Accessible.selected: selected

            // Rows are dragged as rows: the paths are already on this phone, so a drop on a folder
            // row or on the other pane can act at once, without the download the export path needs.
            // The copies for dragging out are only prepared when the drag ends outside the window.
            property bool carrying: false
            // A drag that starts before the copies are ready cannot hand anything to Explorer, so it
            // waits for them instead: the button stays down, the chip says what is being prepared, and
            // the drag begins the moment there is something to carry.
            property bool waiting: false
            property point anchor

            // Assigned rather than bound: Drag.active is written by the drag itself as well, and a
            // binding on it makes the two chase each other ("binding loop detected for property
            // active") the moment a drag starts.
            onCarryingChanged: Drag.active = carrying
            Drag.dragType: Drag.Automatic
            // Both, so a drop that tidies up inside one pane can show the move cursor while a drop
            // on the other pane shows the copy one.
            Drag.supportedActions: Qt.CopyAction | Qt.MoveAction
            Drag.hotSpot: row.anchor
            // Two formats, because two kinds of window read this drag. The paths are what another
            // pane of this window acts on, without a download. The other copies are what Explorer
            // takes, and they are only there once the copies made for dragging out are ready: an
            // Alt press asks for them before the drag starts, so usually they already are.
            Drag.mimeData: {
                const selected = page.files.selectedPaths()
                const data = { "application/x-gamescrcpy-paths": selected.join("\n") }
                // The copies must be of exactly this selection: one that changed after they were
                // made would hand Explorer the files the user asked for last time.
                if (page.files.dragUrls.length > 0 && page.files.dragMatchesSelection())
                    data["text/uri-list"] = page.files.dragUrls
                return data
            }
            // The copies arriving is what lets a waiting drag begin. Only while the button is still
            // down: letting go first leaves the chip in place, which is the deliberate second way out.
            Connections {
                target: page.files

                function onDragChanged() {
                    if (!row.waiting)
                        return
                    if (page.files.dragPhase === 0) {
                        // Nothing came of the copies: the notice told the user why already.
                        row.waiting = false
                        return
                    }
                    page.beginWaitingDrag(row, rowMouse.pressed)
                }
            }
            Drag.onDragFinished: dropAction => {
                const wasCarrying = row.carrying
                row.carrying = false
                page.dragFromRow = false
                FilePanes.setDragModifiers(Qt.NoModifier)
                if (!wasCarrying)
                    return
                FilePanes.endCarry()
                // Nothing wanted it, so it was let go outside this window: make the copies a drag
                // out needs, and the chip appears for that second, deliberate drag.
                if (dropAction === Qt.IgnoreAction) {
                    page.dragOut(row.index)
                } else {
                    page.dragOutWanted = false
                }
            }

            Rectangle {
                anchors.fill: parent
                radius: Theme.radius.sm
                color: page.dropRow === row.index ? Theme.colors.accentSubtle
                      : row.selected ? Theme.colors.stateSelected
                      : rowMouse.containsMouse ? Theme.colors.stateHover : "transparent"
                border.width: page.dropRow === row.index ? Theme.size.focusRing
                            : row.selected ? Theme.size.stroke : 0
                border.color: page.dropRow === row.index ? Theme.colors.accentLine : Theme.colors.strokeDefault
            }

            Icon {
                x: Theme.space.md
                anchors.verticalCenter: parent.verticalCenter
                name: row.directory ? "folder-open" : "doc-page"
                size: Theme.size.icon
                color: row.directory ? Theme.colors.accentText : Theme.colors.textSecondary
            }

            Column {
                x: page.nameIndent
                width: Math.max(0, parent.width - page.nameIndent - page.dateColumn - page.sizeColumn - 2 * Theme.space.md)
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.space.xs

                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    text: row.name
                    elide: Text.ElideMiddle
                    color: Theme.colors.textPrimary
                    font.pixelSize: Theme.type.body.size
                }

                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    // The full path is what tells two same-named files apart; it is dropped only when
                    // it would repeat the name (the entry already sits at the folder root).
                    text: row.path !== "" && row.path !== row.name ? row.path : ""
                    visible: text !== ""
                    elide: Text.ElideMiddle
                    color: Theme.colors.textTertiary
                    font.pixelSize: Theme.type.caption.size
                }
            }

            Text {
                x: parent.width - page.sizeColumn - page.dateColumn - Theme.space.md
                width: page.dateColumn
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: row.modified ? row.modified.toLocaleString(Qt.locale(), Locale.ShortFormat) : ""
                elide: Text.ElideRight
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.caption.size
            }

            Text {
                x: parent.width - page.sizeColumn - Theme.space.md
                width: page.sizeColumn
                anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignRight
                textFormat: Text.PlainText
                text: row.sizeText
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.caption.size
                font.features: ({ "tnum": 1 })
            }

            // A folder row is a place to put files, not just a label: the page-level drop area below
            // reads which row the cursor is over and drops into that folder. It is one area and not
            // one per row because Qt delivers a drag to a single area, and a stack of nested ones
            // decides that by position in the tree rather than by which row is under the cursor.
            MouseArea {
                id: rowMouse

                property point origin
                property bool dragging: false

                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                hoverEnabled: true
                preventStealing: true
                cursorShape: rowMouse.dragging && rowMouse.pressed ? Qt.DragCopyCursor : Qt.ArrowCursor
                onPressed: mouse => {
                    rowMouse.origin = Qt.point(mouse.x, mouse.y)
                    row.anchor = rowMouse.origin
                    rowMouse.dragging = false
                    list.forceActiveFocus()
                    // Alt is the drag-out chord: asking for the local copies here, the moment the
                    // button goes down, is what leaves Explorer with something to take by the time
                    // the drag actually starts.
                    if (mouse.modifiers & Qt.AltModifier)
                        page.armDragOut()
                }
                onReleased: if (!row.carrying)
                               row.waiting = false
                onCanceled: row.waiting = false
                onPositionChanged: mouse => {
                    if (!(rowMouse.pressedButtons & Qt.LeftButton))
                        return
                    // A drag that is waiting for its copies starts here too: a mouse move is the
                    // reliable place to start one, while the model's signal covers a button held still.
                    if (page.beginWaitingDrag(row, rowMouse.pressed))
                        return
                    if (rowMouse.dragging)
                        return
                    if (Math.abs(mouse.x - rowMouse.origin.x) + Math.abs(mouse.y - rowMouse.origin.y)
                            < Application.styleHints.startDragDistance)
                        return
                    rowMouse.dragging = true
                    FilePanes.setDragModifiers(mouse.modifiers)
                    page.lastRow = row.index
                    // Dragging a row that was not part of the selection drags that row alone, the
                    // way a file manager does; a drag that starts on a selected row takes the
                    // whole selection with it.
                    if (!row.selected)
                        page.files.select(row.index, Qt.NoModifier)
                    row.anchor = Qt.point(mouse.x, mouse.y)
                    page.startRowDrag(row)
                }
                onClicked: mouse => {
                    if (rowMouse.dragging)
                        return
                    page.lastRow = row.index
                    if (mouse.button === Qt.RightButton) {
                        if (!row.selected)
                            page.files.select(row.index, Qt.NoModifier)
                        fileMenu.popup()
                        return
                    }
                    page.files.select(row.index, mouse.modifiers)
                }
                onDoubleClicked: mouse => {
                    if (mouse.button === Qt.LeftButton && row.directory)
                        page.openRow(row.index)
                }
            }
        }
    }

    Text {
        anchors.centerIn: list
        width: Math.min(implicitWidth, list.width)
        visible: list.count === 0 && page.files.problem === ""
        horizontalAlignment: Text.AlignHCenter
        textFormat: Text.PlainText
        text: page.files.loading ? qsTr("Reading the folder…")
              : page.hasFilter ? qsTr("Nothing here matches “%1”.").arg(page.files.filter.trim())
                               : qsTr("This folder is empty.")
        color: Theme.colors.textSecondary
        font.pixelSize: Theme.type.body.size
        wrapMode: Text.Wrap
    }

    DropArea {
        id: fileDrop

        objectName: "filesDropArea"
        // The whole page is a drop target, not just the list: a file dragged anywhere over the file
        // manager lands in the folder it is showing.
        anchors.fill: parent
        enabled: page.files.online && !chipMouse.drag.active
        // A drag that started in this window carries the same files as paths on the phone. The mime
        // data only holds the copies made for dragging out, and pushing those back is both a wasted
        // round trip and, when the drop lands where the files came from, a rewrite of them.
        property bool fromPane: false
        // What a drop right now would do: "row" into the folder row under the cursor, "carry" into
        // the folder this pane shows, "upload" for files coming from this computer, and "" when the
        // drop has nowhere to go.
        property string mode: ""
        readonly property bool carrying: mode === "row" || mode === "carry"

        // Read again on every move, because a folder row that happens to be under the cursor is the
        // destination, and the cursor can reach it after the drag arrived over something else.
        function refresh(drag): void {
            fileDrop.fromPane = FilePanes.dragPane >= 0
            page.dropRow = -1
            if (fileDrop.fromPane) {
                // Ctrl and Shift are read on every move, not on arrival: the keys can be pressed
                // after the drag has started, and a row dropped back into its own folder is a copy
                // only while Ctrl is down.
                const copy = !page.dragCutFor(page.pane)
                const at = fileDrop.mapToItem(list.contentItem, drag.x, drag.y)
                const row = list.indexAt(at.x, at.y)
                if (row >= 0 && page.files.rowIsFolder(row)
                        && FilePanes.canDropCarryIn(page.pane, page.files.rowPath(row), copy)) {
                    page.dropRow = row
                    fileDrop.mode = "row"
                    return
                }
                fileDrop.mode = FilePanes.canDropCarryIn(page.pane, "", copy) ? "carry" : ""
                return
            }
            let local = false
            for (let i = 0; i < drag.urls.length; ++i) {
                if (drag.urls[i].toString().startsWith("file:"))
                    local = true
            }
            fileDrop.mode = local ? "upload" : ""
        }

        // An area that turns a drag away when it first arrives is not asked again, so a drag that
        // entered over a plain row could never offer a folder row further down. What this page
        // takes is settled on arrival; what the drop would do is settled on every move.
        onEntered: drag => {
            fileDrop.refresh(drag)
            if (fileDrop.mode === "" && !fileDrop.fromPane) {
                drag.accepted = false
                return
            }
            drag.accept(fileDrop.carrying && page.dragCutFor(page.pane) ? Qt.MoveAction : Qt.CopyAction)
        }
        onPositionChanged: drag => {
            fileDrop.refresh(drag)
            drag.accept(fileDrop.carrying && page.dragCutFor(page.pane) ? Qt.MoveAction : Qt.CopyAction)
        }
        onExited: {
            fileDrop.mode = ""
            fileDrop.fromPane = false
            page.dropRow = -1
        }
        onDropped: drop => {
            const mode = fileDrop.mode
            const row = page.dropRow
            fileDrop.mode = ""
            fileDrop.fromPane = false
            page.dropRow = -1
            if (mode === "row" || mode === "carry") {
                drop.accept(page.dragCutFor(page.pane) ? Qt.MoveAction : Qt.CopyAction)
                FilePanes.dropCarryIn(page.pane, page.dragCutFor(page.pane),
                                      mode === "row" ? page.files.rowPath(row) : "")
                return
            }
            if (mode === "upload") {
                drop.accept(Qt.CopyAction)
                if (page.files.upload(drop.urls) > 0)
                    page.transfersOpen = true
                return
            }
            // Dropped on the folder the files already sit in, or between the rows: accepted so the
            // drag does not turn into a download for dragging out, and otherwise does nothing.
            drop.accept(Qt.CopyAction)
        }

        Rectangle {
            anchors.fill: parent
            visible: fileDrop.mode === "upload" || fileDrop.mode === "carry"
            radius: Theme.radius.lg
            color: Theme.colors.bgFrosted
            border.width: Theme.size.focusRing
            border.color: Theme.colors.accentLine

            Column {
                anchors.centerIn: parent
                spacing: Theme.space.md

                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: "share"
                    size: Theme.size.iconHero
                    color: Theme.colors.accentText
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    textFormat: Text.PlainText
                    text: fileDrop.carrying
                          ? (page.dragCutFor(page.pane) ? qsTr("Drop to move it here")
                                                        : qsTr("Drop to copy it here"))
                          : qsTr("Drop to upload to %1").arg(page.folderName)
                    color: Theme.colors.textPrimary
                    font.pixelSize: Theme.type.subtitle.size
                    font.weight: Theme.type.subtitle.weight
                }
            }
        }
    }

    Rectangle {
        id: dragChip

        objectName: "dragChip"
        anchors.horizontalCenter: list.horizontalCenter
        anchors.bottom: list.bottom
        anchors.bottomMargin: Theme.space.md
        visible: page.dragOutWanted && page.files.dragPhase !== 0 && !page.dragFromRow
        width: chipRow.implicitWidth + Theme.space.md + Theme.space.xs
        height: Theme.size.control + Theme.space.xs
        radius: height / 2
        color: Theme.colors.bgElevated
        border.width: Theme.size.stroke
        border.color: page.files.dragPhase === 2 ? Theme.colors.accentLine : Theme.colors.strokeDefault

        Drag.active: chipMouse.drag.active
        Drag.dragType: Drag.Automatic
        Drag.supportedActions: Qt.CopyAction
        Drag.mimeData: ({ "text/uri-list": page.files.dragUrls })
        Drag.onDragFinished: dropAction => {
            if (dropAction !== Qt.IgnoreAction) {
                page.files.finishDrag()
            } else {
                // Dropped back where nothing wanted it: the copies made for dragging out are of no
                // use, and leaving them behind would fill the disk a drag at a time. This also
                // resets the drag, so cancelDrag would have nothing left to do.
                page.files.discardDragCopies()
            }
            page.dragOutWanted = false
        }
        // What a drop inside this window reads. The mime data cannot carry it: only the local copies
        // are in there, and a drop on another pane must not go through them.
        Drag.onActiveChanged: {
            if (Drag.active) {
                FilePanes.beginCarry(page.pane)
            } else {
                FilePanes.endCarry()
                FilePanes.setDragModifiers(Qt.NoModifier)
            }
        }

        MouseArea {
            id: chipMouse

            anchors.fill: parent
            enabled: page.files.dragPhase === 2
            drag.target: dragProxy
            cursorShape: Qt.OpenHandCursor
            // The drop cannot be asked which modifiers are held, so they are read here, where the
            // mouse still reports them, and kept for the drop to consult.
            onPressed: FilePanes.setDragModifiers(Qt.NoModifier)
            onPositionChanged: mouse => FilePanes.setDragModifiers(mouse.modifiers)
        }

        Row {
            id: chipRow

            x: Theme.space.md
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space.sm

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: page.files.dragPhase === 2 ? "move" : "import"
                size: Theme.size.iconSmall
                color: Theme.colors.accentText
            }

            Text {
                objectName: "dragChipText"
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: page.files.dragPhase === 2
                      ? qsTr("Drag %n file(s) from here to a folder", "", page.files.dragCount)
                      : qsTr("Getting %n file(s) ready to drag… %1%", "", page.files.dragCount)
                        .arg(Math.round(100 * page.files.dragDone / Math.max(1, page.files.dragTotal)))
                color: Theme.colors.textPrimary
                font.pixelSize: Theme.type.label.size
            }

            Button {
                objectName: "dragCancel"
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "ghost"
                iconName: "x"
                description: qsTr("Cancel")
                toolTip: qsTr("Cancel")
                onClicked: page.files.cancelDrag()
            }
        }
    }

    // A folder of a thousand files gives no sign that nine hundred of them are further down.
    ScrollRail {
        id: listRail

        anchors.top: list.top
        anchors.bottom: list.bottom
        x: list.x + list.width + Theme.space.sm
        target: list
    }

    Item {
        id: dragProxy
    }

    // The staging area: files and folders dragged here -- from any folder, and from any phone -- are
    // held until they are moved or copied together into the folder this pane shows. Drawn once, on
    // the first pane, because it is shared across folders and phones.
    Rectangle {
        id: stagingPanel

        objectName: "filesStaging"
        visible: !page.compact && page.files.online
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: transfersPanel.visible ? transfersPanel.top : parent.bottom
        anchors.leftMargin: Theme.size.panelPaddingH
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.bottomMargin: transfersPanel.visible ? Theme.space.xs : Theme.size.panelPaddingV
        height: visible ? Theme.size.control + 2 * Theme.space.xs : 0
        radius: Theme.radius.lg
        color: stagingDrop.containsDrag ? Theme.colors.accentSubtle : Theme.colors.bgOverlay
        border.width: Theme.size.stroke
        border.color: stagingDrop.containsDrag ? Theme.colors.accentLine : Theme.colors.strokeSubtle
        clip: true

        DropArea {
            id: stagingDrop

            objectName: "filesStagingDrop"
            anchors.fill: parent
            // Only a drag that started on a phone row collects into staging: uploads from this
            // computer and the drag-out chip still belong to the folder drop underneath.
            enabled: stagingPanel.visible && FilePanes.dragPane >= 0
            onEntered: drag => drag.accept(Qt.CopyAction)
            onPositionChanged: drag => drag.accept(Qt.CopyAction)
            onDropped: drop => {
                drop.accept(Qt.CopyAction)
                FilePanes.stageCarry()
            }
        }

        Row {
            id: stagingHeader

            x: Theme.space.md
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space.xs

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "layers"
                size: Theme.size.iconSmall
                color: Theme.colors.accentText
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("Staging area")
                color: Theme.colors.textPrimary
                font.pixelSize: Theme.type.label.size
                font.weight: Font.Medium
            }

            Text {
                visible: FilePanes.stagingCount === 0
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("Drag files or folders here")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.caption.size
            }
        }

        ListView {
            id: stagingList

            objectName: "filesStagingList"
            visible: FilePanes.stagingCount > 0
            anchors.left: stagingHeader.right
            anchors.leftMargin: Theme.space.md
            anchors.right: stagingActions.left
            anchors.rightMargin: Theme.space.sm
            anchors.verticalCenter: parent.verticalCenter
            height: Theme.size.chip
            orientation: ListView.Horizontal
            spacing: Theme.space.xs
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: FilePanes.staging

            delegate: Rectangle {
                id: stagedChip

                required property var modelData
                required property int index

                width: Math.min(Theme.size.fieldWidth, stagedChipRow.implicitWidth + Theme.space.md)
                height: Theme.size.chip
                radius: height / 2
                color: Theme.colors.bgElevated
                border.width: Theme.size.stroke
                border.color: Theme.colors.strokeDefault

                Row {
                    id: stagedChipRow

                    x: Theme.space.sm
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.space.xs

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: stagedChip.modelData.name
                        elide: Text.ElideMiddle
                        width: Math.min(implicitWidth, Theme.size.fieldWidth / 2)
                        color: Theme.colors.textPrimary
                        font.pixelSize: Theme.type.caption.size
                    }

                    Item {
                        width: Theme.size.iconSmall + Theme.space.xs
                        height: width
                        anchors.verticalCenter: parent.verticalCenter

                        Icon {
                            anchors.centerIn: parent
                            name: "x"
                            size: Theme.size.iconSmall
                            color: Theme.colors.textTertiary
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: FilePanes.unstage(stagedChip.index)
                        }
                    }
                }
            }
        }

        Row {
            id: stagingActions

            anchors.right: parent.right
            anchors.rightMargin: Theme.space.md
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space.xs

            Button {
                objectName: "filesStagingMove"
                small: true
                tone: "ghost"
                iconName: "scissors"
                text: qsTr("Move here")
                toolTip: qsTr("Move everything staged into this folder")
                Accessible.name: qsTr("Move here")
                enabled: FilePanes.stagingCount > 0 && page.files.online
                onClicked: FilePanes.stagingToPane(page.pane, true)
            }

            Button {
                objectName: "filesStagingCopy"
                small: true
                tone: "ghost"
                iconName: "copy"
                text: qsTr("Copy here")
                toolTip: qsTr("Copy everything staged into this folder")
                Accessible.name: qsTr("Copy here")
                enabled: FilePanes.stagingCount > 0 && page.files.online
                onClicked: FilePanes.stagingToPane(page.pane, false)
            }

            Button {
                objectName: "filesStagingClear"
                small: true
                tone: "ghost"
                iconName: "x"
                toolTip: qsTr("Clear the staging area")
                Accessible.name: qsTr("Clear the staging area")
                enabled: FilePanes.stagingCount > 0
                onClicked: FilePanes.clearStaging()
            }
        }
    }

    Rectangle {
        id: transfersPanel

        objectName: "filesTransfers"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: Theme.size.panelPaddingH
        anchors.rightMargin: Theme.size.panelPaddingH
        anchors.bottomMargin: Theme.size.panelPaddingV
        visible: page.files.transferCount > 0 && !page.compact
        height: transfersHeader.height + (page.transfersOpen ? transferList.height + Theme.space.xs : 0)
        radius: Theme.radius.lg
        color: Theme.colors.bgOverlay
        border.width: Theme.size.stroke
        border.color: Theme.colors.strokeSubtle
        clip: true

        Item {
            id: transfersHeader

            width: parent.width
            height: Theme.size.control + Theme.space.xs

            Button {
                objectName: "filesTransfersToggle"
                x: Theme.space.xs
                anchors.verticalCenter: parent.verticalCenter
                small: true
                tone: "ghost"
                iconName: page.transfersOpen ? "chevron-down" : "chevron-right"
                text: page.files.activeTransfers > 0 ? qsTr("Transfers · %n running", "", page.files.activeTransfers)
                                                     : qsTr("Transfers")
                onClicked: page.transfersOpen = !page.transfersOpen
            }

            Button {
                objectName: "filesClearTransfers"
                anchors.right: parent.right
                anchors.rightMargin: Theme.space.xs
                anchors.verticalCenter: parent.verticalCenter
                visible: page.files.transferCount > page.files.activeTransfers
                small: true
                tone: "ghost"
                text: qsTr("Clear finished")
                onClicked: page.files.clearTransfers()
            }
        }

        ListView {
            id: transferList

            objectName: "transferList"
            anchors.top: transfersHeader.bottom
            width: parent.width
            height: Math.min(count, 4) * page.transferRow
            visible: page.transfersOpen
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: page.files.transfers

            delegate: Item {
                id: transfer

                required property real jobId
                required property string direction
                required property string name
                required property real done
                required property real total
                required property string status
                required property string message
                required property real progress
                required property bool active

                objectName: "transferRow"
                width: ListView.view.width
                height: page.transferRow
                Accessible.role: Accessible.ListItem
                Accessible.name: name

                Icon {
                    id: transferIcon

                    x: Theme.space.md
                    anchors.verticalCenter: transferName.verticalCenter
                    name: transfer.direction === "push" ? "share" : "import"
                    size: Theme.size.iconSmall
                    color: transfer.status === "failed" ? Theme.colors.dangerText : Theme.colors.textSecondary
                }

                Text {
                    id: transferName

                    x: transferIcon.x + transferIcon.width + Theme.space.sm
                    y: Theme.space.sm
                    width: Math.max(0, transferState.x - x - Theme.space.md)
                    textFormat: Text.PlainText
                    text: transfer.name
                    elide: Text.ElideMiddle
                    color: Theme.colors.textPrimary
                    font.pixelSize: Theme.type.label.size
                }

                Text {
                    id: transferState

                    x: cancelTransfer.x - width - Theme.space.sm
                    anchors.verticalCenter: transferName.verticalCenter
                    width: Math.min(implicitWidth, transfer.width / 2)
                    textFormat: Text.PlainText
                    text: page.transferText(transfer.status, transfer.done, transfer.total, transfer.message)
                    elide: Text.ElideRight
                    color: transfer.status === "failed" ? Theme.colors.dangerText : Theme.colors.textTertiary
                    font.pixelSize: Theme.type.caption.size
                }

                Button {
                    id: cancelTransfer

                    objectName: "cancelTransfer"
                    x: transfer.width - width - Theme.space.xs
                    anchors.verticalCenter: transferName.verticalCenter
                    visible: transfer.active
                    small: true
                    tone: "ghost"
                    iconName: "x"
                    description: qsTr("Cancel the transfer")
                    toolTip: qsTr("Cancel")
                    onClicked: page.files.cancelTransfer(transfer.jobId)
                }

                Rectangle {
                    x: transferName.x
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: Theme.space.sm
                    width: transfer.width - x - Theme.space.md
                    height: Theme.space.xs
                    radius: height / 2
                    visible: transfer.active
                    color: Theme.colors.strokeSubtle

                    Rectangle {
                        width: parent.width * transfer.progress
                        height: parent.height
                        radius: height / 2
                        color: Theme.colors.accent
                    }
                }
            }
        }
    }

    Menu {
        id: fileMenu

        objectName: "fileMenu"

        MenuItem {
            objectName: "fileMenuOpen"
            visible: page.lastRow >= 0 && page.files.selectedCount === 1 && page.files.selectionHasFolders
            height: visible ? implicitHeight : 0
            iconName: "folder-open"
            text: qsTr("Open")
            shortcut: Commands.shortcutText("files.open")
            onTriggered: page.openRow(page.lastRow)
        }
        MenuItem {
            objectName: "fileMenuFavorite"
            visible: page.files.selectedFolder !== "" && !page.foreignPane
            height: visible ? implicitHeight : 0
            iconName: "star"
            text: FileBookmarks.contains(page.files.selectedFolder) ? qsTr("Remove from favorites")
                                                                    : qsTr("Add to favorites")
            enabled: page.files.online
            onTriggered: FileBookmarks.toggle(page.files.selectedFolder)
        }
        MenuItem {
            objectName: "fileMenuSync"
            visible: page.files.selectedFolder !== ""
            height: visible ? implicitHeight : 0
            iconName: "sync"
            text: qsTr("Sync this folder…")
            description: qsTr("Keep it in step with a folder on this computer")
            enabled: page.files.online
            onTriggered: {
                syncPairDialog.presetSerial = page.activeSerial
                syncPairDialog.presetRemote = page.files.selectedFolder
                syncPairDialog.start()
            }
        }
        MenuSeparator {
            visible: page.files.selectedFolder !== ""
            height: visible ? implicitHeight : 0
        }
        MenuItem {
            objectName: "fileMenuCut"
            iconName: "scissors"
            text: qsTr("Cut")
            shortcut: Commands.shortcutText("files.cut")
            // Nothing selected is nothing to cut: an entry that is offered and then does nothing is
            // how "copied, but paste is grey" starts.
            enabled: page.files.online && page.files.selectedCount > 0
            onTriggered: page.files.copySelection(true)
        }
        MenuItem {
            objectName: "fileMenuCopy"
            iconName: "copy"
            text: qsTr("Copy")
            shortcut: Commands.shortcutText("files.copy")
            enabled: page.files.online && page.files.selectedCount > 0
            onTriggered: page.files.copySelection(false)
        }
        // Copy and Cut sit on the row that was clicked, so Paste belongs there too: the list fills
        // the page, and someone who has just copied a file right-clicks the next row, not the gap.
        MenuItem {
            objectName: "fileMenuPaste"
            iconName: "clipboard-paste"
            text: page.pasteItems > 1 ? qsTr("Paste %1 items").arg(page.pasteItems) : qsTr("Paste")
            shortcut: Commands.shortcutText("files.paste")
            description: page.pasteSummary
            enabled: page.pasteAllowed
            onTriggered: FilePanes.pasteIn(page.pane, "")
        }
        // The clipboard goes into the folder that was clicked, which is what the row means: the
        // open folder stays where it is.
        MenuItem {
            objectName: "fileMenuPasteInto"
            visible: page.lastRow >= 0 && page.files.rowIsFolder(page.lastRow)
            height: visible ? implicitHeight : 0
            iconName: "clipboard-paste"
            text: qsTr("Paste into this folder")
            description: page.pasteSummary
            enabled: page.pasteAllowed
            onTriggered: FilePanes.pasteIn(page.pane, page.files.rowPath(page.lastRow))
        }
        MenuItem {
            objectName: "fileMenuStage"
            visible: page.files.selectedCount > 0
            height: visible ? implicitHeight : 0
            iconName: "layers"
            text: qsTr("Add to staging area")
            description: qsTr("Collect it with files from other folders, then move or copy them together")
            enabled: page.files.online
            onTriggered: FilePanes.stageSelected(page.pane)
        }
        // Straight from one phone to another, with the target chosen in a small list: the list can
        // hold several phones at once, and the destination folder is the one that phone last showed.
        MenuItem {
            objectName: "fileMenuTransferCopy"
            visible: page.files.selectedCount > 0 && page.deviceSerials.length > 1
            height: visible ? implicitHeight : 0
            iconName: "copy"
            text: qsTr("Copy to another phone…")
            description: qsTr("Send the selection straight to another connected phone")
            enabled: page.files.online && !page.files.busy
            onTriggered: transferTargetDialog.start(false)
        }
        MenuItem {
            objectName: "fileMenuTransferMove"
            visible: page.files.selectedCount > 0 && page.deviceSerials.length > 1
            height: visible ? implicitHeight : 0
            iconName: "scissors"
            text: qsTr("Move to another phone…")
            description: qsTr("Move the selection straight to another connected phone")
            enabled: page.files.online && !page.files.busy
            onTriggered: transferTargetDialog.start(true)
        }
        // Offered whenever there are two panes, refused with the reason while there is nothing to
        // carry or nowhere to put it: an entry that disappears leaves the user guessing whether the
        // second pane can be used at all.
        MenuItem {
            objectName: "fileMenuCarryCopy"
            visible: FilePanes.split
            height: visible ? implicitHeight : 0
            enabled: page.carryProblem === ""
            iconName: "folder-open"
            text: qsTr("Copy to the other pane")
            description: page.carryProblem !== ""
                         ? page.carryProblem
                         : page.carryDescription
            onTriggered: FilePanes.carryBetween(page.pane, false)
        }
        MenuItem {
            objectName: "fileMenuCarryMove"
            visible: FilePanes.split
            height: visible ? implicitHeight : 0
            enabled: page.carryProblem === ""
            iconName: "scissors"
            text: qsTr("Move to the other pane")
            description: page.carryProblem !== ""
                         ? page.carryProblem
                         : page.carryDescription
            onTriggered: FilePanes.carryBetween(page.pane, true)
        }
        // The quick paths: named folders a selection goes to in one step. Offered whenever the list
        // has paths to move; the dialog explains when nothing is selected or the list is empty.
        MenuItem {
            objectName: "fileMenuQuickMove"
            visible: page.files.selectedCount > 0
            height: visible ? implicitHeight : 0
            iconName: "scissors"
            text: qsTr("Quick move to…")
            description: qsTr("Into a folder you saved, without opening it")
            onTriggered: quickDialog.start("move")
        }
        MenuItem {
            objectName: "fileMenuQuickCopy"
            visible: page.files.selectedCount > 0
            height: visible ? implicitHeight : 0
            iconName: "copy"
            text: qsTr("Quick copy to…")
            description: qsTr("Into a folder you saved, without opening it")
            onTriggered: quickDialog.start("copy")
        }
        MenuSeparator {
        }
        MenuItem {
            objectName: "fileMenuDownload"
            iconName: "import"
            text: qsTr("Download to…")
            enabled: page.files.online
            onTriggered: page.chooseDownload()
        }
        MenuItem {
            objectName: "fileMenuRename"
            iconName: "pencil"
            text: qsTr("Rename…")
            shortcut: Commands.shortcutText("files.rename")
            enabled: page.canChange && page.files.selectedName !== ""
            onTriggered: page.askRename()
        }
        MenuSeparator {
        }
        MenuItem {
            objectName: "fileMenuDelete"
            iconName: "trash-2"
            text: qsTr("Delete…")
            shortcut: Commands.shortcutText("files.delete")
            danger: true
            enabled: page.canChange
            onTriggered: page.askDelete()
        }
        MenuSeparator {
        }
        // The menu already shows each key beside its action; this is where one gets changed without
        // walking to Settings first.
        MenuItem {
            objectName: "fileMenuShortcuts"
            iconName: "keyboard"
            text: qsTr("Change shortcut keys…")
            description: qsTr("Every key the file manager answers to")
            onTriggered: menuShortcuts.start(qsTr("File manager"), "files")
        }
    }

    Menu {
        id: folderMenu

        objectName: "folderMenu"

        MenuItem {
            objectName: "folderMenuPaste"
            iconName: "clipboard-paste"
            text: page.pasteItems > 1 ? qsTr("Paste %1 items").arg(page.pasteItems)
                                      : qsTr("Paste")
            shortcut: Commands.shortcutText("files.paste")
            description: page.pasteSummary
            enabled: page.pasteAllowed
            onTriggered: FilePanes.pasteIn(page.pane, "")
        }
        MenuSeparator {
        }
        MenuItem {
            objectName: "folderMenuNew"
            iconName: "plus"
            text: qsTr("New folder…")
            shortcut: Commands.shortcutText("files.newFolder")
            enabled: page.canChange
            onTriggered: page.askFolder()
        }
        MenuItem {
            iconName: "share"
            text: qsTr("Upload files…")
            enabled: page.files.online
            onTriggered: uploadPicker.open()
        }
        MenuItem {
            iconName: "folder-open"
            text: qsTr("Upload a folder…")
            enabled: page.files.online
            onTriggered: uploadFolderPicker.open()
        }
        MenuSeparator {
        }
        MenuItem {
            iconName: "folder-open"
            text: qsTr("Quick paths…")
            description: qsTr("Folders that quick move and quick copy can use")
            enabled: page.files.online
            onTriggered: quickDialog.start("")
        }
        MenuItem {
            objectName: "folderMenuRefresh"
            iconName: "refresh-cw"
            text: qsTr("Refresh")
            shortcut: Commands.shortcutText("files.refresh")
            enabled: page.files.online
            onTriggered: page.files.refresh()
        }
        MenuSeparator {
        }
        MenuItem {
            objectName: "folderMenuShortcuts"
            iconName: "keyboard"
            text: qsTr("Change shortcut keys…")
            description: qsTr("Every key the file manager answers to")
            onTriggered: menuShortcuts.start(qsTr("File manager"), "files")
        }
    }

    component NameDialog: Dialog {
        id: nameDialog

        property string current
        property string acceptLabel
        readonly property string problem: nameField.text.trim() === ""
                                          ? "" : page.files.nameProblem(nameField.text, nameDialog.current)
        readonly property bool ready: nameField.text.trim() !== "" && problem === "" && page.files.online

        signal chosen(string name)

        function start(name: string) {
            nameDialog.current = name
            nameField.text = name
            nameDialog.open()
            const dot = name.lastIndexOf(".")
            nameField.select(0, dot > 0 ? dot : name.length)
            nameField.forceActiveFocus()
        }

        function submit() {
            if (nameDialog.ready)
                nameDialog.chosen(nameField.text)
        }

        footer: Item {
            implicitHeight: nameButtons.implicitHeight + 2 * Theme.space.xl

            Row {
                id: nameButtons

                anchors.right: parent.right
                anchors.rightMargin: Theme.space.xxl
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.space.sm

                Button {
                    objectName: "reject"
                    text: qsTr("Cancel")
                    onClicked: nameDialog.reject()
                }

                Button {
                    objectName: "accept"
                    tone: "primary"
                    text: nameDialog.acceptLabel
                    enabled: nameDialog.ready
                    onClicked: nameDialog.submit()
                }
            }
        }

        TextField {
            id: nameField

            objectName: "nameField"
            width: nameDialog.availableWidth
            maximumLength: 255
            selectByMouse: true
            errorText: nameDialog.problem
            Accessible.name: qsTr("Name")
            onAccepted: nameDialog.submit()
        }
    }

    NameDialog {
        id: folderDialog

        objectName: "newFolderDialog"
        title: qsTr("New folder")
        acceptLabel: qsTr("Create")
        onChosen: name => {
            if (page.files.makeFolder(name))
                folderDialog.close()
        }
    }

    NameDialog {
        id: renameDialog

        objectName: "renameDialog"
        title: qsTr("Rename")
        acceptLabel: qsTr("Rename")
        onChosen: name => {
            if (page.files.rename(renameDialog.current, name))
                renameDialog.close()
        }
    }

    // Copy or move what is selected to another connected phone without leaving this list. The
    // folder there is the one that phone was last showing, printed beside the phone.
    Dialog {
        id: transferTargetDialog

        objectName: "transferTargetDialog"
        property bool cut: false
        property string chosen: ""
        readonly property var targets: {
            const current = page.files.serial
            return page.deviceSerials.filter(entry => entry !== current)
        }
        title: transferTargetDialog.cut ? qsTr("Move to another phone") : qsTr("Copy to another phone")

        function start(cutMode: bool) {
            transferTargetDialog.cut = cutMode
            transferTargetDialog.chosen = transferTargetDialog.targets.length > 0
                    ? transferTargetDialog.targets[0] : ""
            transferTargetDialog.open()
        }

        footer: Item {
            implicitHeight: transferButtons.implicitHeight + 2 * Theme.space.xl

            Row {
                id: transferButtons

                anchors.right: parent.right
                anchors.rightMargin: Theme.space.xxl
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.space.sm

                Button {
                    objectName: "transferCancel"
                    text: qsTr("Cancel")
                    onClicked: transferTargetDialog.reject()
                }

                Button {
                    objectName: "transferAccept"
                    tone: "primary"
                    text: transferTargetDialog.cut ? qsTr("Move") : qsTr("Copy")
                    enabled: transferTargetDialog.chosen !== ""
                    onClicked: {
                        if (FilePanes.transferSelectionToDevice(page.pane, transferTargetDialog.chosen,
                                                                transferTargetDialog.cut))
                            transferTargetDialog.close()
                    }
                }
            }
        }

        Column {
            width: transferTargetDialog.availableWidth
            spacing: Theme.space.xs

            Text {
                width: parent.width
                visible: transferTargetDialog.targets.length === 0
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                text: qsTr("No other phone is connected right now.")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.caption.size
            }

            Repeater {
                model: transferTargetDialog.targets

                delegate: Item {
                    id: targetRow

                    required property var modelData
                    readonly property bool current: targetRow.modelData === transferTargetDialog.chosen

                    width: parent ? parent.width : 0
                    height: Theme.size.controlSmall + Theme.space.sm

                    Button {
                        id: targetButton

                        objectName: "transferTarget"
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        small: true
                        tone: targetRow.current ? "primary" : "ghost"
                        iconName: targetRow.current ? "check" : "smartphone"
                        text: DeviceManager.deviceName(targetRow.modelData)
                        onClicked: transferTargetDialog.chosen = targetRow.modelData
                    }

                    Text {
                        anchors.left: targetButton.right
                        anchors.leftMargin: Theme.space.sm
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: FilePanes.rememberedFolderFor(targetRow.modelData)
                        elide: Text.ElideMiddle
                        color: Theme.colors.textTertiary
                        font.pixelSize: Theme.type.caption.size
                    }
                }
            }
        }
    }

    Dialog {
        id: favoritesDialog

        objectName: "favoritesDialog"
        title: qsTr("Favorites")

        footer: Item {
            implicitHeight: favoriteButtons.implicitHeight + 2 * Theme.space.xl

            Row {
                id: favoriteButtons

                anchors.right: parent.right
                anchors.rightMargin: Theme.space.xxl
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.space.sm

                Button {
                    objectName: "favoriteAdd"
                    iconName: "star"
                    text: qsTr("Add current folder")
                    enabled: page.files.online && !FileBookmarks.contains(page.files.folder)
                    onClicked: FileBookmarks.add(page.files.folder)
                }

                Button {
                    objectName: "favoriteDone"
                    tone: "primary"
                    text: qsTr("Done")
                    onClicked: favoritesDialog.close()
                }
            }
        }

        Column {
            width: favoritesDialog.availableWidth
            spacing: Theme.space.xs

            Text {
                width: parent.width
                visible: FileBookmarks.favorites.length === 0
                textFormat: Text.PlainText
                text: qsTr("Save the folders you use most, then come back to them from here or from the bar at the top.")
                color: Theme.colors.textTertiary
                font.pixelSize: Theme.type.caption.size
                wrapMode: Text.WordWrap
            }

            Repeater {
                model: FileBookmarks.favorites

                delegate: Item {
                    id: favoriteRow

                    required property var modelData
                    readonly property string label: FileBookmarks.title(modelData)

                    width: parent ? parent.width : 0
                    height: Theme.size.controlSmall + Theme.space.sm

                    Button {
                        objectName: "favoriteOpen"
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        small: true
                        tone: "ghost"
                        iconName: "folder-open"
                        text: favoriteRow.label !== "" ? favoriteRow.label : qsTr("Phone storage")
                        toolTip: favoriteRow.modelData
                        onClicked: {
                            page.files.openFolder(favoriteRow.modelData)
                            favoritesDialog.close()
                        }
                    }

                    Button {
                        objectName: "favoriteRemove"
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        small: true
                        tone: "ghost"
                        iconName: "x"
                        toolTip: qsTr("Remove from favorites")
                        Accessible.name: qsTr("Remove from favorites")
                        onClicked: FileBookmarks.remove(favoriteRow.modelData)
                    }
                }
            }
        }
    }

    Dialog {
        id: deleteDialog

        objectName: "deleteDialog"
        title: qsTr("Delete %n item(s)?", "", page.files.selectedCount)
        acceptText: qsTr("Delete")
        danger: true

        Text {
            width: deleteDialog.availableWidth
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: page.files.selectedCount === 1 && page.files.selectedName !== ""
                  ? qsTr("“%1” will be deleted from the phone. This cannot be undone.").arg(page.files.selectedName)
                  : qsTr("They will be deleted from the phone, folders with everything in them. This cannot be undone.")
            color: Theme.colors.textSecondary
            font.pixelSize: Theme.type.body.size
        }

        onAccepted: page.files.removeSelected()
    }

    // A paste or a drop that lands on a name the folder already holds. The two answers a file
    // manager offers are replace and keep both, and nothing is written until one is picked.
    Dialog {
        id: conflictDialog

        objectName: "conflictDialog"
        title: page.files.conflictCount === 1 ? qsTr("That name is already here")
                                              : qsTr("%1 items already exist here").arg(page.files.conflictCount)
        acceptText: qsTr("Replace")
        alternativeText: qsTr("Keep both")
        rejectText: qsTr("Cancel")
        danger: true

        Text {
            width: conflictDialog.availableWidth
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: qsTr("%1. Replace what is there, or keep both by naming the copies after it.")
                      .arg(page.files.conflictNames)
            color: Theme.colors.textSecondary
            font.pixelSize: Theme.type.body.size
        }

        onAccepted: page.files.answerConflict(1)
        onAlternativeChosen: page.files.answerConflict(2)
        onRejected: page.files.answerConflict(0)
    }

    Connections {
        target: page.files

        function onConflictAsked() {
            conflictDialog.open()
        }
    }

    FileDialog {
        id: uploadPicker

        title: qsTr("Upload files to the phone")
        fileMode: FileDialog.OpenFiles
        onAccepted: {
            if (page.files.upload(uploadPicker.selectedFiles) > 0)
                page.transfersOpen = true
        }
    }

    FolderDialog {
        id: uploadFolderPicker

        title: qsTr("Upload a folder to the phone")
        onAccepted: {
            if (page.files.upload([uploadFolderPicker.selectedFolder]) > 0)
                page.transfersOpen = true
        }
    }

    FolderDialog {
        id: downloadPicker

        title: qsTr("Download to")
        currentFolder: page.files.downloadsFolder
        onAccepted: {
            const folder = downloadPicker.selectedFolder
            if (page.files.downloadSelected(folder) <= 0)
                return
            page.transfersOpen = true
            // The notice that says where the files went carries the button that opens that folder,
            // so the place is one click away instead of a trip through Explorer.
            notice.actionText = qsTr("Open folder")
            notice.pendingFolder = folder.toString()
        }
    }

    // Add, remove and pick the quick paths. The keys are set on the shortcut page, which reads the
    // same entries.
    QuickTargetsDialog {
        id: quickDialog
    }

    // Walks this phone's folders, for the paths that are not worth typing.
    PhoneFolderPicker {
        id: folderPicker

        objectName: "filesFolderPicker"
        onFolderChosen: folder => page.files.openFolder(folder)
    }

    // The keys of the actions this page owns, recorded without leaving the page.
    MenuShortcutsDialog {
        id: menuShortcuts

        objectName: "fileMenuShortcutsDialog"
    }

    // Opened from the folder menu with this pane's phone and folder already filled in, so the only
    // question left is which folder on this computer to keep in step with.
    FolderSyncDialog {
        id: syncPairDialog

        onAdded: function (message) {
            if (message === "")
                notice.show(qsTr("Folder pair added"), "ok")
            else
                notice.show(message, "warn")
        }
    }

    Toast {
        id: notice

        property string pendingFolder: ""

        onActionTriggered: {
            if (pendingFolder !== "")
                Qt.openUrlExternally(pendingFolder)
            pendingFolder = ""
        }
    }

    Toast {
        id: dragNotice

        objectName: "dragNotice"
        onActionTriggered: page.chooseDownload()
    }
}

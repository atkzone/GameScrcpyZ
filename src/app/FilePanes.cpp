#include "FilePanes.h"

#include "FileBookmarks.h"
#include "PhoneFiles.h"
#include "QuickTargets.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonObject>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace gs::app {

namespace {

QString tabId(int number)
{
    return QStringLiteral("tab-%1").arg(number);
}

QString nextTabId(const FilePaneTabs& pane)
{
    int most = 0;
    for (const FileTab& tab : pane.tabs) {
        bool ok = false;
        const int number = tab.id.section(u'-', -1).toInt(&ok);
        if (ok) {
            most = std::max(most, number);
        }
    }
    return tabId(most + 1);
}

int activeOf(const FilePaneTabs& pane)
{
    return std::clamp(pane.active, 0, std::max(0, static_cast<int>(pane.tabs.size()) - 1));
}

}

double clampSplitRatio(double ratio)
{
    if (!std::isfinite(ratio)) {
        return 0.5;
    }
    return std::clamp(ratio, kLeastSplit, kMostSplit);
}

QString cleanSplitOrientation(const QString& orientation)
{
    return orientation == QStringLiteral("horizontal") ? orientation : QStringLiteral("vertical");
}

QString tabTitle(const QString& path, const QString& root)
{
    const std::optional<QString> clean = phoneFolder(path);
    if (!clean || *clean == root) {
        return {};
    }
    return clean->section(u'/', -1);
}

void cleanFilePanes(FilePanesState& state, const QString& root)
{
    for (std::size_t index = 0; index < kPaneCount; ++index) {
        FilePaneTabs& pane = state.panes[index];
        std::vector<FileTab> kept;
        kept.reserve(std::min(pane.tabs.size(), kMostTabs));
        QStringList seen;
        for (const FileTab& tab : pane.tabs) {
            if (kept.size() >= kMostTabs) {
                break;
            }
            const std::optional<QString> clean = phoneFolder(tab.path);
            if (!clean) {
                continue;
            }
            const QString key = tab.serial + u'\n' + *clean;
            if (seen.contains(key)) {
                continue;
            }
            seen.append(key);
            kept.push_back(FileTab{.path = *clean, .serial = tab.serial});
        }
        if (kept.empty() && (index == 0 || state.split)) {
            // Only a pane that is actually drawn gets a start tab: the first one always, the second
            // one once the split is on. Filling an unused second pane would make "never split" look
            // the same as "split at the root" (writeFilePanes leaves that pane out on purpose).
            kept.push_back(FileTab{.path = root});
        }
        // Ids are handed out in order, so a file that was edited by hand still loads.
        for (std::size_t each = 0; each < kept.size(); ++each) {
            kept[each].id = tabId(static_cast<int>(each) + 1);
        }
        pane.tabs = std::move(kept);
        pane.active = activeOf(pane);
    }
    state.ratio = clampSplitRatio(state.ratio);
    state.orientation = cleanSplitOrientation(state.orientation);
    state.focus = state.split ? std::clamp(state.focus, 0, static_cast<int>(kPaneCount) - 1) : 0;
}

int addFileTab(FilePaneTabs& pane, const QString& path, bool reuse, const QString& serial)
{
    const std::optional<QString> clean = phoneFolder(path);
    if (!clean) {
        return -1;
    }
    if (reuse) {
        for (std::size_t i = 0; i < pane.tabs.size(); ++i) {
            if (pane.tabs[i].path == *clean && pane.tabs[i].serial == serial) {
                pane.active = static_cast<int>(i);
                return pane.active;
            }
        }
    }
    if (pane.tabs.size() >= kMostTabs) {
        return -1;
    }
    pane.tabs.push_back(FileTab{.id = nextTabId(pane), .path = *clean, .serial = serial});
    pane.active = static_cast<int>(pane.tabs.size()) - 1;
    return pane.active;
}

bool closeFileTab(FilePaneTabs& pane, int index, const QString& root)
{
    const auto size = static_cast<int>(pane.tabs.size());
    if (index < 0 || index >= size) {
        return false;
    }
    if (size == 1) {
        if (pane.tabs.front().path == root) {
            return false;
        }
        // The last tab cannot be closed, so it goes back to the top of the storage instead.
        pane.tabs.front().path = root;
        pane.tabs.front().serial.clear();
        pane.active = 0;
        return true;
    }
    pane.tabs.erase(pane.tabs.begin() + index);
    if (pane.active > index) {
        --pane.active;
    }
    pane.active = activeOf(pane);
    return true;
}

bool activateFileTab(FilePaneTabs& pane, int index)
{
    if (index < 0 || index >= static_cast<int>(pane.tabs.size()) || pane.active == index) {
        return false;
    }
    pane.active = index;
    return true;
}

bool setActiveFolder(FilePaneTabs& pane, const QString& path)
{
    const std::optional<QString> clean = phoneFolder(path);
    if (!clean || pane.tabs.empty()) {
        return false;
    }
    FileTab& tab = pane.tabs[static_cast<std::size_t>(activeOf(pane))];
    if (tab.path == *clean) {
        return false;
    }
    tab.path = *clean;
    return true;
}

QString activeTabPath(const FilePaneTabs& pane)
{
    if (pane.tabs.empty()) {
        return {};
    }
    return pane.tabs[static_cast<std::size_t>(activeOf(pane))].path;
}

FilePanesState parseFilePanes(const QJsonValue& value, const QString& root)
{
    if (!value.isObject()) {
        return FilePanesState{};
    }
    const QJsonObject stored = value.toObject();
    const QJsonArray panes = stored.value(QStringLiteral("panes")).toArray();
    FilePanesState state;
    for (qsizetype i = 0; i < panes.size() && i < static_cast<qsizetype>(kPaneCount); ++i) {
        const QJsonObject pane = panes.at(i).toObject();
        FilePaneTabs& tabs = state.panes[static_cast<std::size_t>(i)];
        for (const QJsonValue& each : pane.value(QStringLiteral("tabs")).toArray()) {
            if (each.isObject()) {
                const QJsonObject tab = each.toObject();
                tabs.tabs.push_back(FileTab{.path = tab.value(QStringLiteral("path")).toString(),
                                            .serial = tab.value(QStringLiteral("serial")).toString()});
            } else {
                tabs.tabs.push_back(FileTab{.path = each.toString()});
            }
        }
        tabs.active = pane.value(QStringLiteral("active")).toInt(0);
    }
    const bool written = stored.contains(QStringLiteral("panes"));
    const bool any = std::ranges::any_of(state.panes, [](const FilePaneTabs& pane) { return !pane.tabs.empty(); });
    if (!written && !any) {
        // Nothing was stored: leaving the state default keeps "never used tabs" out of the file.
        return FilePanesState{};
    }
    state.focus = stored.value(QStringLiteral("focus")).toInt(0);
    state.split = stored.value(QStringLiteral("split")).toBool(false);
    state.orientation = stored.value(QStringLiteral("orientation")).toString();
    state.ratio = stored.value(QStringLiteral("ratio")).toDouble(0.5);
    state.sort.key = parseFileSortKey(stored.value(QStringLiteral("sort")).toString());
    // A file with a column but no direction reads the way that column is first clicked, so an
    // edited entry does not quietly mean "oldest first".
    state.sort.descending =
        stored.value(QStringLiteral("sortDescending")).toBool(fileSortStartsDescending(state.sort.key));
    cleanFilePanes(state, root);
    return state;
}

QJsonValue writeFilePanes(const FilePanesState& state, const QString& root)
{
    QJsonArray panes;
    for (std::size_t i = 0; i < kPaneCount; ++i) {
        const FilePaneTabs& pane = state.panes[i];
        const bool used = !pane.tabs.empty() &&
                          (pane.tabs.size() > 1 || pane.active != 0 || pane.tabs.front().path != root);
        if (i > 0 && !used) {
            break;
        }
        QJsonArray tabs;
        for (const FileTab& tab : pane.tabs) {
            if (tab.serial.isEmpty()) {
                tabs.append(tab.path);
            } else {
                tabs.append(QJsonObject{{QStringLiteral("serial"), tab.serial},
                                        {QStringLiteral("path"), tab.path}});
            }
        }
        panes.append(QJsonObject{{QStringLiteral("tabs"), tabs}, {QStringLiteral("active"), pane.active}});
    }
    QJsonObject out{{QStringLiteral("panes"), panes}};
    if (state.focus != 0) {
        out.insert(QStringLiteral("focus"), state.focus);
    }
    if (state.split) {
        out.insert(QStringLiteral("split"), true);
    }
    if (state.orientation != QStringLiteral("vertical")) {
        out.insert(QStringLiteral("orientation"), state.orientation);
    }
    if (state.ratio != 0.5) {
        out.insert(QStringLiteral("ratio"), state.ratio);
    }
    if (state.sort.key != FileSortKey::Name || state.sort.descending) {
        out.insert(QStringLiteral("sort"), fileSortKeyName(state.sort.key));
        // Written even when false: reading a column name with no direction falls back to that
        // column's first direction, which is the opposite of what "size, smallest first" means.
        out.insert(QStringLiteral("sortDescending"), state.sort.descending);
    }
    return out;
}

FilePanes::FilePanes(FileBookmarks& memory, QObject* parent) : QObject(parent), m_memory(memory)
{
    Q_ASSERT(s_instance == nullptr);
    s_instance = this;
}

FilePanes::~FilePanes()
{
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

FilePanes* FilePanes::create(QQmlEngine*, QJSEngine*)
{
    Q_ASSERT(s_instance != nullptr);
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QString FilePanes::effectiveSerial(const FileTab& tab) const
{
    return tab.serial.isEmpty() ? m_serial : tab.serial;
}

QVariantList FilePanes::tabsOf(const FilePaneTabs& pane) const
{
    const QString root = filesRoot();
    QVariantList list;
    for (const FileTab& tab : pane.tabs) {
        const QString serial = effectiveSerial(tab);
        const QString device = serial == m_serial || !m_deviceName ? QString() : m_deviceName(serial);
        list.append(QVariantMap{{QStringLiteral("id"), tab.id},
                                {QStringLiteral("path"), tab.path},
                                {QStringLiteral("serial"), serial},
                                {QStringLiteral("device"), device},
                                {QStringLiteral("title"), tabTitle(tab.path, root)}});
    }
    return list;
}

QVariantList FilePanes::tabs() const
{
    return tabsOf(m_state.panes[0]);
}

int FilePanes::count() const
{
    return static_cast<int>(m_state.panes[0].tabs.size());
}

QVariantList FilePanes::tabsSecond() const
{
    return tabsOf(m_state.panes[1]);
}

int FilePanes::countSecond() const
{
    return static_cast<int>(m_state.panes[1].tabs.size());
}

bool FilePanes::usablePane(int pane) const
{
    return pane >= 0 && pane < static_cast<int>(kPaneCount);
}

FilePaneTabs& FilePanes::paneAt(int pane)
{
    return m_state.panes[static_cast<std::size_t>(pane)];
}

void FilePanes::setPanes(PhoneFiles* first, PhoneFiles* second)
{
    if (m_first == first && m_second == second) {
        return;
    }
    for (PhoneFiles* pane : {m_first, m_second}) {
        if (pane != nullptr) {
            disconnect(pane, nullptr, this, nullptr);
        }
    }
    m_first = first;
    m_second = second;
    applySort();
    emit changed();
}

PhoneFiles* FilePanes::pasteSource(int pane) const
{
    // Both panes are asked, split or not: turning the split off must not lose a clipboard that is
    // still there, and the pane being asked always wins so a copy made on this side is what gets
    // pasted on this side.
    PhoneFiles* const own = pane == 0 ? m_first : pane == 1 ? m_second : nullptr;
    PhoneFiles* const other = pane == 0 ? m_second : m_first;
    if (own != nullptr && own->clipboardCount() > 0) {
        return own;
    }
    if (other != nullptr && other->clipboardCount() > 0) {
        return other;
    }
    return nullptr;
}

int FilePanes::pasteCount(int pane) const
{
    const PhoneFiles* const source = pasteSource(pane);
    return source != nullptr ? source->clipboardCount() : 0;
}

QString FilePanes::pasteText(int pane) const
{
    const PhoneFiles* const source = pasteSource(pane);
    return source != nullptr ? source->clipboardText() : QString();
}

bool FilePanes::canPaste(int pane) const
{
    const PhoneFiles* const target = paneFiles(pane);
    return target != nullptr && target->online() && pasteSource(pane) != nullptr;
}

bool FilePanes::pasteIn(int pane, const QString& folder)
{
    if (!canPaste(pane)) {
        return false;
    }
    PhoneFiles* const target = paneFiles(pane);
    PhoneFiles* const source = pasteSource(pane);
    const QString where = folder.isEmpty() ? target->folder() : folder;
    if (where.isEmpty()) {
        return false;
    }
    // The pane the files land in runs the paste, so the question about a name that is already there
    // is asked by the list the person is looking at, not by the pane they copied from.
    return target->pasteFrom(*source, where);
}

int FilePanes::modifiersNow() const
{
    // The keyboard itself, not the last event: a drag hands out no key events, so the keys held now
    // are the only thing that says what a drop would do. Tests run without a GUI and fall back to
    // what the press recorded.
    if (QCoreApplication::instance() != nullptr &&
        qobject_cast<QGuiApplication*>(QCoreApplication::instance()) != nullptr) {
        return static_cast<int>(QGuiApplication::queryKeyboardModifiers());
    }
    return m_dragModifiers;
}

bool FilePanes::dragCopies(int targetPane) const
{
    const int bits = modifiersNow();
    if ((bits & Qt::ControlModifier) != 0) {
        return true;
    }
    if ((bits & Qt::ShiftModifier) != 0) {
        return false;
    }
    return m_dragPane >= 0 && targetPane != m_dragPane;
}

void FilePanes::setDragModifiers(int bits)
{
    if (m_dragModifiers == bits) {
        return;
    }
    m_dragModifiers = bits;
    emit dragModifiersChanged();
}

QString FilePanes::activePath(const QString& serial) const
{
    return activePath(serial, 0);
}

QString FilePanes::activePath(const QString& serial, int pane) const
{
    if (!usablePane(pane) || serial.isEmpty()) {
        return {};
    }
    const FilePaneTabs& tabs = m_state.panes[static_cast<std::size_t>(pane)];
    if (!tabs.tabs.empty()) {
        const std::size_t active = static_cast<std::size_t>(activeOf(tabs));
        if (effectiveSerial(tabs.tabs[active]) == serial) {
            return tabs.tabs[active].path;
        }
        for (auto it = tabs.tabs.rbegin(); it != tabs.tabs.rend(); ++it) {
            if (effectiveSerial(*it) == serial) {
                return it->path;
            }
        }
    }
    if (serial == m_serial) {
        return {};
    }
    const FilePanesState stored = m_memory.panesFor(serial);
    return activeTabPath(stored.panes[static_cast<std::size_t>(pane)]);
}

QString FilePanes::activePath() const
{
    return activePathIn(0);
}

QString FilePanes::activePathIn(int pane) const
{
    if (!usablePane(pane)) {
        return {};
    }
    return activeTabPath(m_state.panes[static_cast<std::size_t>(pane)]);
}

QString FilePanes::tabPath(int index) const
{
    return tabPathIn(0, index);
}

QString FilePanes::tabPathIn(int pane, int index) const
{
    if (!usablePane(pane)) {
        return {};
    }
    const FilePaneTabs& tabs = m_state.panes[static_cast<std::size_t>(pane)];
    if (index < 0 || index >= static_cast<int>(tabs.tabs.size())) {
        return {};
    }
    return tabs.tabs[static_cast<std::size_t>(index)].path;
}

QString FilePanes::tabSerialIn(int pane, int index) const
{
    if (!usablePane(pane)) {
        return {};
    }
    const FilePaneTabs& tabs = m_state.panes[static_cast<std::size_t>(pane)];
    if (index < 0 || index >= static_cast<int>(tabs.tabs.size())) {
        return {};
    }
    return effectiveSerial(tabs.tabs[static_cast<std::size_t>(index)]);
}

QString FilePanes::activeDeviceIn(int pane) const
{
    if (!usablePane(pane)) {
        return {};
    }
    const FilePaneTabs& tabs = m_state.panes[static_cast<std::size_t>(pane)];
    if (tabs.tabs.empty()) {
        return m_serial;
    }
    return effectiveSerial(tabs.tabs[static_cast<std::size_t>(activeOf(tabs))]);
}

QString FilePanes::rememberedFolderFor(const QString& serial) const
{
    if (serial.isEmpty()) {
        return {};
    }
    for (const FilePaneTabs& tabs : m_state.panes) {
        if (tabs.tabs.empty()) {
            continue;
        }
        const FileTab& active = tabs.tabs[static_cast<std::size_t>(activeOf(tabs))];
        if (effectiveSerial(active) == serial) {
            if (const std::optional<QString> clean = phoneFolder(active.path)) {
                return *clean;
            }
        }
    }
    if (const std::optional<QString> clean = phoneFolder(activePath(serial, 0))) {
        return *clean;
    }
    if (const std::optional<QString> clean = phoneFolder(m_memory.lastFolderFor(serial))) {
        return *clean;
    }
    return {};
}

int FilePanes::openDeviceTab(int pane, const QString& serial)
{
    if (!usablePane(pane) || serial.isEmpty()) {
        return -1;
    }
    FilePaneTabs& tabs = paneAt(pane);
    for (std::size_t i = 0; i < tabs.tabs.size(); ++i) {
        if (effectiveSerial(tabs.tabs[i]) == serial) {
            return static_cast<int>(i);
        }
    }
    if (tabs.tabs.size() >= kMostTabs) {
        return -1;
    }
    const QString remembered = rememberedFolderFor(serial);
    const std::optional<QString> folder = phoneFolder(remembered.isEmpty() ? filesRoot() : remembered);
    tabs.tabs.push_back(FileTab{.id = nextTabId(tabs),
                                .path = folder.value_or(filesRoot()),
                                .serial = serial == m_serial ? QString() : serial});
    store();
    emit changed();
    return static_cast<int>(tabs.tabs.size()) - 1;
}

QString FilePanes::activatePaneDevice(int pane, const QString& serial)
{
    if (!usablePane(pane) || serial.isEmpty()) {
        return {};
    }
    m_paneSerial[static_cast<std::size_t>(pane)] = serial;
    FilePaneTabs& tabs = paneAt(pane);
    int found = -1;
    for (std::size_t i = 0; i < tabs.tabs.size(); ++i) {
        if (effectiveSerial(tabs.tabs[i]) == serial) {
            found = static_cast<int>(i);
            break;
        }
    }
    bool touched = false;
    if (found < 0) {
        const QString remembered = rememberedFolderFor(serial);
        const std::optional<QString> folder = phoneFolder(remembered.isEmpty() ? filesRoot() : remembered);
        const QString path = folder.value_or(filesRoot());
        const QString stored = serial == m_serial ? QString() : serial;
        if (tabs.tabs.size() < kMostTabs) {
            tabs.tabs.push_back(FileTab{.id = nextTabId(tabs), .path = path, .serial = stored});
            found = static_cast<int>(tabs.tabs.size()) - 1;
        } else if (!tabs.tabs.empty()) {
            // The strip is full: this pane's active tab makes room for the phone being opened.
            tabs.tabs[static_cast<std::size_t>(activeOf(tabs))] =
                FileTab{.id = tabs.tabs[static_cast<std::size_t>(activeOf(tabs))].id, .path = path, .serial = stored};
            found = activeOf(tabs);
        }
        touched = found >= 0;
    }
    if (found >= 0 && tabs.active != found) {
        tabs.active = found;
        touched = true;
    }
    if (touched) {
        store();
        emit changed();
    }
    return found >= 0 ? activeTabPath(tabs) : QString();
}

bool FilePanes::transferSelectionToDevice(int pane, const QString& targetSerial, bool cut)
{
    PhoneFiles* const source = paneFiles(pane);
    if (source == nullptr || !source->online() || targetSerial.isEmpty()) {
        return false;
    }
    if (targetSerial == source->serial()) {
        emit notice(tr("Those files are already on this phone"), QStringLiteral("warn"));
        return false;
    }
    const QStringList paths = source->selectedPaths();
    if (paths.isEmpty()) {
        emit notice(tr("Nothing is selected"), QStringLiteral("warn"));
        return false;
    }
    const QString remembered = rememberedFolderFor(targetSerial);
    const QString folder = remembered.isEmpty() ? filesRoot() : remembered;
    const QString sourceSerial = source->serial();
    std::vector<PhoneImportItem> items;
    items.reserve(static_cast<std::size_t>(paths.size()));
    for (const QString& path : paths) {
        items.push_back(PhoneImportItem{.serial = sourceSerial, .path = path});
    }
    const auto total = static_cast<int>(items.size());
    const auto done = [this, cut, total, targetSerial](const QStringList& keys) {
        const QString name = m_deviceName ? m_deviceName(targetSerial) : targetSerial;
        if (name.isEmpty()) {
            return;
        }
        if (static_cast<int>(keys.size()) >= total) {
            emit notice(cut ? tr("Moved %n item(s) to %1", "", total).arg(name)
                            : tr("Copied %n item(s) to %1", "", total).arg(name),
                        QStringLiteral("ok"));
        } else {
            emit notice(cut ? tr("Could not move every item to %1").arg(name)
                            : tr("Could not copy every item to %1").arg(name),
                        QStringLiteral("warn"));
        }
    };
    if (m_importer) {
        if (m_importer(targetSerial, folder, items, cut, done)) {
            return true;
        }
        const QString targetName = m_deviceName ? m_deviceName(targetSerial) : targetSerial;
        emit notice(tr("Could not send to %1").arg(targetName.isEmpty() ? targetSerial : targetName),
                    QStringLiteral("warn"));
        return false;
    }
    PhoneFiles* const other = pane == 0 ? m_second : m_first;
    if (other != nullptr && other->serial() == targetSerial && other->online()) {
        return other->importFromPhones(items, cut, done, folder);
    }
    emit notice(tr("%1 is not connected right now").arg(targetSerial), QStringLiteral("warn"));
    return false;
}

void FilePanes::setDeviceImporter(DeviceImporter importer)
{
    m_importer = std::move(importer);
}

void FilePanes::setDeviceName(std::function<QString(const QString&)> lookup)
{
    m_deviceName = std::move(lookup);
}

void FilePanes::openDevice(const QString& serial)
{
    if (serial == m_serial) {
        return;
    }
    m_serial = serial;
    FilePanesState loaded = m_memory.panesFor(serial);
    if (loaded.panes[0].tabs.empty()) {
        // First visit: the tab strip starts where the list was left, which is what the phone
        // remembered before tabs existed.
        const QString remembered = m_memory.lastFolderFor(serial);
        loaded.panes[0].tabs.push_back(
            FileTab{.id = tabId(1), .path = remembered.isEmpty() ? filesRoot() : remembered});
        loaded.panes[0].active = 0;
    }
    cleanFilePanes(loaded, filesRoot());
    if (loaded.split && loaded.panes[1].tabs.empty()) {
        addFileTab(loaded.panes[1], filesRoot());
    }
    m_state = std::move(loaded);
    m_paneSerial = {serial, serial};
    m_folder = activeTabPath(m_state.panes[0]);
    applySort();
    emit changed();
}

void FilePanes::store()
{
    m_memory.setPanes(m_serial, m_state);
}

void FilePanes::addTab(const QString& path)
{
    addTabIn(0, path);
}

void FilePanes::addTabIn(int pane, const QString& path)
{
    if (!usablePane(pane)) {
        return;
    }
    const QString device = m_paneSerial[static_cast<std::size_t>(pane)].isEmpty()
                               ? m_serial : m_paneSerial[static_cast<std::size_t>(pane)];
    const QString stored = device == m_serial ? QString() : device;
    if (addFileTab(paneAt(pane), path, false, stored) < 0) {
        return;
    }
    store();
    emit changed();
}

void FilePanes::newTab()
{
    newTabIn(0);
}

void FilePanes::newTabIn(int pane)
{
    if (!usablePane(pane)) {
        return;
    }
    const QString here = activeTabPath(paneAt(pane));
    addTabIn(pane, here.isEmpty() ? filesRoot() : here);
}

void FilePanes::closeTab(int index)
{
    closeTabIn(0, index);
}

void FilePanes::closeTabIn(int pane, int index)
{
    if (!usablePane(pane) || !closeFileTab(paneAt(pane), index, filesRoot())) {
        return;
    }
    store();
    emit changed();
}

void FilePanes::activate(int index)
{
    activateIn(0, index);
}

void FilePanes::activateIn(int pane, int index)
{
    if (!usablePane(pane)) {
        return;
    }
    FilePaneTabs& tabs = paneAt(pane);
    if (index < 0 || index >= static_cast<int>(tabs.tabs.size())) {
        return;
    }
    const bool moved = activateFileTab(tabs, index);
    const QString device = effectiveSerial(tabs.tabs[static_cast<std::size_t>(index)]);
    const bool switched = m_paneSerial[static_cast<std::size_t>(pane)] != device;
    m_paneSerial[static_cast<std::size_t>(pane)] = device;
    if (pane == 0) {
        m_folder = tabs.tabs[static_cast<std::size_t>(index)].path;
    }
    if (!moved && !switched) {
        return;
    }
    store();
    emit changed();
}

void FilePanes::next(int step)
{
    nextIn(0, step);
}

void FilePanes::nextIn(int pane, int step)
{
    if (!usablePane(pane)) {
        return;
    }
    const auto size = static_cast<int>(paneAt(pane).tabs.size());
    if (size < 2) {
        return;
    }
    const int from = activeOf(paneAt(pane));
    int to = (from + step) % size;
    if (to < 0) {
        to += size;
    }
    activateIn(pane, to);
}

void FilePanes::syncFolder(const QString& path)
{
    syncFolderIn(0, path);
}

void FilePanes::syncFolderIn(int pane, const QString& path)
{
    const std::optional<QString> clean = phoneFolder(path);
    if (!clean || !usablePane(pane)) {
        return;
    }
    const QString device = m_paneSerial[static_cast<std::size_t>(pane)].isEmpty()
                               ? m_serial : m_paneSerial[static_cast<std::size_t>(pane)];
    const FilePaneTabs& tabs = paneAt(pane);
    if (!tabs.tabs.empty() &&
        effectiveSerial(tabs.tabs[static_cast<std::size_t>(activeOf(tabs))]) != device) {
        // A folder change reported by a pane that is showing another phone must not rewrite the
        // tab that belongs to the phone its strip happens to name.
        return;
    }
    if (pane == 0) {
        m_folder = *clean;
    }
    if (paneAt(pane).tabs.empty()) {
        addFileTab(paneAt(pane), *clean);
        store();
        emit changed();
        return;
    }
    if (setActiveFolder(paneAt(pane), *clean)) {
        store();
        emit changed();
    }
}

void FilePanes::setSplit(bool on)
{
    if (m_state.split == on) {
        return;
    }
    m_state.split = on;
    if (on) {
        // The second pane opens at the top of the storage: a copy from somewhere deep still has an
        // obvious place to land.
        if (m_state.panes[1].tabs.empty()) {
            addFileTab(m_state.panes[1], filesRoot());
        }
    } else {
        m_state.focus = 0;
    }
    store();
    emit changed();
}

void FilePanes::sortBy(int key)
{
    const FileSortKey picked = fileSortKey(key);
    FileSort next{.key = picked, .descending = fileSortStartsDescending(picked)};
    if (next.key == m_state.sort.key) {
        next.descending = !m_state.sort.descending;
    }
    if (next == m_state.sort) {
        return;
    }
    m_state.sort = next;
    store();
    applySort();
    emit changed();
}

void FilePanes::applySort()
{
    for (PhoneFiles* const pane : {m_first, m_second}) {
        if (pane != nullptr) {
            pane->setSort(m_state.sort.key, m_state.sort.descending);
        }
    }
}

void FilePanes::setOrientation(const QString& orientation)
{
    const QString clean = cleanSplitOrientation(orientation);
    if (m_state.orientation == clean) {
        return;
    }
    m_state.orientation = clean;
    store();
    emit changed();
}

void FilePanes::setRatio(double ratio)
{
    const double clean = clampSplitRatio(ratio);
    const bool moved = std::abs(m_state.ratio - clean) >= 0.0005;
    m_state.ratio = clean;
    // A drag previews the position and only calls this when it lets go, so the file is written
    // even when the value has not moved since the preview.
    store();
    if (moved) {
        emit changed();
    }
}

void FilePanes::previewRatio(double ratio)
{
    const double clean = clampSplitRatio(ratio);
    if (std::abs(m_state.ratio - clean) < 0.0005) {
        return;
    }
    m_state.ratio = clean;
    emit changed();
}

void FilePanes::setFocus(int pane)
{
    if (!m_state.split || !usablePane(pane) || m_state.focus == pane) {
        return;
    }
    m_state.focus = pane;
    emit changed();
}

QString FilePanes::carryProblem(int fromPane) const
{
    if (!m_state.split) {
        return tr("there is no second pane");
    }
    if (!usablePane(fromPane)) {
        return tr("this pane is not on screen");
    }
    PhoneFiles* const source = fromPane == 0 ? m_first : m_second;
    PhoneFiles* const target = fromPane == 0 ? m_second : m_first;
    if (source == nullptr || target == nullptr) {
        return tr("the other pane is not open");
    }
    if (!source->online()) {
        return tr("this pane is not connected");
    }
    if (!target->online()) {
        return tr("the other pane is not connected");
    }
    if (source->selectedCount() == 0) {
        return tr("nothing is selected here");
    }
    if (target->serial() == source->serial() && target->folder() == source->folder()) {
        return tr("both panes are showing the same folder");
    }
    return {};
}

bool FilePanes::canCarry(int fromPane) const
{
    return carryProblem(fromPane).isEmpty();
}

bool FilePanes::carryBetween(int fromPane, bool cut)
{
    if (!canCarry(fromPane)) {
        return false;
    }
    PhoneFiles* const source = fromPane == 0 ? m_first : m_second;
    PhoneFiles* const target = fromPane == 0 ? m_second : m_first;
    const QStringList paths = source->selectedPaths();
    if (source->serial() != target->serial()) {
        // Two phones: every item comes down to this computer and goes back up to the other phone.
        std::vector<PhoneImportItem> items;
        items.reserve(static_cast<std::size_t>(paths.size()));
        for (const QString& path : paths) {
            items.push_back(PhoneImportItem{.serial = source->serial(), .path = path});
        }
        return target->importFromPhones(items, cut, [source, cut](const QStringList&) {
            if (cut) {
                source->refresh();
            }
        });
    }
    // A copy leaves the source as it was, so only a move has to be read back; the target lists
    // itself once the operation lands either way.
    return target->receive(paths, cut, [source, cut](bool ok) {
        if (ok && cut) {
            source->refresh();
        }
    });
}

bool FilePanes::quickSend(const QString& targetId)
{
    QuickTargets* const targets = QuickTargets::instance();
    PhoneFiles* const files = paneFiles(m_state.focus);
    if (targets == nullptr || files == nullptr) {
        return false;
    }
    const std::optional<QuickTarget> target = targets->find(targetId);
    if (!target) {
        return false;
    }
    return files->sendSelectedTo(target->path, target->move);
}

PhoneFiles* FilePanes::paneFiles(int pane) const
{
    if (pane == 0) {
        return m_first;
    }
    if (pane == 1 && m_state.split) {
        return m_second;
    }
    return nullptr;
}

void FilePanes::beginCarry(int pane)
{
    m_dragPane = paneFiles(pane) != nullptr ? pane : -1;
    m_dragPaths.clear();
    emit dragPaneChanged();
}

void FilePanes::beginCarryPaths(int pane, const QStringList& paths)
{
    m_dragPane = paneFiles(pane) != nullptr && !paths.isEmpty() ? pane : -1;
    m_dragPaths = m_dragPane >= 0 ? paths : QStringList();
    emit dragPaneChanged();
}

void FilePanes::endCarry()
{
    m_dragPane = -1;
    m_dragPaths.clear();
    emit dragPaneChanged();
}

QStringList FilePanes::carryPaths(const PhoneFiles* source) const
{
    if (!m_dragPaths.isEmpty()) {
        return m_dragPaths;
    }
    return source != nullptr ? source->dragPaths() : QStringList();
}

QVariantList FilePanes::staging() const
{
    QVariantList list;
    list.reserve(static_cast<qsizetype>(m_staging.size()));
    for (const StagedFile& item : m_staging) {
        list.append(QVariantMap{{QStringLiteral("serial"), item.serial},
                                {QStringLiteral("path"), item.path},
                                {QStringLiteral("name"), item.name},
                                {QStringLiteral("key"), stagedKey(item)}});
    }
    return list;
}

QString FilePanes::stagedKey(const StagedFile& item)
{
    return item.serial + u'\n' + item.path;
}

int FilePanes::addStaged(const QString& serial, const QStringList& paths)
{
    if (serial.isEmpty() || paths.isEmpty()) {
        return 0;
    }
    int added = 0;
    for (const QString& raw : paths) {
        const std::optional<QString> clean = phoneFolder(raw);
        if (!clean) {
            continue;
        }
        StagedFile item{.serial = serial, .path = *clean, .name = remoteName(*clean)};
        if (std::ranges::find(m_staging, item) != m_staging.end()) {
            continue;
        }
        m_staging.push_back(item);
        ++added;
    }
    if (added > 0) {
        emit stagingChanged();
    }
    return added;
}

void FilePanes::removeStagedKeys(const QStringList& keys)
{
    if (keys.isEmpty()) {
        return;
    }
    const std::size_t before = m_staging.size();
    std::erase_if(m_staging, [&keys](const StagedFile& item) { return keys.contains(stagedKey(item)); });
    if (m_staging.size() != before) {
        emit stagingChanged();
    }
}

int FilePanes::stageSelected(int pane)
{
    PhoneFiles* const files = paneFiles(pane);
    if (files == nullptr || !files->online()) {
        return 0;
    }
    const QStringList paths = files->selectedPaths();
    if (paths.isEmpty()) {
        emit notice(tr("Nothing is selected"), QStringLiteral("warn"));
        return 0;
    }
    const int added = addStaged(files->serial(), paths);
    const auto total = static_cast<int>(paths.size());
    if (added == 0) {
        emit notice(tr("Already in the staging area"), QStringLiteral("info"));
    } else if (added < total) {
        emit notice(tr("Added %1 of %2 items to the staging area").arg(added).arg(total), QStringLiteral("ok"));
    } else {
        emit notice(tr("Added %n item(s) to the staging area", "", added), QStringLiteral("ok"));
    }
    return added;
}

bool FilePanes::stageCarry()
{
    PhoneFiles* const source = paneFiles(m_dragPane);
    if (source == nullptr || !source->online()) {
        return false;
    }
    const QStringList paths = carryPaths(source);
    if (paths.isEmpty()) {
        return false;
    }
    const int added = addStaged(source->serial(), paths);
    if (m_dragPaths.isEmpty()) {
        source->discardDragCopies();
    }
    m_dragPaths.clear();
    m_dragPane = -1;
    m_dragModifiers = 0;
    emit dragPaneChanged();
    emit dragModifiersChanged();
    if (added > 0) {
        emit notice(tr("Added %n item(s) to the staging area", "", added), QStringLiteral("ok"));
    } else {
        emit notice(tr("Already in the staging area"), QStringLiteral("info"));
    }
    return added > 0;
}

void FilePanes::unstage(int index)
{
    if (index < 0 || index >= static_cast<int>(m_staging.size())) {
        return;
    }
    m_staging.erase(m_staging.begin() + index);
    emit stagingChanged();
}

void FilePanes::clearStaging()
{
    if (m_staging.empty()) {
        return;
    }
    m_staging.clear();
    emit stagingChanged();
}

bool FilePanes::stagingToPane(int pane, bool cut)
{
    PhoneFiles* const target = paneFiles(pane);
    if (target == nullptr || !target->online() || m_staging.empty()) {
        return false;
    }
    const QString targetSerial = target->serial();
    const QString folder = target->folder();
    QStringList localPaths;
    QStringList localKeys;
    QStringList duplicatePaths;
    QStringList duplicateKeys;
    std::vector<PhoneImportItem> foreign;
    QStringList foreignKeys;
    for (const StagedFile& item : m_staging) {
        const QString key = stagedKey(item);
        if (item.serial == targetSerial) {
            if (remoteParent(item.path) == folder) {
                if (cut) {
                    continue;
                }
                duplicatePaths.append(item.path);
                duplicateKeys.append(key);
            } else {
                localPaths.append(item.path);
                localKeys.append(key);
            }
        } else {
            foreign.push_back(PhoneImportItem{.serial = item.serial, .path = item.path});
            foreignKeys.append(key);
        }
    }
    if (localPaths.isEmpty() && duplicatePaths.isEmpty() && foreign.empty()) {
        emit notice(tr("The staged items are already in this folder"), QStringLiteral("warn"));
        return false;
    }
    struct Run {
        int pending = 0;
        QStringList landed;
    };
    auto run = std::make_shared<Run>();
    const auto finishGroup = [this, run](const QStringList& keys) {
        run->landed.append(keys);
        run->pending = std::max(0, run->pending - 1);
        if (run->pending == 0) {
            removeStagedKeys(run->landed);
        }
    };
    if (!localPaths.isEmpty()) {
        ++run->pending;
        const bool started = target->carryInto(localPaths, folder, cut, [finishGroup, keys = localKeys](bool ok) {
            finishGroup(ok ? keys : QStringList());
        });
        if (!started) {
            --run->pending;
        }
    }
    if (!duplicatePaths.isEmpty()) {
        ++run->pending;
        const bool started = target->duplicateInto(
            duplicatePaths, [finishGroup, keys = duplicateKeys](bool ok) { finishGroup(ok ? keys : QStringList()); });
        if (!started) {
            --run->pending;
        }
    }
    if (!foreign.empty()) {
        ++run->pending;
        const bool started = target->importFromPhones(
            foreign, cut,
            [finishGroup, foreignKeys](const QStringList& keys) {
                QStringList landed;
                for (const QString& key : keys) {
                    if (foreignKeys.contains(key)) {
                        landed.append(key);
                    }
                }
                finishGroup(landed);
            });
        if (!started) {
            --run->pending;
        }
    }
    return run->pending > 0;
}

bool FilePanes::canDropCarryIn(int pane, const QString& folder, bool copy) const
{
    const PhoneFiles* const source = paneFiles(m_dragPane);
    const PhoneFiles* const target = paneFiles(pane);
    if (source == nullptr || target == nullptr) {
        return false;
    }
    if (source == target && (folder.isEmpty() || folder == source->folder())) {
        // Dropped on the folder the pane already shows: for a move that would only ask the phone to
        // rewrite what it has, so it is refused; a copy is allowed and lands renamed beside the
        // original instead of overwriting it.
        return copy;
    }
    const QStringList paths = carryPaths(source);
    if (paths.isEmpty()) {
        return false;
    }
    // A folder dropped on its own row, or a file on the folder it already sits in: the carry would
    // refuse it, so the cursor should not offer it in the first place.
    if (!folder.isEmpty() && paths.contains(folder)) {
        return false;
    }
    // Between two phones this is a pull and a push rather than a rename, but it is still a
    // destination the cursor can offer.
    return true;
}

bool FilePanes::canDropCarry(int pane) const
{
    return canDropCarryIn(pane, {});
}

bool FilePanes::dropCarryIn(int pane, bool cut, const QString& folder)
{
    if (!canDropCarryIn(pane, folder)) {
        return false;
    }
    PhoneFiles* const source = paneFiles(m_dragPane);
    PhoneFiles* const target = paneFiles(pane);
    // Read before the copies go away: discarding them also clears the paths.
    const QStringList paths = carryPaths(source);
    const QString where = folder.isEmpty() ? target->folder() : folder;
    // Only a drag that went through the prepared copies has any to throw away.
    if (m_dragPaths.isEmpty()) {
        source->discardDragCopies();
    }
    m_dragPaths.clear();
    m_dragPane = -1;
    m_dragModifiers = 0;
    emit dragPaneChanged();
    emit dragModifiersChanged();
    if (source->serial() != target->serial()) {
        std::vector<PhoneImportItem> items;
        items.reserve(static_cast<std::size_t>(paths.size()));
        for (const QString& path : paths) {
            items.push_back(PhoneImportItem{.serial = source->serial(), .path = path});
        }
        return target->importFromPhones(items, cut,
                                        [source, cut](const QStringList&) {
                                            if (cut) {
                                                source->refresh();
                                            }
                                        },
                                        where);
    }
    // A copy that lands in the folder the rows came from would paste onto itself, so it is a
    // duplicate under another name instead.
    if (!cut && target == source && where == source->folder()) {
        return target->duplicateInto(paths, {});
    }
    // Every path is already on this phone, so the move costs a rename instead of a download and an
    // upload. The target refuses the one case that would be wrong -- dropping something back into
    // the folder it came from -- and says so.
    return target->carryInto(paths, where, cut, [source, cut](bool ok) {
        if (ok && cut) {
            source->refresh();
        }
    });
}

bool FilePanes::dropCarry(int pane)
{
    return dropCarryIn(pane, false, {});
}

}

#include "FilePanes.h"

#include "FileBookmarks.h"
#include "PhoneFiles.h"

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
    for (FilePaneTabs& pane : state.panes) {
        std::vector<FileTab> kept;
        kept.reserve(std::min(pane.tabs.size(), kMostTabs));
        for (const FileTab& tab : pane.tabs) {
            if (kept.size() >= kMostTabs) {
                break;
            }
            const std::optional<QString> clean = phoneFolder(tab.path);
            if (!clean || std::ranges::find(kept, *clean, &FileTab::path) != kept.end()) {
                continue;
            }
            kept.push_back(FileTab{.path = *clean});
        }
        if (kept.empty()) {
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

int addFileTab(FilePaneTabs& pane, const QString& path, bool reuse)
{
    const std::optional<QString> clean = phoneFolder(path);
    if (!clean) {
        return -1;
    }
    if (reuse) {
        for (std::size_t i = 0; i < pane.tabs.size(); ++i) {
            if (pane.tabs[i].path == *clean) {
                pane.active = static_cast<int>(i);
                return pane.active;
            }
        }
    }
    if (pane.tabs.size() >= kMostTabs) {
        return -1;
    }
    pane.tabs.push_back(FileTab{.id = nextTabId(pane), .path = *clean});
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
            tabs.tabs.push_back(FileTab{.path = each.toString()});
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
            tabs.append(tab.path);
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

QVariantList FilePanes::tabs() const
{
    const QString root = filesRoot();
    QVariantList list;
    for (const FileTab& tab : m_state.panes[0].tabs) {
        list.append(QVariantMap{{QStringLiteral("id"), tab.id},
                                {QStringLiteral("path"), tab.path},
                                {QStringLiteral("title"), tabTitle(tab.path, root)}});
    }
    return list;
}

int FilePanes::count() const
{
    return static_cast<int>(m_state.panes[0].tabs.size());
}

QString FilePanes::activePath(const QString& serial) const
{
    if (serial == m_serial) {
        return activeTabPath(m_state.panes[0]);
    }
    const FilePanesState stored = m_memory.panesFor(serial);
    return activeTabPath(stored.panes[0]);
}

QString FilePanes::activePath() const
{
    return activeTabPath(m_state.panes[0]);
}

QString FilePanes::tabPath(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_state.panes[0].tabs.size())) {
        return {};
    }
    return m_state.panes[0].tabs[static_cast<std::size_t>(index)].path;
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
    m_state = std::move(loaded);
    m_folder = activeTabPath(m_state.panes[0]);
    emit changed();
}

void FilePanes::store()
{
    m_memory.setPanes(m_serial, m_state);
}

void FilePanes::addTab(const QString& path)
{
    if (addFileTab(m_state.panes[0], path) < 0) {
        return;
    }
    store();
    emit changed();
}

void FilePanes::newTab()
{
    addTab(m_folder.isEmpty() ? filesRoot() : m_folder);
}

void FilePanes::closeTab(int index)
{
    if (!closeFileTab(m_state.panes[0], index, filesRoot())) {
        return;
    }
    store();
    emit changed();
}

void FilePanes::activate(int index)
{
    if (!activateFileTab(m_state.panes[0], index)) {
        return;
    }
    store();
    emit changed();
}

void FilePanes::next(int step)
{
    const auto size = static_cast<int>(m_state.panes[0].tabs.size());
    if (size < 2) {
        return;
    }
    const int from = activeOf(m_state.panes[0]);
    int to = (from + step) % size;
    if (to < 0) {
        to += size;
    }
    activate(to);
}

void FilePanes::syncFolder(const QString& path)
{
    const std::optional<QString> clean = phoneFolder(path);
    if (!clean) {
        return;
    }
    m_folder = *clean;
    if (m_state.panes[0].tabs.empty()) {
        addFileTab(m_state.panes[0], *clean);
        store();
        emit changed();
        return;
    }
    if (setActiveFolder(m_state.panes[0], *clean)) {
        store();
        emit changed();
    }
}

}

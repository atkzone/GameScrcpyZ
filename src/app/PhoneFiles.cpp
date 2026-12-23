#include "StallWatch.h"
#include "PhoneFiles.h"

#include "ClipboardFiles.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QStandardPaths>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <string>
#include <system_error>
#include <utility>

namespace gs::app {

namespace {

constexpr qsizetype kMostNameBytes = 255;
constexpr auto kStaleDragFolders = std::chrono::hours(24);
// A remembered folder that has been deleted costs one listing per level; eight is plenty.
constexpr int kMostRestoreHops = 8;

PhoneEntry entryOf(const adb::RemoteEntry& remote)
{
    return PhoneEntry{.name = QString::fromStdString(remote.name),
                      .directory = remote.directory,
                      .size = remote.size,
                      .modified = remote.modifiedSeconds};
}

// Both panes are made in the same millisecond when the files page opens, so the clock alone would
// name them the same drag folder. The counter is only here to keep them apart; it restarts at zero
// with the process, which is fine because the clock part is what makes a name unique across runs.
int nextDragRun()
{
    static std::atomic<int> counter{0};
    return counter.fetch_add(1, std::memory_order_relaxed);
}

void addKnownFolder(QStringList& known, const QString& path)
{
    const std::optional<QString> clean = phoneFolder(path);
    if (clean && !known.contains(*clean)) {
        known.append(*clean);
    }
}

int suggestionRank(const QString& name, const QString& prefix)
{
    if (prefix.isEmpty()) {
        return 0;
    }
    if (name.compare(prefix, Qt::CaseInsensitive) == 0) {
        return 0;
    }
    if (name.startsWith(prefix, Qt::CaseInsensitive)) {
        return 1;
    }
    if (name.contains(prefix, Qt::CaseInsensitive)) {
        return 2;
    }
    qsizetype at = 0;
    for (const QChar each : name) {
        if (at < prefix.size() && each.toCaseFolded() == prefix.at(at).toCaseFolded()) {
            ++at;
        }
    }
    return at == prefix.size() ? 3 : -1;
}

}

QString filesRoot()
{
    return QStringLiteral("/sdcard");
}

std::optional<QString> phoneFolder(const QString& path)
{
    const QString root = filesRoot();
    QString folder = path.trimmed();
    while (folder.size() > 1 && folder.endsWith(u'/')) {
        folder.chop(1);
    }
    if (folder != root && !folder.startsWith(root + u'/')) {
        return std::nullopt;
    }
    const QStringList parts = folder.mid(root.size()).split(u'/', Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        if (part == u"." || part == u"..") {
            return std::nullopt;
        }
    }
    return parts.isEmpty() ? root : root + u'/' + parts.join(u'/');
}

QString restoreFallback(const QString& folder, const QString& root)
{
    const std::optional<QString> clean = phoneFolder(folder);
    if (!clean || *clean == root) {
        return root;
    }
    const qsizetype slash = clean->lastIndexOf(u'/');
    if (slash <= root.size()) {
        return root;
    }
    return clean->left(slash);
}

QVariantList folderCrumbs(const QString& folder)
{
    const QString root = filesRoot();
    QVariantList crumbs;
    crumbs.append(QVariantMap{{QStringLiteral("name"), QString()}, {QStringLiteral("path"), root}});
    if (!folder.startsWith(root + u'/')) {
        return crumbs;
    }
    QString path = root;
    const QStringList parts = folder.mid(root.size() + 1).split(u'/', Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        path += u'/';
        path += part;
        crumbs.append(QVariantMap{{QStringLiteral("name"), part}, {QStringLiteral("path"), path}});
    }
    return crumbs;
}

QString fileSizeText(quint64 bytes)
{
    constexpr double kUnit = 1024.0;
    if (bytes < 1024) {
        return QStringLiteral("%1 B").arg(bytes);
    }
    const double kilobytes = static_cast<double>(bytes) / kUnit;
    if (kilobytes < kUnit) {
        return QStringLiteral("%1 KB").arg(kilobytes, 0, 'f', 1);
    }
    const double megabytes = kilobytes / kUnit;
    if (megabytes < kUnit) {
        return QStringLiteral("%1 MB").arg(megabytes, 0, 'f', 1);
    }
    return QStringLiteral("%1 GB").arg(megabytes / kUnit, 0, 'f', 1);
}

NameProblem checkName(const QString& name, const QStringList& taken, const QString& current)
{
    if (name.trimmed().isEmpty()) {
        return NameProblem::Empty;
    }
    if (name.contains(u'/') || name.contains(QChar(u'\0'))) {
        return NameProblem::Slash;
    }
    if (name == u"." || name == u"..") {
        return NameProblem::Dots;
    }
    if (name.toUtf8().size() > kMostNameBytes) {
        return NameProblem::TooLong;
    }
    if (name.compare(current, Qt::CaseInsensitive) != 0 && taken.contains(name, Qt::CaseInsensitive)) {
        return NameProblem::Taken;
    }
    return NameProblem::None;
}

PathSuggestionQuery pathSuggestionQuery(const QString& text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }
    const qsizetype slash = trimmed.lastIndexOf(u'/');
    if (slash < 0) {
        return PathSuggestionQuery{.parent = {}, .prefix = trimmed};
    }
    const QString rawParent = slash == 0 ? QStringLiteral("/") : trimmed.left(slash);
    const std::optional<QString> parent = phoneFolder(rawParent);
    if (!parent) {
        return PathSuggestionQuery{.parent = {}, .prefix = trimmed};
    }
    return PathSuggestionQuery{.parent = *parent, .prefix = trimmed.mid(slash + 1)};
}

QStringList suggestPhoneFolders(const QString& text, const QStringList& known, int limit)
{
    const PathSuggestionQuery query = pathSuggestionQuery(text);
    if (limit <= 0 || (query.parent.isEmpty() && query.prefix.isEmpty())) {
        return {};
    }
    struct Candidate {
        QString path;
        QString name;
        int rank = 0;
    };
    std::vector<Candidate> candidates;
    QSet<QString> seen;
    for (const QString& raw : known) {
        const std::optional<QString> clean = phoneFolder(raw);
        if (!clean || seen.contains(*clean)) {
            continue;
        }
        const QString path = *clean;
        const QString name = remoteName(path);
        int rank = -1;
        if (!query.parent.isEmpty()) {
            if (remoteParent(path) != query.parent) {
                continue;
            }
            rank = suggestionRank(name, query.prefix);
        } else {
            rank = query.prefix.startsWith(u'/') ? suggestionRank(path, query.prefix)
                                                 : suggestionRank(name, query.prefix);
        }
        if (rank < 0) {
            continue;
        }
        seen.insert(path);
        candidates.push_back(Candidate{.path = path, .name = name, .rank = rank});
    }
    std::ranges::stable_sort(candidates, [](const Candidate& a, const Candidate& b) {
        if (a.rank != b.rank) {
            return a.rank < b.rank;
        }
        const int order = QString::compare(a.name, b.name, Qt::CaseInsensitive);
        if (order != 0) {
            return order < 0;
        }
        return a.path < b.path;
    });
    QStringList result;
    for (const Candidate& each : candidates) {
        if (result.size() >= limit) {
            break;
        }
        result.append(each.path);
    }
    return result;
}

PhoneFileModel::PhoneFileModel(QObject* parent) : QAbstractListModel(parent) {}

int PhoneFileModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_shown.size());
}

std::optional<std::size_t> PhoneFileModel::positionOf(int row) const
{
    if (row < 0 || row >= static_cast<int>(m_shown.size())) {
        return std::nullopt;
    }
    return m_shown[static_cast<std::size_t>(row)];
}

QVariant PhoneFileModel::data(const QModelIndex& index, int role) const
{
    const std::optional<std::size_t> position = index.isValid() ? positionOf(index.row()) : std::nullopt;
    if (!position) {
        return {};
    }
    const PhoneEntry& found = m_entries[*position];
    switch (role) {
    case NameRole:
    case Qt::DisplayRole:
        return found.name;
    case DirectoryRole:
        return found.directory;
    case SizeRole:
        return static_cast<double>(found.size);
    case SizeTextRole:
        return found.directory ? QString() : fileSizeText(found.size);
    case ModifiedRole:
        return found.modified > 0 ? QVariant(QDateTime::fromSecsSinceEpoch(found.modified)) : QVariant();
    case PathRole:
        return remoteChild(m_folder, found.name);
    case SelectedRole:
        return m_selected[*position] != 0;
    default:
        return {};
    }
}

QHash<int, QByteArray> PhoneFileModel::roleNames() const
{
    return {{NameRole, "name"},         {DirectoryRole, "directory"}, {SizeRole, "size"},
            {SizeTextRole, "sizeText"}, {ModifiedRole, "modified"},   {PathRole, "path"},
            {SelectedRole, "selected"}};
}

FileSortKey fileSortKey(int key)
{
    if (key <= static_cast<int>(FileSortKey::Name)) {
        return FileSortKey::Name;
    }
    if (key >= static_cast<int>(FileSortKey::Size)) {
        return FileSortKey::Size;
    }
    return FileSortKey::Modified;
}

QString fileSortKeyName(FileSortKey key)
{
    switch (key) {
    case FileSortKey::Modified:
        return QStringLiteral("modified");
    case FileSortKey::Size:
        return QStringLiteral("size");
    case FileSortKey::Name:
        break;
    }
    return QStringLiteral("name");
}

FileSortKey parseFileSortKey(const QString& name)
{
    if (name == QStringLiteral("modified")) {
        return FileSortKey::Modified;
    }
    if (name == QStringLiteral("size")) {
        return FileSortKey::Size;
    }
    return FileSortKey::Name;
}

bool fileSortStartsDescending(FileSortKey key)
{
    return key != FileSortKey::Name;
}

void PhoneFileModel::rebuildRows()
{
    const QString needle = m_filter.trimmed();
    m_shown.clear();
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        if (needle.isEmpty() || m_entries[i].name.contains(needle, Qt::CaseInsensitive)) {
            m_shown.push_back(i);
        }
    }
    const FileSortKey key = m_sort.key;
    const bool descending = m_sort.descending;
    if (key != FileSortKey::Name || descending) {
        // m_entries is already in name order, so a tie -- two files the same size, two saved in the
        // same second -- stays in the order the names give them, and the sort is stable.
        std::ranges::stable_sort(m_shown, [this, key, descending](std::size_t left, std::size_t right) {
            const PhoneEntry& a = m_entries[left];
            const PhoneEntry& b = m_entries[right];
            // Folders stay on top whatever the column says: a folder's size is not a size, and its
            // date is the date of the last thing put inside it.
            if (a.directory != b.directory) {
                return a.directory;
            }
            int order = 0;
            switch (key) {
            case FileSortKey::Name:
                // Rows were built in m_entries order, which is name order; the position is the rank.
                order = left < right ? -1 : (left > right ? 1 : 0);
                break;
            case FileSortKey::Modified:
                order = a.modified < b.modified ? -1 : (a.modified > b.modified ? 1 : 0);
                break;
            case FileSortKey::Size:
                order = a.size < b.size ? -1 : (a.size > b.size ? 1 : 0);
                break;
            }
            return descending ? order > 0 : order < 0;
        });
    }
    // Positions are assigned after the ordering: the row a dataChanged names has to be the row the
    // entry is on now, not the one it was on when the folder was read.
    m_rowOf.assign(m_entries.size(), -1);
    for (std::size_t row = 0; row < m_shown.size(); ++row) {
        m_rowOf[m_shown[row]] = static_cast<int>(row);
    }
}

void PhoneFileModel::reset(const QString& folder, std::vector<PhoneEntry> entries)
{
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::ranges::stable_sort(entries, [&collator](const PhoneEntry& a, const PhoneEntry& b) {
        if (a.directory != b.directory) {
            return a.directory;
        }
        const int order = collator.compare(a.name, b.name);
        return order != 0 ? order < 0 : a.name < b.name;
    });
    beginResetModel();
    // Moving to another folder drops the filter: the words were typed about the folder that was on
    // screen, and keeping them is how a new folder comes up empty for no visible reason. A listing of
    // the same folder keeps them, so refreshing does not quietly widen the list.
    const bool moved = folder != m_folder;
    if (moved) {
        m_filter.clear();
    }
    m_folder = folder;
    m_entries = std::move(entries);
    m_selected.assign(m_entries.size(), 0);
    m_anchor = -1;
    rebuildRows();
    endResetModel();
    emit selectionChanged();
    if (moved) {
        emit filterChanged();
    }
}

void PhoneFileModel::setSort(FileSortKey key, bool descending)
{
    if (m_sort.key == key && m_sort.descending == descending) {
        return;
    }
    beginResetModel();
    m_sort.key = key;
    m_sort.descending = descending;
    // The selection is stored per entry, so it comes through an ordering untouched; the anchor is a
    // row and does not, and a stale one would make the next shift click select the wrong run.
    m_anchor = -1;
    rebuildRows();
    endResetModel();
}

void PhoneFileModel::setFilter(const QString& text)
{
    if (text == m_filter) {
        return;
    }
    const bool had = std::ranges::any_of(m_selected, [](char each) { return each != 0; });
    beginResetModel();
    m_filter = text;
    // A row the filter hides must not stay selected: the toolbar acts on every selected file, and
    // the person clicking Delete can no longer see the ones they would be deleting.
    m_selected.assign(m_entries.size(), 0);
    m_anchor = -1;
    rebuildRows();
    endResetModel();
    if (had) {
        emit selectionChanged();
    }
    emit filterChanged();
}

void PhoneFileModel::select(int row, Qt::KeyboardModifiers modifiers)
{
    const auto count = static_cast<int>(m_shown.size());
    const bool add = modifiers.testFlag(Qt::ControlModifier);
    const bool range = modifiers.testFlag(Qt::ShiftModifier);
    if (row < 0 || row >= count) {
        if (!add && !range) {
            clearSelection();
        }
        return;
    }
    std::vector<char> next = add ? m_selected : std::vector<char>(m_entries.size(), 0);
    if (range && m_anchor >= 0 && m_anchor < count) {
        // Both ends are rows of the view, so a range never reaches a row the filter hides.
        for (int i = std::min(m_anchor, row); i <= std::max(m_anchor, row); ++i) {
            next[m_shown[static_cast<std::size_t>(i)]] = 1;
        }
    } else if (add) {
        const std::size_t position = m_shown[static_cast<std::size_t>(row)];
        next[position] = next[position] != 0 ? 0 : 1;
        m_anchor = row;
    } else {
        next[m_shown[static_cast<std::size_t>(row)]] = 1;
        m_anchor = row;
    }
    changeSelection(std::move(next));
}

void PhoneFileModel::selectAll()
{
    std::vector<char> next(m_entries.size(), 0);
    for (const std::size_t position : m_shown) {
        next[position] = 1;
    }
    changeSelection(std::move(next));
}

void PhoneFileModel::clearSelection()
{
    changeSelection(std::vector<char>(m_entries.size(), 0));
}

void PhoneFileModel::selectNames(const QStringList& names)
{
    std::vector<char> next(m_entries.size(), 0);
    // Only rows on screen: a name the filter hides must not be selected behind the user's back, or
    // the next Delete would reach a file that was never in the list.
    for (const std::size_t position : m_shown) {
        next[position] = names.contains(m_entries[position].name) ? 1 : 0;
    }
    changeSelection(std::move(next));
}

void PhoneFileModel::changeSelection(std::vector<char> next)
{
    bool changed = false;
    for (std::size_t i = 0; i < next.size() && i < m_selected.size(); ++i) {
        if ((next[i] != 0) != (m_selected[i] != 0)) {
            m_selected[i] = next[i];
            changed = true;
            const int row = i < m_rowOf.size() ? m_rowOf[i] : -1;
            if (row >= 0) {
                const QModelIndex at = index(row);
                emit dataChanged(at, at, {SelectedRole});
            }
        }
    }
    if (changed) {
        emit selectionChanged();
    }
}

const PhoneEntry* PhoneFileModel::entry(int row) const
{
    const std::optional<std::size_t> position = positionOf(row);
    return position ? &m_entries[*position] : nullptr;
}

QStringList PhoneFileModel::names() const
{
    QStringList all;
    all.reserve(static_cast<qsizetype>(m_entries.size()));
    for (const PhoneEntry& each : m_entries) {
        all.append(each.name);
    }
    return all;
}

QStringList PhoneFileModel::selectedNames() const
{
    QStringList chosen;
    for (const PhoneEntry& each : selected()) {
        chosen.append(each.name);
    }
    return chosen;
}

std::vector<PhoneEntry> PhoneFileModel::selected() const
{
    std::vector<PhoneEntry> chosen;
    for (std::size_t i = 0; i < m_entries.size() && i < m_selected.size(); ++i) {
        if (m_selected[i] != 0) {
            chosen.push_back(m_entries[i]);
        }
    }
    return chosen;
}

quint64 PhoneFileModel::selectedBytes() const
{
    quint64 bytes = 0;
    for (const PhoneEntry& each : selected()) {
        bytes += each.directory ? 0 : each.size;
    }
    return bytes;
}

bool PhoneFileModel::selectionHasFolders() const
{
    return std::ranges::any_of(selected(), &PhoneEntry::directory);
}

TransferListModel::TransferListModel(QObject* parent) : QAbstractListModel(parent) {}

int TransferListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_jobs.size());
}

QVariant TransferListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_jobs.size())) {
        return {};
    }
    const TransferJob& job = m_jobs[static_cast<std::size_t>(index.row())];
    switch (role) {
    case JobIdRole:
        return static_cast<double>(job.id);
    case DirectionRole:
        return job.direction == TransferDirection::Push ? QStringLiteral("push") : QStringLiteral("pull");
    case NameRole:
    case Qt::DisplayRole:
        return job.name;
    case DoneRole:
        return job.done;
    case TotalRole:
        return job.total;
    case StateRole:
        return transferStateName(job.state);
    case MessageRole:
        return job.message;
    case ProgressRole:
        if (job.total > 0) {
            return std::clamp(job.done / job.total, 0.0, 1.0);
        }
        return job.state == TransferState::Done ? 1.0 : 0.0;
    case ActiveRole:
        return !job.finished();
    default:
        return {};
    }
}

QHash<int, QByteArray> TransferListModel::roleNames() const
{
    return {{JobIdRole, "jobId"},     {DirectionRole, "direction"}, {NameRole, "name"},
            {DoneRole, "done"},       {TotalRole, "total"},         {StateRole, "status"},
            {MessageRole, "message"}, {ProgressRole, "progress"},   {ActiveRole, "active"}};
}

void TransferListModel::reset(std::vector<TransferJob> jobs)
{
    beginResetModel();
    m_jobs = std::move(jobs);
    endResetModel();
}

void TransferListModel::upsert(const TransferJob& job)
{
    const auto found = std::ranges::find(m_jobs, job.id, &TransferJob::id);
    if (found != m_jobs.end()) {
        *found = job;
        const QModelIndex at = index(static_cast<int>(found - m_jobs.begin()));
        emit dataChanged(at, at);
        return;
    }
    beginInsertRows({}, 0, 0);
    m_jobs.insert(m_jobs.begin(), job);
    endInsertRows();
}

void TransferListModel::removeFinished()
{
    for (auto row = static_cast<int>(m_jobs.size()) - 1; row >= 0; --row) {
        if (m_jobs[static_cast<std::size_t>(row)].finished()) {
            beginRemoveRows({}, row, row);
            m_jobs.erase(m_jobs.begin() + row);
            endRemoveRows();
        }
    }
}

int TransferListModel::active() const
{
    return static_cast<int>(std::ranges::count_if(m_jobs, [](const TransferJob& job) { return !job.finished(); }));
}

PhoneFiles::PhoneFiles(adb::AdbClient adb, FileTransfers& transfers, Source source, std::filesystem::path dragFolder,
                       QObject* parent)
    : QObject(parent),
      m_backend(std::move(adb)),
      m_transfers(transfers),
      m_source(std::move(source)),
      m_dragRoot(std::move(dragFolder)),
      m_worker([this](const std::stop_token& stop) { work(stop); })
{
    m_dragRun = m_dragRoot / QStringLiteral("%1-%2-%3")
                                 .arg(QString::number(QCoreApplication::applicationPid()),
                                      QString::number(QDateTime::currentMSecsSinceEpoch()),
                                      QString::number(nextDragRun()))
                                 .toStdWString();
    cleanDragFolders();
    connect(&m_model, &PhoneFileModel::selectionChanged, this, &PhoneFiles::selectionChanged);
    connect(&m_model, &PhoneFileModel::filterChanged, this, &PhoneFiles::filterChanged);
    connect(&m_transfers, &FileTransfers::updated, this, &PhoneFiles::transferUpdated);
}

PhoneFiles::~PhoneFiles()
{
    m_worker.request_stop();
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

bool PhoneFiles::canGoUp() const
{
    return !m_serial.isEmpty() && m_folder != filesRoot();
}

bool PhoneFiles::canGoBack() const
{
    return !m_serial.isEmpty() && (!m_history.isEmpty() || canGoUp());
}

QStringList PhoneFiles::addressSuggestions(const QString& text)
{
    if (m_serial.isEmpty() || !online()) {
        return {};
    }
    const QStringList known = knownFoldersFor(text);
    return suggestPhoneFolders(text, known, 8);
}

QString PhoneFiles::problem() const
{
    if (m_serial.isEmpty()) {
        return {};
    }
    if (!m_availability.online) {
        return tr("Connect this phone with USB debugging or wireless debugging to see its files");
    }
    if (!m_listProblem.isEmpty()) {
        return tr("This folder could not be read: %1").arg(m_listProblem);
    }
    return {};
}

QString PhoneFiles::selectedName() const
{
    const std::vector<PhoneEntry> chosen = m_model.selected();
    return chosen.size() == 1 ? chosen.front().name : QString();
}

QString PhoneFiles::accessHint(FolderAccess access) const
{
    switch (access) {
    case FolderAccess::Blocked:
        return tr("This phone does not let adb read this folder. Some ROMs restrict Android/data and "
                  "Android/obb; the phone's own file manager can still open it.");
    case FolderAccess::Unknown:
    case FolderAccess::Allowed:
    case FolderAccess::Missing:
    case FolderAccess::Failed:
        break;
    }
    return {};
}

void PhoneFiles::rememberAccess(FolderAccess access)
{
    if (isProtectedFolder(m_folder) && m_source.rememberAccess) {
        m_source.rememberAccess(m_serial, m_folder, access);
    }
    m_alert = accessHint(access);
}

void PhoneFiles::recallAccess(const QString& folder)
{
    m_alert.clear();
    if (m_serial.isEmpty() || !m_source.knownAccess) {
        return;
    }
    m_alert = accessHint(m_source.knownAccess(m_serial, folder));
}

double PhoneFiles::dragDone() const
{
    double done = 0;
    for (const auto& each : m_dragDone) {
        done += each.second;
    }
    return done;
}

QUrl PhoneFiles::downloadsFolder() const
{
    return QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
}

void PhoneFiles::open(const QString& serial)
{
    if (serial != m_serial) {
        cancelDrag();
        m_serial = serial;
        const QString remembered = m_source.lastFolder ? m_source.lastFolder(serial) : QString();
        m_folder = remembered.isEmpty() ? filesRoot() : remembered;
        m_restoring = !remembered.isEmpty();
        m_restoreHops = 0;
        m_listProblem.clear();
        m_history.clear();
        m_knownFolders.clear();
        m_suggestTried.clear();
        ++m_generation;
        m_loading = false;
        m_relist = false;
        rememberKnownFolders();
        recallAccess(m_folder);
        m_model.reset(m_folder, {});
        m_transferModel.reset(serial.isEmpty() ? std::vector<TransferJob>() : m_transfers.jobs(serial));
        emit openedChanged();
        emit folderChanged();
        emit transfersChanged();
    }
    m_availability = serial.isEmpty() || !m_source.availability ? FilesAvailability{} : m_source.availability(serial);
    list(true);
    emit stateChanged();
}

void PhoneFiles::close()
{
    open({});
}

bool PhoneFiles::openFolder(const QString& path)
{
    return showFolder(path, true);
}

bool PhoneFiles::showFolder(const QString& folder, bool remember)
{
    if (m_serial.isEmpty()) {
        return false;
    }
    const std::optional<QString> clean = phoneFolder(folder);
    if (!clean) {
        emit notice(tr("That is not a folder on the phone: %1").arg(folder.trimmed()), QStringLiteral("warn"));
        return false;
    }
    if (remember && !m_folder.isEmpty() && m_folder != *clean) {
        if (m_history.isEmpty() || m_history.back() != m_folder) {
            m_history.append(m_folder);
        }
        constexpr qsizetype kMostHistory = 64;
        while (m_history.size() > kMostHistory) {
            m_history.removeFirst();
        }
    }
    m_restoring = false;
    m_restoreHops = 0;
    m_folder = *clean;
    m_listProblem.clear();
    rememberKnownFolders();
    recallAccess(m_folder);
    m_model.reset(m_folder, {});
    emit folderChanged();
    list(true);
    emit stateChanged();
    return true;
}

bool PhoneFiles::back()
{
    if (m_serial.isEmpty()) {
        return false;
    }
    while (!m_history.isEmpty()) {
        const QString target = m_history.takeLast();
        if (target != m_folder && phoneFolder(target)) {
            return showFolder(target, false);
        }
    }
    if (canGoUp()) {
        return showFolder(remoteParent(m_folder), false);
    }
    return false;
}

QStringList PhoneFiles::knownFoldersFor(const QString& text)
{
    if (m_serial.isEmpty() || !online()) {
        return m_knownFolders;
    }
    const PathSuggestionQuery query = pathSuggestionQuery(text);
    if (query.parent.isEmpty() || m_suggestTried.contains(query.parent)) {
        return m_knownFolders;
    }
    m_suggestTried.insert(query.parent);
    const QString serial = m_serial;
    const QString folder = query.parent;
    post([this, serial, folder] {
        [[maybe_unused]] const Activity looking("phone files: listing a folder for address suggestions");
        const adb::AdbResult<std::vector<adb::RemoteEntry>> result =
            m_backend.list(serial.toStdString(), folder.toStdString());
        QStringList children;
        if (result) {
            for (const adb::RemoteEntry& entry : *result) {
                if (entry.directory) {
                    children.append(remoteChild(folder, QString::fromStdString(entry.name)));
                }
            }
        }
        const bool ok = result.has_value();
        QMetaObject::invokeMethod(
            this, [this, serial, folder, ok, children = std::move(children)] {
                suggestionsListed(serial, folder, ok, children);
            },
            Qt::QueuedConnection);
    });
    return m_knownFolders;
}

void PhoneFiles::rememberKnownFolders()
{
    if (m_serial.isEmpty() || m_folder.isEmpty()) {
        return;
    }
    addKnownFolder(m_knownFolders, m_folder);
    QString path = m_folder;
    while (path != filesRoot()) {
        const QString parent = remoteParent(path);
        if (parent == path) {
            break;
        }
        addKnownFolder(m_knownFolders, parent);
        path = parent;
    }
}

void PhoneFiles::suggestionsListed(const QString& serial, const QString& folder, bool ok,
                                   const QStringList& children)
{
    if (serial.isEmpty() || serial != m_serial) {
        return;
    }
    bool changed = false;
    if (ok) {
        if (!m_knownFolders.contains(folder)) {
            addKnownFolder(m_knownFolders, folder);
            changed = true;
        }
        for (const QString& child : children) {
            if (!m_knownFolders.contains(child)) {
                addKnownFolder(m_knownFolders, child);
                changed = true;
            }
        }
    }
    if (changed) {
        emit suggestionsChanged();
    }
}

void PhoneFiles::enter(int row)
{
    const PhoneEntry* found = m_model.entry(row);
    if (found != nullptr && found->directory) {
        openFolder(remoteChild(m_folder, found->name));
    }
}

void PhoneFiles::up()
{
    if (canGoUp()) {
        openFolder(remoteParent(m_folder));
    }
}

void PhoneFiles::refresh()
{
    list(true);
}

void PhoneFiles::setFilter(const QString& text)
{
    m_model.setFilter(text);
}

void PhoneFiles::select(int row, int modifiers)
{
    m_model.select(row, Qt::KeyboardModifiers::fromInt(modifiers));
}

void PhoneFiles::selectAll()
{
    m_model.selectAll();
}

void PhoneFiles::clearSelection()
{
    m_model.clearSelection();
}

bool PhoneFiles::isSelected(int row) const
{
    return m_model.data(m_model.index(row), PhoneFileModel::SelectedRole).toBool();
}

QString PhoneFiles::nameProblem(const QString& name, const QString& current) const
{
    switch (checkName(name.trimmed(), m_model.names(), current)) {
    case NameProblem::None:
        return {};
    case NameProblem::Empty:
        return tr("Type a name");
    case NameProblem::Slash:
        return tr("A name cannot contain /");
    case NameProblem::Dots:
        return tr("This name is reserved");
    case NameProblem::TooLong:
        return tr("This name is too long");
    case NameProblem::Taken:
        return tr("Something with this name is already here");
    }
    return {};
}

bool PhoneFiles::makeFolder(const QString& name)
{
    const QString chosen = name.trimmed();
    if (!online() || !nameProblem(chosen).isEmpty()) {
        return false;
    }
    const std::string path = remoteChild(m_folder, chosen).toStdString();
    operate(
        [path](const AdbFileBackend& backend, const std::string& phone) {
            return backend.mkdirs(phone, std::vector<std::string>{path});
        },
        tr("Made the folder %1").arg(chosen),
        [chosen](const QString& detail) { return tr("Could not make the folder %1: %2").arg(chosen, detail); });
    return true;
}

bool PhoneFiles::rename(const QString& from, const QString& to)
{
    const QString chosen = to.trimmed();
    if (!online() || from.isEmpty()) {
        return false;
    }
    if (chosen == from) {
        return true;
    }
    if (!nameProblem(chosen, from).isEmpty()) {
        return false;
    }
    const std::string source = remoteChild(m_folder, from).toStdString();
    const std::string target = remoteChild(m_folder, chosen).toStdString();
    operate(
        [source, target](const AdbFileBackend& backend, const std::string& phone) {
            return backend.rename(phone, source, target);
        },
        tr("Renamed %1 to %2").arg(from, chosen),
        [from](const QString& detail) { return tr("Could not rename %1: %2").arg(from, detail); });
    return true;
}

QString PhoneFiles::selectedFolder() const
{
    const std::vector<PhoneEntry> chosen = m_model.selected();
    if (chosen.size() != 1 || !chosen.front().directory) {
        return {};
    }
    return remoteChild(m_folder, chosen.front().name);
}

QString PhoneFiles::clipboardText() const
{
    const int count = clipboardCount();
    if (count == 0) {
        return {};
    }
    return m_clipboardCut ? tr("%n item(s) to move", "", count) : tr("%n item(s) copied", "", count);
}

void PhoneFiles::copySelection(bool cut)
{
    const std::vector<PhoneEntry> chosen = m_model.selected();
    if (!online() || chosen.empty()) {
        return;
    }
    m_clipboard.clear();
    m_clipboardSerial = m_serial;
    m_clipboardCut = cut;
    for (const PhoneEntry& entry : chosen) {
        m_clipboard.append(remoteChild(m_folder, entry.name));
    }
    const auto count = static_cast<int>(m_clipboard.size());
    emit clipboardChanged();
    emit notice(cut ? tr("Cut %n item(s)", "", count) : tr("Copied %n item(s)", "", count),
                QStringLiteral("ok"));
}

void PhoneFiles::forgetClipboard()
{
    if (m_clipboard.isEmpty() && m_clipboardSerial.isEmpty()) {
        return;
    }
    m_clipboard.clear();
    m_clipboardSerial.clear();
    m_clipboardCut = false;
    emit clipboardChanged();
}

bool PhoneFiles::paste()
{
    return pasteInto(m_folder);
}

bool PhoneFiles::pasteInto(const QString& folder)
{
    return pasteFrom(*this, folder);
}

bool PhoneFiles::pasteFrom(PhoneFiles& source, const QString& folder)
{
    if (!online() || source.m_clipboard.isEmpty() || folder.isEmpty()) {
        return false;
    }
    if (source.m_clipboardSerial != m_serial) {
        emit notice(tr("Those files were copied on another phone"), QStringLiteral("warn"));
        return false;
    }
    // A cut is only over once the move worked; until then the paths stay on the clipboard so a
    // failure leaves something to retry. The clipboard belongs to the pane the copy was made in.
    const bool cut = source.m_clipboardCut;
    const QPointer<PhoneFiles> from(&source);
    auto done = [from, cut](bool ok) {
        if (!ok || !cut || from == nullptr) {
            return;
        }
        if (from->clipboardCount() > 0) {
            from->forgetClipboard();
        }
    };
    return carry(source.m_clipboard, folder, cut, std::move(done));
}

bool PhoneFiles::importFromPhones(const std::vector<PhoneImportItem>& items, bool cut,
                                  std::function<void(const QStringList&)> done, const QString& folder)
{
    if (!online() || items.empty()) {
        return false;
    }
    const std::optional<QString> destination = phoneFolder(folder.isEmpty() ? m_folder : folder);
    if (!destination) {
        return false;
    }
    if (m_importTotal > 0) {
        emit notice(tr("Another transfer between phones is still running"), QStringLiteral("warn"));
        return false;
    }
    std::vector<PhoneImportItem> unique;
    QStringList seen;
    for (const PhoneImportItem& item : items) {
        if (item.serial.isEmpty() || item.path.isEmpty()) {
            continue;
        }
        if (item.serial == m_serial) {
            emit notice(tr("Those files are already on this phone"), QStringLiteral("warn"));
            return false;
        }
        const std::optional<QString> clean = phoneFolder(item.path);
        if (!clean) {
            continue;
        }
        const QString key = item.serial + u'\n' + *clean;
        if (seen.contains(key)) {
            continue;
        }
        seen.append(key);
        unique.push_back(PhoneImportItem{.serial = item.serial, .path = *clean});
    }
    if (unique.empty()) {
        return false;
    }
    const std::filesystem::path root =
        m_dragRoot / QStringLiteral("import-%1-%2-%3")
                        .arg(QString::number(QCoreApplication::applicationPid()),
                             QString::number(QDateTime::currentMSecsSinceEpoch()),
                             QString::number(nextDragRun()))
                        .toStdWString();
    std::error_code error;
    std::filesystem::create_directories(root, error);
    if (error) {
        emit notice(tr("A temporary folder for the transfer could not be made"), QStringLiteral("bad"));
        return false;
    }
    m_importRoot = root;
    m_importSerial = m_serial;
    m_importFolder = *destination;
    m_importTotal = static_cast<int>(unique.size());
    m_importFailed = 0;
    m_importPendingDeletes = 0;
    m_importCut = cut;
    m_importDoneKeys.clear();
    m_importError.clear();
    m_importDone = std::move(done);
    m_imports.clear();
    for (std::size_t i = 0; i < unique.size(); ++i) {
        const PhoneImportItem& item = unique[i];
        const std::filesystem::path slot = root / std::to_wstring(i);
        const QString local = QString::fromStdWString(slot.wstring());
        const QString key = item.serial + u'\n' + item.path;
        const qint64 id = m_transfers.pull(item.serial, item.path, local, QStringLiteral("files-import"));
        m_imports[id] = ImportItem{.sourceSerial = item.serial,
                                   .sourcePath = item.path,
                                   .name = remoteName(item.path),
                                   .key = key,
                                   .stage = 0};
    }
    // A request refused at once finishes before its entry is in the map above; catch it up here.
    std::vector<qint64> ids;
    ids.reserve(m_imports.size());
    for (const auto& each : m_imports) {
        ids.push_back(each.first);
    }
    for (const qint64 id : ids) {
        if (const std::optional<TransferJob> job = m_transfers.job(id); job && job->finished()) {
            importUpdated(*job);
        }
    }
    return true;
}


bool PhoneFiles::carry(const QStringList& paths, const QString& folder, bool cut,
                       std::function<void(bool)> done)
{
    return carry(paths, folder, cut, std::move(done), Conflict::Ask);
}

bool PhoneFiles::carry(const QStringList& paths, const QString& folder, bool cut,
                       std::function<void(bool)> done, Conflict conflict)
{
    if (!online() || paths.isEmpty()) {
        return false;
    }
    for (const QString& path : paths) {
        if (remoteParent(path) == folder) {
            emit notice(tr("Those files are already in this folder"), QStringLiteral("warn"));
            return false;
        }
        // A folder carried into itself would ask the phone to move a tree while it is being read,
        // and what comes back is not worth explaining: refuse it here.
        if (folder == path || folder.startsWith(path + u'/')) {
            emit notice(tr("A folder cannot be put inside itself"), QStringLiteral("warn"));
            return false;
        }
    }
    // What the folder already holds decides whether the copy can start at once, so it is read first
    // rather than after the phone has refused: a refusal would leave half the items copied and one
    // unexplained "already exists".
    checkCarry(paths, folder, cut, std::move(done), conflict);
    return true;
}

void PhoneFiles::checkCarry(QStringList paths, const QString& folder, bool cut,
                            std::function<void(bool)> done, Conflict conflict)
{
    // Counted from here to the last byte: the folder has to be read before anything is written, and
    // a page that went idle in between would show the paste as finished while it had not started.
    ++m_busy;
    emit stateChanged();
    // A question that was never answered -- the dialog was dismissed with Escape -- belongs to work
    // this call replaces, so it is let go rather than waiting over the next paste.
    if (!m_conflict.paths.isEmpty()) {
        const std::function<void(bool)> earlier = std::move(m_conflict.done);
        m_conflict = PendingCarry{};
        if (earlier) {
            earlier(false);
        }
    }
    const QString serial = m_serial;
    post([this, paths = std::move(paths), folder, cut, done = std::move(done), conflict, serial]() mutable {
        [[maybe_unused]] const Activity looking("phone files: reading the folder a paste would land in");
        const adb::AdbResult<std::vector<adb::RemoteEntry>> listing =
            m_backend.list(serial.toStdString(), folder.toStdString());
        QStringList taken;
        if (listing) {
            taken.reserve(static_cast<qsizetype>(listing->size()));
            for (const adb::RemoteEntry& entry : *listing) {
                taken.append(QString::fromStdString(entry.name));
            }
        }
        QMetaObject::invokeMethod(
            this,
            [this, paths = std::move(paths), folder, cut, done = std::move(done), conflict,
             listed = listing.has_value(), taken = std::move(taken)]() mutable {
                carryChecked(std::move(paths), folder, cut, std::move(done), conflict, listed, taken);
            },
            Qt::QueuedConnection);
    });
}

void PhoneFiles::carryChecked(QStringList paths, const QString& folder, bool cut,
                              std::function<void(bool)> done, Conflict conflict, bool listed,
                              const QStringList& taken)
{
    QStringList targets;
    QStringList replace;
    QStringList names;
    QStringList assigned;
    targets.reserve(paths.size());
    for (const QString& path : paths) {
        const QString name = remoteName(path);
        QString target = remoteChild(folder, name);
        if (listed && taken.contains(name)) {
            names.append(name);
            if (conflict == Conflict::KeepBoth) {
                // A name of its own, worded the way a duplicate inside one folder is worded, so
                // "keep both" reads the same wherever it is asked for. A name with a dot keeps what
                // follows it as an extension; nothing else is worth a second round trip to find out.
                const bool directory = !name.contains(u'.');
                for (int number = 1;; ++number) {
                    const QString candidate = duplicateName(name, directory, tr("copy"), number);
                    if (taken.contains(candidate) || assigned.contains(candidate)) {
                        continue;
                    }
                    target = remoteChild(folder, candidate);
                    assigned.append(candidate);
                    break;
                }
            } else if (conflict == Conflict::Replace) {
                replace.append(target);
            }
        }
        targets.append(target);
    }
    if (!names.isEmpty() && conflict == Conflict::Ask) {
        // Held rather than lost: the dialog names what is in the way, and the answer carries on from
        // here with the same paths. Nothing is in flight, so the page stops looking busy while the
        // question stands.
        m_busy = std::max(0, m_busy - 1);
        emit stateChanged();
        m_conflict = PendingCarry{.paths = std::move(paths),
                                  .names = names,
                                  .folder = folder,
                                  .cut = cut,
                                  .done = std::move(done)};
        emit conflictAsked();
        return;
    }
    // The check is over; the copy counts itself from here.
    m_busy = std::max(0, m_busy - 1);
    emit stateChanged();
    startCarry(paths, targets, cut, replace, std::move(done));
}

void PhoneFiles::startCarry(const QStringList& paths, const QStringList& targets, bool cut,
                            const QStringList& replace, std::function<void(bool)> done)
{
    std::vector<std::string> sources;
    std::vector<std::string> dests;
    std::vector<std::string> clears;
    sources.reserve(static_cast<std::size_t>(paths.size()));
    dests.reserve(static_cast<std::size_t>(targets.size()));
    clears.reserve(static_cast<std::size_t>(replace.size()));
    for (const QString& path : paths) {
        sources.push_back(path.toStdString());
    }
    for (const QString& target : targets) {
        dests.push_back(target.toStdString());
    }
    for (const QString& target : replace) {
        clears.push_back(target.toStdString());
    }
    const auto count = static_cast<int>(sources.size());
    operate(
        [sources, dests, clears, cut](const AdbFileBackend& backend, const std::string& phone) {
            // Replacing means the name goes first: `cp -a` into a folder that still holds it would
            // copy the source inside instead of over it.
            if (!clears.empty()) {
                adb::AdbResult<void> removed = backend.remove(phone, clears);
                if (!removed) {
                    return removed;
                }
            }
            return cut ? backend.move(phone, sources, dests) : backend.copy(phone, sources, dests);
        },
        cut ? tr("Moved %n item(s)", "", count) : tr("Pasted %n item(s)", "", count),
        [](const QString& detail) { return tr("Could not paste: %1").arg(detail); }, std::move(done));
}

void PhoneFiles::answerConflict(int choice)
{
    if (m_conflict.names.isEmpty()) {
        return;
    }
    const PendingCarry held = std::move(m_conflict);
    m_conflict = PendingCarry{};
    if (choice != 1 && choice != 2) {
        emit notice(tr("Nothing was pasted"), QStringLiteral("warn"));
        if (held.done) {
            held.done(false);
        }
        return;
    }
    // The folder is read again: it may have changed while the question was on screen, and the answer
    // is about what is there now.
    checkCarry(held.paths, held.folder, held.cut, held.done,
               choice == 1 ? Conflict::Replace : Conflict::KeepBoth);
}

QString PhoneFiles::conflictNames() const
{
    constexpr int kShown = 4;
    if (m_conflict.names.size() <= kShown) {
        return m_conflict.names.join(QStringLiteral(", "));
    }
    const QString head = m_conflict.names.mid(0, kShown).join(QStringLiteral(", "));
    return tr("%1 and %2 more")
        .arg(head, QString::number(m_conflict.names.size() - kShown));
}


QStringList PhoneFiles::selectedPaths() const
{
    const std::vector<PhoneEntry> chosen = m_model.selected();
    QStringList paths;
    paths.reserve(static_cast<qsizetype>(chosen.size()));
    for (const PhoneEntry& entry : chosen) {
        paths.append(remoteChild(m_folder, entry.name));
    }
    return paths;
}

QString PhoneFiles::rowPath(int row) const
{
    const PhoneEntry* const entry = m_model.entry(row);
    return entry != nullptr ? remoteChild(m_folder, entry->name) : QString();
}

bool PhoneFiles::rowIsFolder(int row) const
{
    const PhoneEntry* const entry = m_model.entry(row);
    return entry != nullptr && entry->directory;
}

bool PhoneFiles::receive(const QStringList& paths, bool cut)
{
    return carryInto(paths, m_folder, cut);
}

bool PhoneFiles::receive(const QStringList& paths, bool cut, std::function<void(bool)> done)
{
    return carryInto(paths, m_folder, cut, std::move(done));
}

bool PhoneFiles::sendSelectedTo(const QString& folder, bool cut)
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        emit notice(tr("Nothing is selected"), QStringLiteral("warn"));
        return false;
    }
    return carryInto(paths, folder, cut);
}

bool PhoneFiles::carryInto(const QStringList& paths, const QString& folder, bool cut)
{
    return carry(paths, folder, cut);
}

bool PhoneFiles::carryInto(const QStringList& paths, const QString& folder, bool cut,
                           std::function<void(bool)> done)
{
    return carry(paths, folder, cut, std::move(done));
}

bool PhoneFiles::duplicateInto(const QStringList& paths, std::function<void(bool)> done)
{
    if (!online() || paths.isEmpty()) {
        return false;
    }
    QStringList taken = m_model.names();
    std::vector<std::string> sources;
    std::vector<std::string> targets;
    sources.reserve(static_cast<std::size_t>(paths.size()));
    targets.reserve(static_cast<std::size_t>(paths.size()));
    for (const QString& path : paths) {
        const QString name = remoteName(path);
        bool directory = false;
        for (const PhoneEntry& entry : m_model.entries()) {
            if (entry.name == name) {
                directory = entry.directory;
                break;
            }
        }
        QString unique;
        for (int number = 1;; ++number) {
            unique = duplicateName(name, directory, tr("copy"), number);
            if (!taken.contains(unique)) {
                break;
            }
        }
        taken.append(unique);
        sources.push_back(path.toStdString());
        targets.push_back(remoteChild(m_folder, unique).toStdString());
    }
    const auto count = static_cast<int>(sources.size());
    operate(
        [sources, targets](const AdbFileBackend& backend, const std::string& phone) {
            return backend.copy(phone, sources, targets);
        },
        tr("Copied %n item(s)", "", count), [](const QString& detail) { return tr("Could not copy: %1").arg(detail); },
        std::move(done));
    return true;
}

bool PhoneFiles::removeSelected()
{
    const QStringList names = m_model.selectedNames();
    if (!online() || names.isEmpty()) {
        return false;
    }
    std::vector<std::string> paths;
    paths.reserve(static_cast<std::size_t>(names.size()));
    for (const QString& name : names) {
        paths.push_back(remoteChild(m_folder, name).toStdString());
    }
    const auto count = static_cast<int>(names.size());
    operate(
        [paths](const AdbFileBackend& backend, const std::string& phone) {
            return backend.remove(phone, paths);
        },
        tr("Deleted %n item(s)", "", count),
        [](const QString& detail) { return tr("Could not delete: %1").arg(detail); });
    return true;
}

int PhoneFiles::upload(const QList<QUrl>& urls)
{
    if (!online()) {
        emit notice(tr("This phone is not connected"), QStringLiteral("bad"));
        return 0;
    }
    int queued = 0;
    for (const QUrl& url : urls) {
        if (!url.isLocalFile() || !QFileInfo::exists(url.toLocalFile())) {
            continue;
        }
        m_transfers.push(m_serial, url.toLocalFile(), m_folder, filesTag());
        ++queued;
    }
    if (queued == 0) {
        emit notice(tr("Only files and folders on this computer can be uploaded"), QStringLiteral("warn"));
    }
    return queued;
}

int PhoneFiles::pasteFromSystemClipboard()
{
    const QList<QUrl> files = ClipboardFiles::take();
    if (files.isEmpty()) {
        emit notice(tr("The clipboard holds no file or picture to copy here"), QStringLiteral("warn"));
        return 0;
    }
    return upload(files);
}

int PhoneFiles::downloadSelected(const QUrl& folder)
{
    const QString local = folder.isLocalFile() ? folder.toLocalFile() : QString();
    const std::vector<PhoneEntry> chosen = m_model.selected();
    if (!online() || local.isEmpty() || chosen.empty()) {
        return 0;
    }
    for (const PhoneEntry& each : chosen) {
        m_transfers.pull(m_serial, remoteChild(m_folder, each.name), local, filesTag());
    }
    const auto count = static_cast<int>(chosen.size());
    emit notice(tr("Downloading %n item(s) to %1", "", count).arg(QDir::toNativeSeparators(local)),
                QStringLiteral("info"));
    return count;
}

QString PhoneFiles::prepareDrag()
{
    const std::vector<PhoneEntry> chosen = m_model.selected();
    if (!online()) {
        return tr("This phone is not connected");
    }
    if (chosen.empty()) {
        return tr("Select the files to drag out first");
    }
    // Folders drag out too. The 200 MB cap only budgets the regular files, because a folder's own
    // listed size is not the size of its contents.
    quint64 bytes = 0;
    for (const PhoneEntry& each : chosen) {
        if (!each.directory) {
            bytes += static_cast<quint64>(each.size);
        }
    }
    if (bytes > static_cast<quint64>(kDragLimit)) {
        return tr("Files over 200 MB in total cannot be dragged out. Use Download to… instead");
    }
    cancelDrag();
    const std::filesystem::path folder = m_dragRun / std::to_wstring(++m_dragNumber);
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error) {
        return tr("A temporary folder for dragging could not be made");
    }
    const QString local = QString::fromStdWString(folder.wstring());
    m_dragFolder = folder;
    m_dragPaths.clear();
    for (const PhoneEntry& each : chosen) {
        m_dragPaths.append(remoteChild(m_folder, each.name));
    }
    m_dragTotal = static_cast<double>(bytes);
    m_dragPhase = kDragPreparing;
    for (const PhoneEntry& each : chosen) {
        const qint64 id = m_transfers.pull(m_serial, remoteChild(m_folder, each.name), local, dragTag());
        m_dragOrder.push_back(id);
        m_dragDone[id] = 0;
    }
    emit dragChanged();
    for (const qint64 id : std::vector<qint64>(m_dragOrder)) {
        if (const std::optional<TransferJob> job = m_transfers.job(id); job && job->finished()) {
            dragUpdated(*job);
        }
    }
    return {};
}

bool PhoneFiles::dragMatchesSelection() const
{
    const std::vector<PhoneEntry> chosen = m_model.selected();
    if (chosen.empty() || chosen.size() != static_cast<std::size_t>(m_dragPaths.size())) {
        return false;
    }
    for (std::size_t at = 0; at < chosen.size(); ++at) {
        if (m_dragPaths[static_cast<qsizetype>(at)] != remoteChild(m_folder, chosen[at].name)) {
            return false;
        }
    }
    return true;
}

void PhoneFiles::cancelDrag()
{    if (m_dragPhase == kDragIdle && m_dragOrder.empty()) {
        return;
    }
    const std::vector<qint64> jobs = m_dragOrder;
    const std::map<qint64, QString> done = m_dragFiles;
    resetDrag();
    emit dragChanged();
    for (const qint64 id : jobs) {
        if (!done.contains(id)) {
            m_transfers.cancel(id);
        }
    }
}

void PhoneFiles::finishDrag()
{
    resetDrag();
    emit dragChanged();
}

void PhoneFiles::cancelTransfer(double id)
{
    m_transfers.cancel(static_cast<qint64>(id));
}

void PhoneFiles::clearTransfers()
{
    m_transfers.clearFinished(m_serial);
    m_transferModel.removeFinished();
    emit transfersChanged();
}

QString PhoneFiles::sizeText(double bytes) const
{
    return fileSizeText(bytes > 0 ? static_cast<quint64>(bytes) : 0);
}

void PhoneFiles::refreshAvailability()
{
    if (m_serial.isEmpty() || !m_source.availability) {
        return;
    }
    const FilesAvailability now = m_source.availability(m_serial);
    if (now.name == m_availability.name && now.online == m_availability.online) {
        return;
    }
    const bool cameOnline = now.online && !m_availability.online;
    m_availability = now;
    if (cameOnline) {
        list(true);
    } else if (!now.online) {
        m_loading = false;
    }
    emit stateChanged();
}

void PhoneFiles::post(std::function<void()> task)
{
    {
        const std::lock_guard lock(m_mutex);
        m_tasks.push_back(std::move(task));
    }
    m_wake.notify_one();
}

void PhoneFiles::work(const std::stop_token& stop)
{
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock lock(m_mutex);
            if (!m_wake.wait(lock, stop, [this] { return !m_tasks.empty(); })) {
                return;
            }
            task = std::move(m_tasks.front());
            m_tasks.pop_front();
        }
        task();
    }
}

void PhoneFiles::list(bool force)
{
    if (!online()) {
        m_loading = false;
        return;
    }
    if (m_loading && !force) {
        m_relist = true;
        return;
    }
    m_loading = true;
    m_relist = false;
    const quint64 generation = ++m_generation;
    const QString serial = m_serial;
    const QString folder = m_folder;
    post([this, generation, serial, folder] {
        const auto read = [&] {
            [[maybe_unused]] const Activity reading("phone files: reading a folder");
            return m_backend.list(serial.toStdString(), folder.toStdString());
        };
        adb::AdbResult<std::vector<adb::RemoteEntry>> result = read();
        QMetaObject::invokeMethod(
            this, [this, generation, result = std::move(result)]() mutable { listed(generation, std::move(result)); },
            Qt::QueuedConnection);
    });
    emit stateChanged();
}

void PhoneFiles::listed(quint64 generation, adb::AdbResult<std::vector<adb::RemoteEntry>> result)
{
    if (generation != m_generation) {
        return;
    }
    m_loading = false;
    if (result) {
        std::vector<PhoneEntry> entries;
        entries.reserve(result->size());
        for (const adb::RemoteEntry& remote : *result) {
            entries.push_back(entryOf(remote));
        }
        const QStringList chosen = m_model.folder() == m_folder ? m_model.selectedNames() : QStringList();
        m_model.reset(m_folder, std::move(entries));
        if (!chosen.isEmpty()) {
            m_model.selectNames(chosen);
        }
        // Everything listed from now on can be offered by the address field later.
        bool knownChanged = false;
        for (const PhoneEntry& entry : m_model.entries()) {
            if (!entry.directory) {
                continue;
            }
            const QString child = remoteChild(m_folder, entry.name);
            if (!m_knownFolders.contains(child)) {
                addKnownFolder(m_knownFolders, child);
                knownChanged = true;
            }
        }
        if (knownChanged) {
            emit suggestionsChanged();
        }
        m_listProblem.clear();
        m_restoring = false;
        m_restoreHops = 0;
        rememberAccess(FolderAccess::Allowed);
        if (m_source.rememberFolder) {
            m_source.rememberFolder(m_serial, m_folder);
        }
    } else if (m_restoring && m_restoreHops < kMostRestoreHops) {
        // The folder we came back to has gone: climb until one still exists, and say so once.
        const QString parent = restoreFallback(m_folder, filesRoot());
        ++m_restoreHops;
        if (parent == m_folder) {
            m_restoring = false;
            m_listProblem = QString::fromStdString(result.error().message);
            rememberAccess(classifyListing(m_folder, false, m_listProblem));
            m_model.reset(m_folder, {});
        } else {
            m_folder = parent;
            rememberKnownFolders();
            m_model.reset(m_folder, {});
            m_listProblem.clear();
            recallAccess(m_folder);
            emit folderChanged();
            if (m_restoreHops == 1) {
                emit notice(tr("Folder no longer exists"), QStringLiteral("warn"));
            }
            emit stateChanged();
            list(true);
            return;
        }
    } else {
        m_restoring = false;
        m_listProblem = QString::fromStdString(result.error().message);
        rememberAccess(classifyListing(m_folder, false, m_listProblem));
        m_model.reset(m_folder, {});
    }
    emit stateChanged();
    if (m_relist) {
        m_relist = false;
        list(false);
    }
}

void PhoneFiles::operate(std::function<adb::AdbResult<void>(const AdbFileBackend&, const std::string&)> operation,
                         const QString& success, std::function<QString(const QString&)> failure,
                         std::function<void(bool)> done)
{
    ++m_busy;
    emit stateChanged();
    const QString serial = m_serial;
    const QString folder = m_folder;
    post([this, serial, folder, operation = std::move(operation), success, failure = std::move(failure),
          done = std::move(done)] {
        const adb::AdbResult<void> result = operation(m_backend, serial.toStdString());
        const bool ok = result.has_value();
        const QString detail = ok ? QString() : QString::fromStdString(result.error().message);
        const QString text = ok ? success : failure(detail);
        // A refusal inside Android/data or Android/obb is the ROM's doing rather than the file's, and
        // it is the same verdict a refused listing uses: the folder is remembered as blocked, so the
        // banner that explains it comes up instead of one toast that scrolls away.
        const bool refused = !ok && closedAfterWrite(folder, detail);
        QMetaObject::invokeMethod(
            this, [this, serial, ok, text, refused, done] { operated(serial, ok, text, refused, done); },
            Qt::QueuedConnection);
    });
}

void PhoneFiles::operated(const QString& serial, bool ok, const QString& text, bool refused,
                          const std::function<void(bool)>& done)
{
    m_busy = std::max(0, m_busy - 1);
    if (serial == m_serial && !m_serial.isEmpty()) {
        emit notice(text, ok ? QStringLiteral("ok") : QStringLiteral("bad"));
        if (refused) {
            rememberAccess(FolderAccess::Blocked);
        }
        list(false);
    }
    if (done) {
        done(ok);
    }
    emit stateChanged();
}

void PhoneFiles::transferUpdated(const QVariantMap& update)
{
    const std::optional<TransferJob> job = m_transfers.job(update.value(QStringLiteral("id")).toLongLong());
    if (!job) {
        return;
    }
    dragUpdated(*job);
    importUpdated(*job);
    if (m_serial.isEmpty() || job->serial != m_serial) {
        return;
    }
    m_transferModel.upsert(*job);
    emit transfersChanged();
    if (job->state == TransferState::Done && job->direction == TransferDirection::Push &&
        remoteParent(job->remote) == m_folder) {
        list(false);
    }
    if (job->state == TransferState::Failed && job->tag == filesTag()) {
        const QString folder = remoteParent(job->remote);
        if (job->direction == TransferDirection::Push && closedAfterWrite(folder, job->message)) {
            // One refused file is as good a reason as a refused listing to say what is going on and
            // to remember it: the next listing of that folder then comes with the banner already up.
            if (folder == m_folder) {
                rememberAccess(FolderAccess::Blocked);
            } else if (m_source.rememberAccess) {
                m_source.rememberAccess(m_serial, folder, FolderAccess::Blocked);
            }
            emit notice(tr("This phone does not let adb write %1. Some ROMs restrict Android/data and "
                           "Android/obb; the phone's own file manager can still open it.")
                            .arg(job->name),
                        QStringLiteral("bad"));
            return;
        }
        emit notice(job->direction == TransferDirection::Push
                        ? tr("Could not upload %1: %2").arg(job->name, job->message)
                        : tr("Could not download %1: %2").arg(job->name, job->message),
                    QStringLiteral("bad"));
    }
}

void PhoneFiles::importUpdated(const TransferJob& job)
{
    const auto found = m_imports.find(job.id);
    if (found == m_imports.end()) {
        return;
    }
    ImportItem item = found->second;
    if (job.state == TransferState::Failed || job.state == TransferState::Cancelled) {
        m_imports.erase(found);
        ++m_importFailed;
        if (m_importError.isEmpty() && job.state == TransferState::Failed) {
            m_importError = job.message;
        }
        finishImportIfDone();
        return;
    }
    if (job.state != TransferState::Done) {
        return;
    }
    if (item.stage == 0) {
        const QString local = job.local;
        m_imports.erase(found);
        if (local.isEmpty()) {
            ++m_importFailed;
            if (m_importError.isEmpty()) {
                m_importError = tr("The file could not be copied from the other phone");
            }
            finishImportIfDone();
            return;
        }
        item.local = local;
        item.stage = 1;
        const qint64 pushId = m_transfers.push(m_importSerial, local, m_importFolder, QStringLiteral("files-import"));
        m_imports[pushId] = item;
        if (const std::optional<TransferJob> pushJob = m_transfers.job(pushId); pushJob && pushJob->finished()) {
            importUpdated(*pushJob);
        }
        return;
    }
    if (item.stage == 1) {
        if (m_importCut) {
            // The entry stays until the source is gone, so a batch is never called finished while a
            // move still has something to delete.
            found->second.stage = 2;
            ++m_importPendingDeletes;
            const QString sourceSerial = item.sourceSerial;
            const QString sourcePath = item.sourcePath;
            const QString key = item.key;
            post([this, sourceSerial, sourcePath, key] {
                [[maybe_unused]] const Activity removing("phone files: removing a moved file from the other phone");
                const adb::AdbResult<void> removed =
                    m_backend.remove(sourceSerial.toStdString(), std::vector<std::string>{sourcePath.toStdString()});
                const bool ok = removed.has_value();
                QMetaObject::invokeMethod(
                    this, [this, key, ok] { importSourceRemoved(key, ok); }, Qt::QueuedConnection);
            });
            return;
        }
        m_imports.erase(found);
        m_importDoneKeys.append(item.key);
        finishImportIfDone();
        return;
    }
}

void PhoneFiles::importSourceRemoved(const QString& key, bool ok)
{
    const auto found =
        std::ranges::find_if(m_imports, [&key](const auto& entry) { return entry.second.key == key; });
    if (found == m_imports.end()) {
        return;
    }
    m_imports.erase(found);
    m_importPendingDeletes = std::max(0, m_importPendingDeletes - 1);
    if (ok) {
        m_importDoneKeys.append(key);
    } else {
        ++m_importFailed;
        if (m_importError.isEmpty()) {
            m_importError = tr("The original could not be removed from the other phone");
        }
    }
    finishImportIfDone();
}

void PhoneFiles::finishImportIfDone()
{
    if (!m_imports.empty() || m_importPendingDeletes > 0 || m_importTotal <= 0) {
        return;
    }
    if (!m_importRoot.empty()) {
        std::error_code error;
        std::filesystem::remove_all(m_importRoot, error);
        m_importRoot.clear();
    }
    const int total = m_importTotal;
    const int failed = m_importFailed;
    const QString errorText = m_importError;
    const QStringList landed = m_importDoneKeys;
    const bool cut = m_importCut;
    const QString importSerial = m_importSerial;
    std::function<void(const QStringList&)> done = std::move(m_importDone);
    m_importTotal = 0;
    m_importFailed = 0;
    m_importPendingDeletes = 0;
    m_importCut = false;
    m_importDoneKeys.clear();
    m_importError.clear();
    m_importDone = {};
    m_importSerial.clear();
    m_importFolder.clear();
    if (failed == 0) {
        const auto count = static_cast<int>(landed.size());
        emit notice(cut ? tr("Moved %n item(s) from the other phone", "", count)
                        : tr("Copied %n item(s) from the other phone", "", count),
                    QStringLiteral("ok"));
    } else if (!errorText.isEmpty()) {
        emit notice(tr("Could not transfer %1 of %2 items: %3").arg(failed).arg(total).arg(errorText),
                    QStringLiteral("bad"));
    } else {
        emit notice(tr("Could not transfer %1 of %2 items").arg(failed).arg(total), QStringLiteral("bad"));
    }
    if (!importSerial.isEmpty() && importSerial == m_serial) {
        list(false);
    }
    emit stateChanged();
    if (done) {
        done(landed);
    }
}

void PhoneFiles::dragUpdated(const TransferJob& job)
{
    const auto found = m_dragDone.find(job.id);
    if (found == m_dragDone.end() || m_dragPhase != kDragPreparing) {
        return;
    }
    found->second = job.done;
    if (job.state == TransferState::Failed || job.state == TransferState::Cancelled) {
        const bool failed = job.state == TransferState::Failed;
        const QString name = job.name;
        const QString message = job.message;
        cancelDrag();
        if (failed) {
            emit notice(tr("Could not prepare %1 for dragging: %2").arg(name, message), QStringLiteral("bad"));
        }
        return;
    }
    if (job.state == TransferState::Done) {
        m_dragFiles[job.id] = job.local;
    }
    if (m_dragFiles.size() == m_dragOrder.size()) {
        m_dragUrls.clear();
        for (const qint64 id : m_dragOrder) {
            m_dragUrls.append(QUrl::fromLocalFile(m_dragFiles[id]).toString());
        }
        m_dragPhase = kDragReady;
    }
    emit dragChanged();
}

void PhoneFiles::resetDrag()
{
    m_dragPhase = kDragIdle;
    m_dragOrder.clear();
    m_dragDone.clear();
    m_dragFiles.clear();
    m_dragTotal = 0;
    m_dragUrls.clear();
    m_dragPaths.clear();
    m_dragFolder.clear();
}

void PhoneFiles::discardDragCopies()
{
    if (m_dragFolder.empty() && m_dragPhase == kDragIdle) {
        return;
    }
    if (!m_dragFolder.empty()) {
        std::error_code error;
        std::filesystem::remove_all(m_dragFolder, error);
    }
    resetDrag();
    emit dragChanged();
}

void PhoneFiles::cleanDragFolders() const
{
    std::error_code error;
    if (m_dragRoot.empty() || !std::filesystem::is_directory(m_dragRoot, error)) {
        return;
    }
    const auto now = std::filesystem::file_time_type::clock::now();
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(m_dragRoot, error)) {
        std::error_code stale;
        const std::filesystem::file_time_type written = entry.last_write_time(stale);
        if (!stale && now - written > kStaleDragFolders) {
            std::filesystem::remove_all(entry.path(), stale);
        }
    }
}

}

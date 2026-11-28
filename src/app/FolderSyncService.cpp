#include "FolderSyncService.h"

#include "AppSettings.h"
#include "FolderSyncAdb.h"
#include "FolderSyncBatch.h"
#include "FolderSyncLock.h"
#include "FolderSyncPlan.h"
#include "FolderSyncScan.h"
#include "FolderSyncState.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJSEngine>
#include <QUuid>

#include <algorithm>
#include <optional>
#include <system_error>

namespace gs::app {

namespace {

constexpr int kMostReportRowsForUi = 200;

// What the shell says when `test -d` was told to fail with its own code. Comparing the number rather
// than the device's own wording keeps the reading the same on every phone.
constexpr auto kNoTrashExit = "shell exited with 3";

QString text(const std::filesystem::path& path)
{
    return QString::fromStdWString(path.wstring());
}

// adb's listing, in the shape the scanner expects. The mode keeps only the permission bits: the file
// type is already known from `directory`, and a chmod with type bits in it would be refused.
SyncListing listRemoteFolder(const adb::AdbClient& adb, const QString& serial, const QString& folder)
{
    SyncListing listing;
    const adb::AdbResult<std::vector<adb::RemoteEntry>> listed =
        adb.list(serial.toStdString(), folder.toStdString());
    if (!listed) {
        listing.problem = QStringLiteral("cannot list %1: %2")
                              .arg(folder, QString::fromStdString(listed.error().message).trimmed());
        return listing;
    }
    listing.entries.reserve(listed->size());
    for (const adb::RemoteEntry& entry : *listed) {
        SyncEntry each;
        each.directory = entry.directory;
        each.size = static_cast<std::int64_t>(entry.size);
        each.mtime = entry.modifiedSeconds;
        each.mode = static_cast<std::int32_t>(entry.mode & 07777u);
        listing.entries.push_back({QString::fromStdString(entry.name), each});
    }
    return listing;
}

// The same spelling the run uses for a path under the pair's root.
QString remoteOf(const QString& root, const QString& rel)
{
    return rel.isEmpty() ? root : root + u'/' + rel;
}

const SyncEntry* findEntry(const SyncTree& tree, const QString& rel)
{
    const auto it = tree.find(rel);
    return it == tree.end() ? nullptr : &it->second;
}

QVariantMap countsVariant(const SyncCounts& counts)
{
    QVariantMap out;
    out.insert(QStringLiteral("addedUp"), counts.addedUp);
    out.insert(QStringLiteral("addedDown"), counts.addedDown);
    out.insert(QStringLiteral("updatedUp"), counts.updatedUp);
    out.insert(QStringLiteral("updatedDown"), counts.updatedDown);
    out.insert(QStringLiteral("deletedLocal"), counts.deletedLocal);
    out.insert(QStringLiteral("deletedRemote"), counts.deletedRemote);
    out.insert(QStringLiteral("conflicts"), counts.conflicts);
    out.insert(QStringLiteral("locked"), counts.locked);
    out.insert(QStringLiteral("failed"), counts.failed);
    out.insert(QStringLiteral("skipped"), counts.skipped);
    return out;
}

// Only what the page draws: the rest of a two-thousand-line report would only slow the list down.
QVariantMap reportVariant(const SyncReport& report)
{
    QVariantMap out;
    out.insert(QStringLiteral("pairId"), report.pairId);
    out.insert(QStringLiteral("pairName"), report.pairName);
    // The same name saveSyncReport gave the file, so the page can say which run of the history it is
    // showing without the service having to remember.
    out.insert(QStringLiteral("name"), syncReportFileName(report.pairId, report.startedAt));
    out.insert(QStringLiteral("startedAt"), static_cast<qint64>(report.startedAt));
    out.insert(QStringLiteral("finishedAt"), static_cast<qint64>(report.finishedAt));
    out.insert(QStringLiteral("counts"), countsVariant(report.counts));
    out.insert(QStringLiteral("truncated"), report.truncated);
    out.insert(QStringLiteral("problem"), report.problem);
    // Only the runs that swept the phone's trash carry these; an ordinary run leaves both empty and
    // the page shows no line about them. Handed over as a plain list so the page counts it without
    // depending on how a QStringList happens to map into QML.
    QVariantList trashedDays;
    trashedDays.reserve(report.trashedDays.size());
    for (const QString& day : report.trashedDays) {
        trashedDays.append(day);
    }
    out.insert(QStringLiteral("trashedDays"), trashedDays);
    out.insert(QStringLiteral("trashProblem"), report.trashProblem);
    const int kept = std::min<int>(static_cast<int>(report.items.size()), kMostReportRowsForUi);
    QVariantList items;
    items.reserve(static_cast<qsizetype>(kept));
    for (int index = 0; index < kept; ++index) {
        const SyncRunItem& item = report.items[static_cast<std::size_t>(index)];
        QVariantMap one;
        one.insert(QStringLiteral("rel"), item.rel);
        one.insert(QStringLiteral("action"), syncActionName(item.action));
        one.insert(QStringLiteral("reason"), syncReasonName(item.reason));
        one.insert(QStringLiteral("outcome"), syncOutcomeName(item.outcome));
        one.insert(QStringLiteral("detail"), item.detail);
        one.insert(QStringLiteral("attributeSkipped"), item.attributeSkipped);
        items.append(one);
    }
    out.insert(QStringLiteral("items"), items);
    out.insert(QStringLiteral("dropped"), static_cast<int>(report.items.size()) - kept);
    return out;
}

}

FolderSyncService::FolderSyncService(QObject* parent)
    : QObject(parent)
    , m_adb(adb::AdbClient::portFromSetting(qEnvironmentVariable("ANDROID_ADB_SERVER_PORT").toStdString()))
    , m_data(dataDirectory())
{
    s_instance = this;
    reload();
    m_worker = std::jthread([this](std::stop_token alive) { work(alive); });
}

FolderSyncService::~FolderSyncService()
{
    m_worker.request_stop();
    {
        std::lock_guard lock(m_mutex);
        m_stop.request_stop();
    }
    m_wake.notify_all();
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

std::filesystem::path FolderSyncService::configFile() const
{
    return m_data / L"folder-sync.json";
}

std::filesystem::path FolderSyncService::stateFile(const QString& pairId) const
{
    return m_data / L"folder-sync" / syncStateFileName(pairId).toStdWString();
}

std::filesystem::path FolderSyncService::logFolder() const
{
    return m_data / L"folder-sync" / L"logs";
}

void FolderSyncService::reload()
{
    QString problem;
    FolderSyncConfig config = loadFolderSyncConfig(configFile(), &problem);
    {
        std::lock_guard lock(m_mutex);
        m_config = std::move(config);
        m_problem = problem;
    }
    emit problemChanged();
    emit pairsChanged();
}

QVariantList FolderSyncService::pairs() const
{
    std::lock_guard lock(m_mutex);
    QVariantList out;
    out.reserve(static_cast<qsizetype>(m_config.pairs.size()));
    for (const SyncPair& pair : m_config.pairs) {
        QVariantMap one;
        one.insert(QStringLiteral("id"), pair.id);
        one.insert(QStringLiteral("name"), pair.name);
        one.insert(QStringLiteral("serial"), pair.serial);
        one.insert(QStringLiteral("local"), pair.local);
        one.insert(QStringLiteral("remote"), pair.remote);
        one.insert(QStringLiteral("direction"), syncDirectionName(pair.direction));
        one.insert(QStringLiteral("enabled"), pair.enabled);
        one.insert(QStringLiteral("preserveAttributes"), pair.preserveAttributes);
        one.insert(QStringLiteral("deletePolicy"), syncDeletePolicyName(pair.deletePolicy));
        one.insert(QStringLiteral("lastRunAt"), static_cast<qint64>(pair.lastRunAt));
        out.append(one);
    }
    return out;
}

QString FolderSyncService::problem() const
{
    std::lock_guard lock(m_mutex);
    return m_problem;
}

bool FolderSyncService::running() const
{
    std::lock_guard lock(m_mutex);
    return !m_runningId.isEmpty();
}

QString FolderSyncService::runningId() const
{
    std::lock_guard lock(m_mutex);
    return m_runningId;
}

QString FolderSyncService::runningName() const
{
    std::lock_guard lock(m_mutex);
    if (m_runningId.isEmpty()) {
        return {};
    }
    for (const SyncPair& pair : m_config.pairs) {
        if (pair.id == m_runningId) {
            return pair.name;
        }
    }
    return m_runningId;
}

int FolderSyncService::queued() const
{
    std::lock_guard lock(m_mutex);
    return static_cast<int>(m_queue.size());
}

QVariantMap FolderSyncService::lastReport() const
{
    return m_lastReport;
}

QVariantMap FolderSyncService::tuning() const
{
    SyncTuning tuning;
    {
        std::lock_guard lock(m_mutex);
        tuning = m_config.tuning;
    }
    QVariantMap out;
    out.insert(QStringLiteral("keepReports"), tuning.keepReports);
    out.insert(QStringLiteral("lockRetries"), tuning.lockRetries);
    out.insert(QStringLiteral("quarantineDays"), tuning.quarantineDays);
    out.insert(QStringLiteral("mostKeepReports"), kMostKeptReports);
    out.insert(QStringLiteral("mostLockRetries"), kMostLockRetries);
    out.insert(QStringLiteral("mostQuarantineDays"), kMostQuarantineDays);
    return out;
}

QString FolderSyncService::setTuning(int keepReports, int lockRetries, int quarantineDays)
{
    SyncTuning wanted;
    wanted.keepReports = keepReports;
    wanted.lockRetries = lockRetries;
    wanted.quarantineDays = quarantineDays;
    wanted = cleanSyncTuning(wanted);
    {
        std::lock_guard lock(m_mutex);
        if (m_config.tuning == wanted) {
            return {};
        }
        m_config.tuning = wanted;
    }
    storeConfig();
    emit tuningChanged();
    return {};
}

QString FolderSyncService::addPair(const QString& local, const QString& remote, const QString& name,
                                   const QString& serial)
{
    if (serial.trimmed().isEmpty()) {
        return tr("no phone is chosen");
    }
    const std::optional<QString> localRoot = cleanSyncLocalRoot(local);
    if (!localRoot) {
        return tr("the local folder is not a full path");
    }
    std::error_code error;
    if (!std::filesystem::is_directory(std::filesystem::path(localRoot->toStdWString()), error)) {
        return tr("the local folder does not exist");
    }
    const std::optional<QString> remoteRoot = cleanSyncRemoteRoot(remote);
    if (!remoteRoot) {
        return tr("the phone folder must be under /sdcard");
    }

    QString label = name.trimmed();
    if (label.isEmpty()) {
        label = QDir(*localRoot).dirName();
    }

    {
        std::lock_guard lock(m_mutex);
        for (const SyncPair& pair : m_config.pairs) {
            if (pair.serial == serial && pair.local == *localRoot && pair.remote == *remoteRoot) {
                return tr("this pair is already set up");
            }
        }
        SyncPair pair;
        pair.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        pair.name = label;
        pair.serial = serial;
        pair.local = *localRoot;
        pair.remote = *remoteRoot;
        m_config.pairs.push_back(pair);
    }
    storeConfig();
    emit pairsChanged();
    return {};
}

void FolderSyncService::removePair(const QString& id)
{
    {
        std::lock_guard lock(m_mutex);
        const auto found = std::find_if(m_config.pairs.begin(), m_config.pairs.end(),
                                        [&id](const SyncPair& pair) { return pair.id == id; });
        if (found == m_config.pairs.end()) {
            return;
        }
        m_config.pairs.erase(found);
        m_queue.erase(std::remove(m_queue.begin(), m_queue.end(), id), m_queue.end());
    }
    storeConfig();
    emit pairsChanged();
    emit runningChanged();
}

void FolderSyncService::setPairEnabled(const QString& id, bool enabled)
{
    {
        std::lock_guard lock(m_mutex);
        for (SyncPair& pair : m_config.pairs) {
            if (pair.id == id) {
                pair.enabled = enabled;
            }
        }
    }
    storeConfig();
    emit pairsChanged();
}

void FolderSyncService::setPairDirection(const QString& id, const QString& direction)
{
    const SyncDirection parsed = parseSyncDirection(direction);
    {
        std::lock_guard lock(m_mutex);
        for (SyncPair& pair : m_config.pairs) {
            if (pair.id == id) {
                pair.direction = parsed;
            }
        }
    }
    storeConfig();
    emit pairsChanged();
}

void FolderSyncService::storeConfig()
{
    FolderSyncConfig snapshot;
    {
        std::lock_guard lock(m_mutex);
        snapshot = m_config;
    }
    QString problem;
    if (!saveFolderSyncConfig(configFile(), snapshot)) {
        problem = QStringLiteral("cannot write folder-sync.json");
    }
    {
        std::lock_guard lock(m_mutex);
        if (m_problem != problem) {
            m_problem = problem;
        }
    }
    emit problemChanged();
}

QString FolderSyncService::syncPair(const QString& id)
{
    const SyncBatchPlan plan = planSyncBatch([this] {
        std::lock_guard lock(m_mutex);
        return m_config;
    }(), {id});
    if (plan.ids.isEmpty()) {
        return plan.problem.isEmpty() ? QStringLiteral("nothing to sync") : plan.problem;
    }
    enqueue(plan.ids);
    return {};
}

QString FolderSyncService::syncSelection(const QStringList& ids)
{
    const SyncBatchPlan plan = planSyncBatch([this] {
        std::lock_guard lock(m_mutex);
        return m_config;
    }(), ids);
    if (!plan.rejected.isEmpty()) {
        return plan.problem;
    }
    if (plan.ids.isEmpty()) {
        return plan.problem.isEmpty() ? QStringLiteral("nothing to sync") : plan.problem;
    }
    enqueue(plan.ids);
    return {};
}

QString FolderSyncService::syncDevice(const QString& serial)
{
    const SyncBatchPlan plan = planDeviceSyncBatch([this] {
        std::lock_guard lock(m_mutex);
        return m_config;
    }(), serial);
    if (plan.ids.isEmpty()) {
        return plan.problem.isEmpty() ? QStringLiteral("nothing to sync") : plan.problem;
    }
    enqueue(plan.ids);
    return {};
}

void FolderSyncService::enqueue(const QStringList& ids)
{
    {
        std::lock_guard lock(m_mutex);
        for (const QString& id : ids) {
            if (id.isEmpty() || id == m_runningId) {
                continue;
            }
            if (std::find(m_queue.begin(), m_queue.end(), id) != m_queue.end()) {
                continue;
            }
            m_queue.push_back(id);
        }
    }
    m_wake.notify_all();
    emit runningChanged();
}

void FolderSyncService::cancel()
{
    {
        std::lock_guard lock(m_mutex);
        m_stop.request_stop();
    }
    emit runningChanged();
}

void FolderSyncService::showLastReport(const QString& pairId)
{
    const QStringList files = listSyncReports(logFolder(), pairId);
    if (files.isEmpty()) {
        QMetaObject::invokeMethod(
            this,
            [this] {
                m_lastReport.clear();
                emit reportChanged();
            },
            Qt::QueuedConnection);
        return;
    }
    QMetaObject::invokeMethod(
        this, [this, pairId, name = files.first()] { openReport(pairId, name); }, Qt::QueuedConnection);
}

QVariantList FolderSyncService::reportHistory(const QString& pairId)
{
    // Each row needs the file parsed for its counts, so the picker stays short on purpose: the default
    // number of reports kept is twenty, and a hundred parses would be a visible pause on the page.
    constexpr int kMostHistoryRows = 30;
    QVariantList out;
    const QDir folder(text(logFolder()));
    for (const QString& name : listSyncReports(logFolder(), pairId)) {
        if (out.size() >= kMostHistoryRows) {
            break;
        }
        QFile file(folder.filePath(name));
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        QString problem;
        const std::optional<SyncReport> report = parseSyncReport(file.readAll(), &problem);
        if (!report) {
            continue;
        }
        QVariantMap one;
        one.insert(QStringLiteral("name"), name);
        one.insert(QStringLiteral("startedAt"), static_cast<qint64>(report->startedAt));
        one.insert(QStringLiteral("finishedAt"), static_cast<qint64>(report->finishedAt));
        one.insert(QStringLiteral("counts"), countsVariant(report->counts));
        one.insert(QStringLiteral("problem"), report->problem);
        one.insert(QStringLiteral("lines"), static_cast<int>(report->items.size()));
        out.append(one);
    }
    return out;
}

bool FolderSyncService::openReport(const QString& pairId, const QString& name)
{
    // Only a name this pair actually wrote may be opened: a name from elsewhere would let the page
    // reach any file the log folder's parent can name.
    if (!listSyncReports(logFolder(), pairId).contains(name)) {
        return false;
    }
    QFile file(QDir(text(logFolder())).filePath(name));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QString problem;
    const std::optional<SyncReport> report = parseSyncReport(file.readAll(), &problem);
    if (!report) {
        return false;
    }
    m_lastReport = reportVariant(*report);
    emit reportChanged();
    return true;
}

void FolderSyncService::work(std::stop_token alive)
{
    for (;;) {
        QString id;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, alive, [this] { return !m_queue.empty(); });
            if (alive.stop_requested() || m_queue.empty()) {
                return;
            }
            id = m_queue.front();
            m_queue.pop_front();
            m_runningId = id;
            m_stop = std::stop_source{};
        }
        QMetaObject::invokeMethod(this, [this] { emit runningChanged(); }, Qt::QueuedConnection);

        runPair(id);

        {
            std::lock_guard lock(m_mutex);
            m_runningId.clear();
        }
        QMetaObject::invokeMethod(this, [this] { emit runningChanged(); }, Qt::QueuedConnection);
    }
}

void FolderSyncService::runPair(const QString& id)
{
    SyncPair pair;
    SyncTuning tuning;
    {
        std::lock_guard lock(m_mutex);
        const auto found = std::find_if(m_config.pairs.begin(), m_config.pairs.end(),
                                        [&id](const SyncPair& each) { return each.id == id; });
        if (found == m_config.pairs.end()) {
            return;
        }
        pair = *found;
        tuning = m_config.tuning;
    }

    std::stop_token stop;
    {
        std::lock_guard lock(m_mutex);
        stop = m_stop.get_token();
    }

    const std::int64_t startedAt = QDateTime::currentSecsSinceEpoch();
    SyncRunResult result;
    SyncTrashSweep swept;
    QString problem;
    // Something that went wrong after the files were moved: the run itself worked, but the record of
    // it did not reach the disk. Kept apart from `problem` so it cannot hide a failure from the plan.
    QString recordProblem;

    const std::filesystem::path localRoot(pair.local.toStdWString());
    std::error_code error;
    if (!std::filesystem::is_directory(localRoot, error)) {
        problem = QStringLiteral("the local folder is missing");
    }

    // Two runs of the same pair inside this process, or another session that left its marker.
    SyncRunGuard guard(pair.id);
    if (problem.isEmpty() && !guard.acquired()) {
        problem = QStringLiteral("this pair is already syncing");
    }
    bool locking = false;
    if (problem.isEmpty()) {
        if (inspectSyncLock(localRoot, startedAt) == SyncLockState::Held) {
            problem = QStringLiteral("another session is syncing this folder");
        } else {
            locking = takeSyncLock(localRoot, SyncLockRecord{.pairId = pair.id,
                                                             .pid = QCoreApplication::applicationPid(),
                                                             .startedAt = startedAt});
        }
    }

    if (problem.isEmpty()) {
        const SyncScanResult local = scanLocalFolder(localRoot, pair);
        const QString serial = pair.serial;
        const SyncScanResult remote = scanRemoteFolder(pair.remote, pair, [this, serial](const QString& folder) {
            return listRemoteFolder(m_adb, serial, folder);
        });
        if (!local.ok()) {
            problem = local.problem;
        } else if (!remote.ok()) {
            problem = remote.problem;
        }

        if (problem.isEmpty()) {
            QString baselineProblem;
            FolderSyncState baseline = loadFolderSyncState(stateFile(pair.id), &baselineProblem);
            const std::vector<SyncStep> steps = planFolderSync(pair, baselineLocalTree(baseline),
                                                               baselineRemoteTree(baseline), local.tree,
                                                               remote.tree);
            const SyncRunContext context{.pair = pair,
                                         .local = local.tree,
                                         .remote = remote.tree,
                                         .localRoot = localRoot,
                                         .now = startedAt,
                                         .lockRetries = tuning.lockRetries};
            const SyncTransport transport = makeAdbSyncTransport(m_adb, pair.serial);
            result = executeSyncPlan(context, steps, transport, stop);

            // The phone keeps a trash too. Sweeping it needs one more look at the phone, so it only
            // happens when a window was actually set. `test -d` with its own exit code separates "the
            // folder has never been made" (the usual case, worth no line in the report) from a real
            // failure, which the report has to carry.
            if (tuning.quarantineDays > 0) {
                const QString trashRoot = remoteOf(pair.remote, syncTrashRoot());
                const QString quoted = QString::fromStdString(adb::shellQuote(trashRoot.toStdString()));
                const QString probe = transport.shell(QStringLiteral("test -d %1 || exit 3").arg(quoted));
                if (probe.isEmpty()) {
                    swept = sweepRemoteSyncTrash(trashRoot, tuning.quarantineDays, startedAt,
                                                 [this, serial](const QString& folder) {
                                                     return listRemoteFolder(m_adb, serial, folder);
                                                 },
                                                 transport);
                } else if (probe != QLatin1String(kNoTrashExit)) {
                    swept.problem = probe;
                }
            }

            // The baseline records what both sides hold now, not what they held before: the next run
            // compares against the agreement, and only the kind of action says which side wrote it.
            const std::int64_t now = QDateTime::currentSecsSinceEpoch();            for (const SyncRunItem& item : result.items) {
                if (item.outcome != SyncOutcome::Done) {
                    continue;
                }
                const SyncEntry* const here = findEntry(local.tree, item.rel);
                const SyncEntry* const there = findEntry(remote.tree, item.rel);
                std::optional<SyncEntry> nowLocal;
                std::optional<SyncEntry> nowRemote;
                switch (item.action) {
                case SyncAction::Push:
                    if (here != nullptr) {
                        nowLocal = *here;
                        nowRemote = *here;
                    }
                    break;
                case SyncAction::Pull:
                    if (there != nullptr) {
                        nowLocal = *there;
                        nowRemote = *there;
                    }
                    break;
                case SyncAction::Adopt:
                case SyncAction::Conflict:
                    if (here != nullptr) {
                        nowLocal = *here;
                        nowRemote = *here;
                    }
                    break;
                default:
                    break;
                }
                recordSynced(baseline, item.action, item.rel, nowLocal, nowRemote, now);
            }
            if (!saveFolderSyncState(stateFile(pair.id), baseline)) {
                // The files are where they should be; what both sides now hold is not written down,
                // so the next run treats everything as new instead of starting from the agreement.
                recordProblem = QStringLiteral("the run finished, but the record of it could not be saved; "
                                               "the next run will compare every file again");
            }
        }
    }

    if (!problem.isEmpty()) {
        result.problem = problem;
    }
    if (locking) {
        dropSyncLock(localRoot);
    }

    SyncReport report = makeSyncReport(pair, startedAt, result, QDateTime::currentSecsSinceEpoch());
    report.trashedDays = swept.removed;
    report.trashProblem = swept.problem;
    const auto addNote = [&report](const QString& note) {
        if (!note.isEmpty()) {
            report.problem = report.problem.isEmpty() ? note : report.problem + QStringLiteral("; ") + note;
        }
    };
    addNote(recordProblem);
    if (!saveSyncReport(logFolder(), report)) {
        // Still in memory, so the page shows this run; only the history loses it.
        addNote(QStringLiteral("this run is not in the history, because its report could not be written"));
    }
    // Housekeeping happens off the main thread, after the report is safe on disk: the run the user
    // just watched must never be the one that gets pruned away. How much was pruned is not worth a
    // line: the report already says what the run did.
    (void)pruneSyncReports(logFolder(), pair.id, tuning.keepReports);
    (void)pruneSyncTrash(localRoot, tuning.quarantineDays, startedAt);

    {
        std::lock_guard lock(m_mutex);
        for (SyncPair& each : m_config.pairs) {
            if (each.id == pair.id) {
                each.lastRunAt = report.finishedAt;
            }
        }
    }
    // Writing the file and telling the page both belong to the main thread; the worker only leaves
    // the run's outcome here.
    QMetaObject::invokeMethod(
        this,
        [this, payload = reportVariant(report)] {
            storeConfig();
            m_lastReport = payload;
            emit reportChanged();
            emit pairsChanged();
        },
        Qt::QueuedConnection);
}

}

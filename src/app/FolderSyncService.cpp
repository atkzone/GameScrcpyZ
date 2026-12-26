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
#include <QProcess>
#include <QUuid>

#include <algorithm>
#include <optional>
#include <system_error>

#ifdef Q_OS_WIN
// Only for setting this computer's clock, which Windows lets a process do only while it holds
// SE_SYSTEMTIME_NAME. The build already defines NOMINMAX and WIN32_LEAN_AND_MEAN.
#include <windows.h>
#endif

namespace gs::app {

namespace {

constexpr int kMostReportRowsForUi = 200;

#ifdef Q_OS_WIN
// True only when the process may change the system clock: an elevated one. Everything else --
// a normal account, a policy that refuses -- comes back with the reason.
bool setSystemClock(std::int64_t epochMs, QString* problem)
{
    HANDLE token = nullptr;
    if (::OpenProcessToken(::GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token) == FALSE) {
        *problem = QCoreApplication::translate("FolderSyncService", "this computer refused to have its clock set");
        return false;
    }
    bool allowed = false;
    LUID privilege{};
    if (::LookupPrivilegeValueW(nullptr, SE_SYSTEMTIME_NAME, &privilege) != FALSE) {
        TOKEN_PRIVILEGES change{};
        change.PrivilegeCount = 1;
        change.Privileges[0].Luid = privilege;
        change.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        allowed = ::AdjustTokenPrivileges(token, FALSE, &change, 0, nullptr, nullptr) != FALSE
                && ::GetLastError() == ERROR_SUCCESS;
    }
    ::CloseHandle(token);
    if (!allowed) {
        *problem = QCoreApplication::translate("FolderSyncService", "only an administrator may set this computer's clock");
        return false;
    }
    // The epoch counts 100ns ticks from 1601 in FILETIME, and SetSystemTime takes UTC, so no time zone
    // arithmetic is needed at all.
    const ULONGLONG ticks = static_cast<ULONGLONG>(epochMs) * 10000ULL + 116444736000000000ULL;
    const FILETIME fileTime{static_cast<DWORD>(ticks & 0xFFFFFFFFULL), static_cast<DWORD>(ticks >> 32)};
    SYSTEMTIME systemTime{};
    if (::FileTimeToSystemTime(&fileTime, &systemTime) == FALSE || ::SetSystemTime(&systemTime) == FALSE) {
        *problem = QCoreApplication::translate("FolderSyncService", "this computer refused to have its clock set");
        return false;
    }
    return true;
}
#else
bool setSystemClock(std::int64_t, QString* problem)
{
    *problem = QCoreApplication::translate("FolderSyncService", "this computer cannot have its clock set from here");
    return false;
}
#endif

// Sets the phone's clock. `cmd alarm set-time` is the only way in from adb without root: it takes
// milliseconds and needs SET_TIME, which adbd's shell user holds. Empty on success.
QString setPhoneClock(const adb::AdbClient& adb, const QString& serial, std::int64_t epochMs)
{
    const QString command = QStringLiteral("cmd alarm set-time %1").arg(epochMs);
    const adb::AdbResult<adb::ShellResult> answer = adb.shell(serial.toStdString(), command.toStdString());
    if (!answer) {
        return QCoreApplication::translate("FolderSyncService", "the phone did not answer");
    }
    if (answer->exitCode != 0) {
        const QString said = QString::fromStdString(answer->err).trimmed();
        const QString out = QString::fromStdString(answer->out).trimmed();
        return said.isEmpty() ? (out.isEmpty() ? QCoreApplication::translate("FolderSyncService", "this phone does not let its clock be set")
                                               : out)
                              : said;
    }
    return {};
}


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

// How the preview colours a row: the four things SyncBackPro's list lets a user pick between, plus
// the rows nothing will happen to. Kept here rather than in the page because the page should not have
// to know the action names.
QString syncGroupOf(SyncAction action)
{
    switch (action) {
    case SyncAction::Conflict:
        return QStringLiteral("conflict");
    case SyncAction::Push:
    case SyncAction::Pull:
        return QStringLiteral("copy");
    case SyncAction::QuarantineLocal:
    case SyncAction::DeleteLocal:
    case SyncAction::TrashRemote:
    case SyncAction::DeleteRemote:
        return QStringLiteral("remove");
    case SyncAction::Skipped:
    case SyncAction::Forget:
        return QStringLiteral("skip");
    // Adopt moves nothing: both sides already agree and only the baseline is written. It belongs
    // with the rows nothing happens to, so its arrow and colour match its "same" wording.
    case SyncAction::Adopt:
    case SyncAction::None:
        break;
    }
    return QStringLiteral("same");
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

std::filesystem::path FolderSyncService::workFolder(const QString& pairId) const
{
    return m_data / L"folder-sync" / L"work" / syncStateFileName(pairId).toStdWString();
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
        // Old keys keep one meaning: "serial" is the right phone, "local" the left folder, "remote"
        // the right folder. "left*" and "right*" spell both endpoints out for the phone-to-phone case.
        one.insert(QStringLiteral("serial"), pair.right.kind == SyncEndpointKind::Phone ? pair.right.serial
                                                                                        : pair.left.serial);
        one.insert(QStringLiteral("local"), pair.left.path);
        one.insert(QStringLiteral("remote"), pair.right.path);
        one.insert(QStringLiteral("leftKind"), syncEndpointKindName(pair.left.kind));
        one.insert(QStringLiteral("leftSerial"), pair.left.serial);
        one.insert(QStringLiteral("leftPath"), pair.left.path);
        one.insert(QStringLiteral("rightKind"), syncEndpointKindName(pair.right.kind));
        one.insert(QStringLiteral("rightSerial"), pair.right.serial);
        one.insert(QStringLiteral("rightPath"), pair.right.path);
        one.insert(QStringLiteral("direction"), syncDirectionName(pair.direction));
        one.insert(QStringLiteral("enabled"), pair.enabled);
        one.insert(QStringLiteral("preserveAttributes"), pair.preserveAttributes);
        one.insert(QStringLiteral("deletePolicy"), syncDeletePolicyName(pair.deletePolicy));
        one.insert(QStringLiteral("conflicts"), syncConflictPolicyName(pair.conflictPolicy));
        one.insert(QStringLiteral("ignore"), pair.ignore.join(u'\n'));
        one.insert(QStringLiteral("lastRunAt"), static_cast<qint64>(pair.lastRunAt));
        out.append(one);
    }
    return out;
}

int FolderSyncService::enabledPairCount(const QString& serial) const
{
    std::lock_guard lock(m_mutex);
    return static_cast<int>(std::ranges::count_if(m_config.pairs, [&serial](const SyncPair& pair) {
        return pair.enabled && syncPairTouchesPhone(pair, serial);
    }));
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
    out.insert(QStringLiteral("mtimeSlack"), tuning.mtimeSlack);
    out.insert(QStringLiteral("versioning"), tuning.versioning);
    out.insert(QStringLiteral("keepVersions"), tuning.keepVersions);
    out.insert(QStringLiteral("mostKeepReports"), kMostKeptReports);
    out.insert(QStringLiteral("mostLockRetries"), kMostLockRetries);
    out.insert(QStringLiteral("mostQuarantineDays"), kMostQuarantineDays);
    out.insert(QStringLiteral("mostMtimeSlack"), kMostMtimeSlack);
    out.insert(QStringLiteral("mostKeepVersions"), kMostKeptVersions);
    return out;
}

QVariantMap FolderSyncService::preview() const
{
    return m_preview;
}

QVariantMap FolderSyncService::clock() const
{
    return m_clock;
}

QString FolderSyncService::compareTool() const
{
    std::lock_guard lock(m_mutex);
    return m_config.compareTool;
}

QString FolderSyncService::setTuning(int keepReports, int lockRetries, int quarantineDays, int mtimeSlack,
                                     bool versioning, int keepVersions)
{
    SyncTuning wanted;
    wanted.keepReports = keepReports;
    wanted.lockRetries = lockRetries;
    wanted.quarantineDays = quarantineDays;
    wanted.mtimeSlack = mtimeSlack;
    wanted.versioning = versioning;
    wanted.keepVersions = keepVersions;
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

QString FolderSyncService::previewPair(const QString& id)
{
    {
        std::lock_guard lock(m_mutex);
        const auto found = std::find_if(m_config.pairs.begin(), m_config.pairs.end(),
                                        [&id](const SyncPair& each) { return each.id == id; });
        if (found == m_config.pairs.end()) {
            return tr("that pair is not in the list");
        }
        if (!m_runningId.isEmpty()) {
            return tr("wait for the run that is already going");
        }
    }
    Job job;
    job.id = id;
    job.planOnly = true;
    push(std::move(job));
    return {};
}

QString FolderSyncService::syncChosen(const QString& id, const QVariantList& choices)
{
    SyncChoices decided;
    for (const QVariant& raw : choices) {
        const QVariantMap one = raw.toMap();
        const QString rel = one.value(QStringLiteral("rel")).toString();
        const std::optional<SyncChoice> choice =
            parseSyncChoice(one.value(QStringLiteral("choice")).toString());
        if (rel.isEmpty() || !choice || *choice == SyncChoice::Follow) {
            continue;
        }
        decided.insert_or_assign(rel, *choice);
    }
    const SyncBatchPlan plan = planSyncBatch([this] {
        std::lock_guard lock(m_mutex);
        return m_config;
    }(), {id});
    if (plan.ids.isEmpty()) {
        return plan.problem.isEmpty() ? QStringLiteral("nothing to sync") : plan.problem;
    }
    Job job;
    job.id = id;
    job.choices = std::move(decided);
    push(std::move(job));
    return {};
}

QString FolderSyncService::setCompareTool(const QString& path)
{
    const QString trimmed = path.trimmed();
    if (!trimmed.isEmpty()) {
        if (trimmed.size() > kMostCompareToolLength) {
            return tr("that path is too long");
        }
        std::error_code error;
        if (!std::filesystem::is_regular_file(std::filesystem::path(trimmed.toStdWString()), error)) {
            return tr("there is no program at that path");
        }
    }
    {
        std::lock_guard lock(m_mutex);
        if (m_config.compareTool == trimmed) {
            return {};
        }
        m_config.compareTool = trimmed;
    }
    storeConfig();
    emit compareToolChanged();
    return {};
}

QString FolderSyncService::compareFile(const QString& pairId, const QString& rel)
{
    if (rel.isEmpty()) {
        return tr("no file is chosen");
    }
    {
        std::lock_guard lock(m_mutex);
        if (m_config.compareTool.isEmpty()) {
            return tr("set the path of the comparison program first");
        }
    }
    Job job;
    job.id = pairId;
    job.rel = rel;
    push(std::move(job));
    return {};
}

QString FolderSyncService::addPair(const QString& local, const QString& remote, const QString& name,
                                   const QString& serial)
{
    return addPairEndpoints(QStringLiteral("local"), QString(), local, serial, remote, name);
}

QString FolderSyncService::addPairEndpoints(const QString& leftKind, const QString& leftSerial,
                                            const QString& leftPath, const QString& rightSerial,
                                            const QString& rightPath, const QString& name)
{
    const QString rightPhone = rightSerial.trimmed();
    if (rightPhone.isEmpty()) {
        return tr("no phone is chosen");
    }
    const std::optional<QString> rightRoot = cleanSyncRemoteRoot(rightPath);
    if (!rightRoot) {
        return tr("the phone folder must be under /sdcard");
    }
    SyncEndpoint left;
    if (leftKind == QLatin1String("phone")) {
        const QString leftPhone = leftSerial.trimmed();
        if (leftPhone.isEmpty()) {
            return tr("no phone is chosen");
        }
        const std::optional<QString> leftRemote = cleanSyncRemoteRoot(leftPath);
        if (!leftRemote) {
            return tr("the phone folder must be under /sdcard");
        }
        left = SyncEndpoint{SyncEndpointKind::Phone, leftPhone, *leftRemote};
    } else {
        const std::optional<QString> localRoot = cleanSyncLocalRoot(leftPath);
        if (!localRoot) {
            return tr("the local folder is not a full path");
        }
        std::error_code error;
        if (!std::filesystem::is_directory(std::filesystem::path(localRoot->toStdWString()), error)) {
            return tr("the local folder does not exist");
        }
        left = SyncEndpoint{SyncEndpointKind::Local, QString(), *localRoot};
    }
    const SyncEndpoint right{SyncEndpointKind::Phone, rightPhone, *rightRoot};
    if (left == right) {
        return tr("the two folders are the same");
    }

    QString label = name.trimmed();
    if (label.isEmpty()) {
        label = left.path.section(u'/', -1);
    }

    {
        std::lock_guard lock(m_mutex);
        SyncPair candidate;
        candidate.left = left;
        candidate.right = right;
        const QString place = syncPairPlaceKey(candidate);
        for (const SyncPair& pair : m_config.pairs) {
            if (syncPairPlaceKey(pair) == place) {
                return tr("this pair is already set up");
            }
        }
        SyncPair pair;
        pair.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        pair.name = label;
        pair.left = left;
        pair.right = right;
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
        std::erase_if(m_queue, [&id](const Job& each) { return each.id == id; });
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

void FolderSyncService::setPairConflictPolicy(const QString& id, const QString& policy)
{
    const SyncConflictPolicy parsed = parseSyncConflictPolicy(policy);
    bool changed = false;
    {
        std::lock_guard lock(m_mutex);
        for (SyncPair& pair : m_config.pairs) {
            if (pair.id == id && pair.conflictPolicy != parsed) {
                pair.conflictPolicy = parsed;
                changed = true;
            }
        }
    }
    if (!changed) {
        return;
    }
    storeConfig();
    emit pairsChanged();
    rebuildPreviewIfOpen(id);
}

void FolderSyncService::setPairDeletePolicy(const QString& id, const QString& policy)
{
    const SyncDeletePolicy parsed = parseSyncDeletePolicy(policy);
    bool changed = false;
    {
        std::lock_guard lock(m_mutex);
        for (SyncPair& pair : m_config.pairs) {
            if (pair.id == id && pair.deletePolicy != parsed) {
                pair.deletePolicy = parsed;
                changed = true;
            }
        }
    }
    if (!changed) {
        return;
    }
    storeConfig();
    emit pairsChanged();
    // A deletion is a row in the plan, so the open preview now shows removals this pair will not do.
    rebuildPreviewIfOpen(id);
}

void FolderSyncService::setPairPreserveAttributes(const QString& id, bool on)
{
    bool changed = false;
    {
        std::lock_guard lock(m_mutex);
        for (SyncPair& pair : m_config.pairs) {
            if (pair.id == id && pair.preserveAttributes != on) {
                pair.preserveAttributes = on;
                changed = true;
            }
        }
    }
    if (!changed) {
        return;
    }
    storeConfig();
    emit pairsChanged();
    // No preview to rebuild: this decides how a copy is written, not which rows the plan has.
}

void FolderSyncService::rebuildPreviewIfOpen(const QString& pairId)
{
    bool stale = false;
    {
        std::lock_guard lock(m_mutex);
        stale = m_preview.value(QStringLiteral("pairId")).toString() == pairId;
    }
    if (stale) {
        (void)previewPair(pairId);
    }
}

QString FolderSyncService::setPairIgnore(const QString& id, const QString& text)
{
    const QStringList wanted = cleanGitIgnoreLines(text.split(u'\n'));
    bool known = false;
    bool changed = false;
    {
        std::lock_guard lock(m_mutex);
        for (SyncPair& pair : m_config.pairs) {
            if (pair.id != id) {
                continue;
            }
            known = true;
            if (pair.ignore != wanted) {
                pair.ignore = wanted;
                changed = true;
            }
            break;
        }
    }
    if (!known) {
        return tr("that pair is not in the list");
    }
    if (!changed) {
        return {};
    }
    storeConfig();
    emit pairsChanged();
    // The preview lists the files these rules let through, so it now describes a run that will no
    // longer happen.
    rebuildPreviewIfOpen(id);
    return {};
}

QString FolderSyncService::addExclude(const QString& id, const QString& rel, bool directory)
{
    bool known = false;
    bool changed = false;
    bool full = false;
    {
        std::lock_guard lock(m_mutex);
        for (SyncPair& pair : m_config.pairs) {
            if (pair.id != id) {
                continue;
            }
            known = true;
            const QStringList next = gitIgnoreWithEntry(pair.ignore, rel, directory);
            if (next == pair.ignore) {
                // Either the rule is already there, which is not worth a word, or the list is full.
                full = pair.ignore.size() >= kMostSyncFilters;
                break;
            }
            pair.ignore = next;
            changed = true;
            break;
        }
    }
    if (!known) {
        return tr("that pair is not in the list");
    }
    if (full) {
        return tr("the ignore list is full");
    }
    if (!changed) {
        return {};
    }
    storeConfig();
    emit pairsChanged();
    rebuildPreviewIfOpen(id);
    return {};
}

QVariantList FolderSyncService::browsePair(const QString& id, const QString& rel)
{
    QString root;
    {
        std::lock_guard lock(m_mutex);
        for (const SyncPair& pair : m_config.pairs) {
            if (pair.id == id) {
                // The rule picker walks a folder on this computer; a phone on the left has no local
                // tree to walk without another adb round trip, so it is left empty here.
                if (pair.left.kind == SyncEndpointKind::Local) {
                    root = pair.left.path;
                }
                break;
            }
        }
    }
    if (root.isEmpty()) {
        return {};
    }
    QVariantList out;
    const std::vector<SyncSubentry> entries = listSyncSubentries(std::filesystem::path(root.toStdString()), rel, 500);
    out.reserve(static_cast<qsizetype>(entries.size()));
    for (const SyncSubentry& entry : entries) {
        QVariantMap one;
        one.insert(QStringLiteral("name"), entry.name);
        one.insert(QStringLiteral("rel"), entry.rel);
        one.insert(QStringLiteral("directory"), entry.directory);
        one.insert(QStringLiteral("bytes"), static_cast<qint64>(entry.bytes));
        out.append(one);
    }
    return out;
}

QString FolderSyncService::addInclude(const QString& id, const QString& rel, bool directory)
{
    bool known = false;
    bool changed = false;
    bool full = false;
    {
        std::lock_guard lock(m_mutex);
        for (SyncPair& pair : m_config.pairs) {
            if (pair.id != id) {
                continue;
            }
            known = true;
            const QStringList next = gitIgnoreOnlyEntry(pair.ignore, rel, directory);
            if (next == pair.ignore) {
                full = pair.ignore.size() >= kMostSyncFilters;
                break;
            }
            pair.ignore = next;
            changed = true;
            break;
        }
    }
    if (!known) {
        return tr("that pair is not in the list");
    }
    if (full) {
        return tr("the list is full");
    }
    if (!changed) {
        return {};
    }
    storeConfig();
    emit pairsChanged();
    rebuildPreviewIfOpen(id);
    return {};
}

QString FolderSyncService::removeIgnore(const QString& id, const QString& line)
{
    bool known = false;
    bool changed = false;
    {
        std::lock_guard lock(m_mutex);
        for (SyncPair& pair : m_config.pairs) {
            if (pair.id != id) {
                continue;
            }
            known = true;
            const QStringList next = gitIgnoreWithoutEntry(pair.ignore, line);
            if (next == pair.ignore) {
                break;
            }
            pair.ignore = next;
            changed = true;
            break;
        }
    }
    if (!known) {
        return tr("that pair is not in the list");
    }
    if (!changed) {
        return {};
    }
    storeConfig();
    emit pairsChanged();
    rebuildPreviewIfOpen(id);
    return {};
}

QString FolderSyncService::updatePairTarget(const QString& id, const QString& name, const QString& local,
                                            const QString& remote, const QString& serial)
{
    return updatePairTargetEndpoints(id, name, QStringLiteral("local"), QString(), local, serial, remote);
}

QString FolderSyncService::updatePairTargetEndpoints(const QString& id, const QString& name,
                                                     const QString& leftKind, const QString& leftSerial,
                                                     const QString& leftPath, const QString& rightSerial,
                                                     const QString& rightPath)
{
    const QString rightPhone = rightSerial.trimmed();
    if (rightPhone.isEmpty()) {
        return tr("no phone is chosen");
    }
    const std::optional<QString> rightRoot = cleanSyncRemoteRoot(rightPath);
    if (!rightRoot) {
        return tr("the phone folder must be under /sdcard");
    }
    SyncEndpoint left;
    if (leftKind == QLatin1String("phone")) {
        const QString leftPhone = leftSerial.trimmed();
        if (leftPhone.isEmpty()) {
            return tr("no phone is chosen");
        }
        const std::optional<QString> leftRemote = cleanSyncRemoteRoot(leftPath);
        if (!leftRemote) {
            return tr("the phone folder must be under /sdcard");
        }
        left = SyncEndpoint{SyncEndpointKind::Phone, leftPhone, *leftRemote};
    } else {
        const std::optional<QString> localRoot = cleanSyncLocalRoot(leftPath);
        if (!localRoot) {
            return tr("the local folder is not a full path");
        }
        std::error_code error;
        if (!std::filesystem::is_directory(std::filesystem::path(localRoot->toStdWString()), error)) {
            return tr("the local folder does not exist");
        }
        left = SyncEndpoint{SyncEndpointKind::Local, QString(), *localRoot};
    }
    const SyncEndpoint right{SyncEndpointKind::Phone, rightPhone, *rightRoot};
    if (left == right) {
        return tr("the two folders are the same");
    }
    QString label = name.trimmed();
    if (label.isEmpty()) {
        label = left.path.section(u'/', -1);
    }

    bool moved = false;
    {
        std::lock_guard lock(m_mutex);
        const auto found = std::find_if(m_config.pairs.begin(), m_config.pairs.end(),
                                        [&id](const SyncPair& each) { return each.id == id; });
        if (found == m_config.pairs.end()) {
            return tr("that pair is not in the list");
        }
        // Another pair already keeping these two folders in step would run the same files twice and
        // fight over the same trash folder, so the same check as adding one applies here too.
        SyncPair candidate;
        candidate.left = left;
        candidate.right = right;
        const QString place = syncPairPlaceKey(candidate);
        for (const SyncPair& pair : m_config.pairs) {
            if (pair.id != id && syncPairPlaceKey(pair) == place) {
                return tr("this pair is already set up");
            }
        }
        moved = found->left != left || found->right != right;
        found->name = label;
        found->left = left;
        found->right = right;
    }
    // The baseline describes the two folders this pair used to keep in step. Carried over to a new
    // folder it would read as "everything on that side was deleted", and the first run would then
    // delete the very files the user just pointed the pair at.
    if (moved) {
        std::error_code ignored;
        std::filesystem::remove(stateFile(id), ignored);
    }
    storeConfig();
    emit pairsChanged();
    rebuildPreviewIfOpen(id);
    return {};
}

QString FolderSyncService::duplicatePair(const QString& id)
{
    QString copyId;
    {
        std::lock_guard lock(m_mutex);
        const auto found = std::find_if(m_config.pairs.begin(), m_config.pairs.end(),
                                        [&id](const SyncPair& each) { return each.id == id; });
        if (found == m_config.pairs.end()) {
            return {};
        }
        SyncPair copy = copiedSyncPair(*found, QUuid::createUuid().toString(QUuid::WithoutBraces),
                                       tr("(copy)"));
        copyId = copy.id;
        m_config.pairs.push_back(std::move(copy));
    }
    storeConfig();
    emit pairsChanged();
    return copyId;
}

QString FolderSyncService::queueClock(const QString& serial, Job::ClockWork work)
{
    const QString phone = serial.trimmed();
    if (phone.isEmpty()) {
        return tr("no phone is chosen");
    }
    {
        std::lock_guard lock(m_mutex);
        if (!m_runningId.isEmpty()) {
            return tr("wait for the run that is already going");
        }
    }
    Job job;
    job.id = phone;
    job.serial = phone;
    job.clockOnly = true;
    job.clock = work;
    push(std::move(job));
    return {};
}

QString FolderSyncService::checkClock(const QString& serial)
{
    return queueClock(serial, Job::ClockWork::Read);
}

QString FolderSyncService::correctPhoneClock(const QString& serial)
{
    return queueClock(serial, Job::ClockWork::Target);
}

QString FolderSyncService::correctLocalClock(const QString& serial)
{
    return queueClock(serial, Job::ClockWork::Source);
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
    for (const QString& id : ids) {
        Job job;
        job.id = id;
        push(std::move(job));
    }
}

void FolderSyncService::push(Job job)
{
    {
        std::lock_guard lock(m_mutex);
        const QString& id = job.id;
        if (id.isEmpty()) {
            return;
        }
        // A pair runs once at a time: a second request for the same pair would only wait behind the
        // one already queued. A comparison names a file, so it is never a duplicate of a run, and a
        // run carrying decisions is kept even when a plain run is queued, because dropping it would
        // quietly throw the user's choices away.
        if (!job.planOnly && !job.clockOnly && job.rel.isEmpty() && job.choices.empty()) {
            if (id == m_runningId) {
                return;
            }
            const bool already = std::any_of(m_queue.begin(), m_queue.end(), [&id](const Job& each) {
                return each.id == id && each.rel.isEmpty() && !each.planOnly;
            });
            if (already) {
                return;
            }
        }
        m_queue.push_back(std::move(job));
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
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, alive, [this] { return !m_queue.empty(); });
            if (alive.stop_requested() || m_queue.empty()) {
                return;
            }
            job = std::move(m_queue.front());
            m_queue.pop_front();
            m_runningId = job.id;
            m_stop = std::stop_source{};
        }
        QMetaObject::invokeMethod(this, [this] { emit runningChanged(); }, Qt::QueuedConnection);

        runJob(job);

        {
            std::lock_guard lock(m_mutex);
            m_runningId.clear();
        }
        QMetaObject::invokeMethod(this, [this] { emit runningChanged(); }, Qt::QueuedConnection);
    }
}

void FolderSyncService::runJob(const Job& job)
{
    if (job.clockOnly) {
        clockOnWorker(job);
        return;
    }
    if (job.planOnly) {
        previewPairOnWorker(job);
        return;
    }
    if (!job.rel.isEmpty()) {
        compareOnWorker(job);
        return;
    }
    runPair(job);
}

void FolderSyncService::runPair(const Job& job)
{
    const QString id = job.id;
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

    const bool leftPhone = pair.left.kind == SyncEndpointKind::Phone;
    const std::filesystem::path localRoot =
        leftPhone ? workFolder(pair.id) : std::filesystem::path(pair.left.path.toStdWString());
    std::error_code error;
    if (leftPhone) {
        // The left side is a phone: the local work folder holds the run lock, parked versions and
        // the staging files a copy goes through. It is created on demand.
        std::filesystem::create_directories(localRoot, error);
        error.clear();
    } else if (!std::filesystem::is_directory(localRoot, error)) {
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
        const auto listerFor = [this](const QString& serial) {
            return [this, serial](const QString& folder) {
                return listRemoteFolder(m_adb, serial, folder);
            };
        };
        const SyncScanResult local = leftPhone
                                         ? scanRemoteFolder(pair.left.path, pair, listerFor(pair.left.serial))
                                         : scanLocalFolder(localRoot, pair);
        const SyncScanResult remote = scanRemoteFolder(pair.right.path, pair, listerFor(pair.right.serial));
        if (!local.ok()) {
            problem = local.problem;
        } else if (!remote.ok()) {
            problem = remote.problem;
        }

        if (problem.isEmpty()) {
            QString baselineProblem;
            FolderSyncState baseline = loadFolderSyncState(stateFile(pair.id), &baselineProblem);
            const std::vector<SyncStep> planned = planFolderSync(
                pair, baselineLocalTree(baseline), baselineRemoteTree(baseline), local.tree, remote.tree,
                SyncPlanOptions{.mtimeSlack = tuning.mtimeSlack});
            // The decisions made on the preview screen come first; without a preview this is the
            // plan unchanged.
            const std::vector<SyncStep> steps =
                job.choices.empty() ? planned : applySyncChoices(planned, job.choices, pair, local.tree, remote.tree);
            const SyncRunContext context{.pair = pair,
                                         .local = local.tree,
                                         .remote = remote.tree,
                                         .localRoot = localRoot,
                                         .now = startedAt,
                                         .lockRetries = tuning.lockRetries,
                                         .versioning = tuning.versioning,
                                         .keepVersions = tuning.keepVersions};
            SyncTransport transport = makeAdbSyncTransport(m_adb, pair.right.serial);
            if (leftPhone) {
                attachLeftAdbSyncTransport(transport, m_adb, pair.left.serial);
                const std::filesystem::path staging = localRoot / L"staging";
                std::error_code stagingError;
                std::filesystem::create_directories(staging, stagingError);
                transport.stagingRoot = staging;
            }
            result = executeSyncPlan(context, steps, transport, stop);

            // The right phone keeps a trash too. Sweeping it needs one more look at the phone, so it
            // only happens when a window was actually set. `test -d` with its own exit code separates
            // "the folder has never been made" (the usual case, worth no line in the report) from a
            // real failure, which the report has to carry.
            if (tuning.quarantineDays > 0) {
                const QString trashRoot = remoteOf(pair.right.path, syncTrashRoot());
                const QString quoted = QString::fromStdString(adb::shellQuote(trashRoot.toStdString()));
                const QString probe = transport.shell(QStringLiteral("test -d %1 || exit 3").arg(quoted));
                if (probe.isEmpty()) {
                    swept = sweepRemoteSyncTrash(trashRoot, tuning.quarantineDays, startedAt,
                                                 listerFor(pair.right.serial), transport);
                } else if (probe != QLatin1String(kNoTrashExit)) {
                    swept.problem = probe;
                }
                if (leftPhone) {
                    const QString leftTrashRoot = remoteOf(pair.left.path, syncTrashRoot());
                    const QString leftQuoted =
                        QString::fromStdString(adb::shellQuote(leftTrashRoot.toStdString()));
                    const QString leftProbe =
                        transport.shellLeft(QStringLiteral("test -d %1 || exit 3").arg(leftQuoted));
                    SyncTransport leftSweeper = transport;
                    leftSweeper.removeRemote = transport.removeLeft;
                    if (leftProbe.isEmpty()) {
                        const SyncTrashSweep leftSwept = sweepRemoteSyncTrash(
                            leftTrashRoot, tuning.quarantineDays, startedAt, listerFor(pair.left.serial),
                            leftSweeper);
                        swept.removed += leftSwept.removed;
                        if (!leftSwept.problem.isEmpty()) {
                            swept.problem = swept.problem.isEmpty()
                                                ? leftSwept.problem
                                                : swept.problem + QStringLiteral("; ") + leftSwept.problem;
                        }
                    } else if (leftProbe != QLatin1String(kNoTrashExit)) {
                        swept.problem = swept.problem.isEmpty()
                                            ? leftProbe
                                            : swept.problem + QStringLiteral("; ") + leftProbe;
                    }
                }
            }

            // The baseline records what both sides hold now, not what they held before: the next run
            // compares against the agreement, and only the kind of action says which side wrote it.
            const std::int64_t now = QDateTime::currentSecsSinceEpoch();
            for (const SyncRunItem& item : result.items) {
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
    // Versioning keeps the newest `keepVersions` per file; the oldest are dropped after the run that
    // parked a new one. Nothing to do when versioning is off, because the versions tree is empty then.
    if (tuning.versioning) {
        (void)pruneSyncVersions(localRoot, tuning.keepVersions);
    }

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

void FolderSyncService::previewPairOnWorker(const Job& job)
{
    SyncPair pair;
    SyncTuning tuning;
    {
        std::lock_guard lock(m_mutex);
        const auto found = std::find_if(m_config.pairs.begin(), m_config.pairs.end(),
                                        [&job](const SyncPair& each) { return each.id == job.id; });
        if (found == m_config.pairs.end()) {
            return;
        }
        pair = *found;
        // The preview has to read the times the run will read, otherwise it shows a conflict the run
        // then decides differently.
        tuning = m_config.tuning;
    }

    QVariantMap out;
    out.insert(QStringLiteral("pairId"), pair.id);
    out.insert(QStringLiteral("pairName"), pair.name);
    out.insert(QStringLiteral("local"), pair.left.path);
    out.insert(QStringLiteral("remote"), pair.right.path);
    out.insert(QStringLiteral("leftKind"), syncEndpointKindName(pair.left.kind));
    out.insert(QStringLiteral("leftSerial"), pair.left.serial);
    out.insert(QStringLiteral("rightKind"), syncEndpointKindName(pair.right.kind));
    out.insert(QStringLiteral("rightSerial"), pair.right.serial);
    QVariantList items;
    QVariantMap counts;
    QString problem;
    // Kept apart from `problem`: a missing or damaged baseline does not stop the preview, but the
    // person has to know why every file reads as "adopt" instead of "same".
    QString baselineProblem;
    bool truncated = false;

    const bool leftPhone = pair.left.kind == SyncEndpointKind::Phone;
    const std::filesystem::path localRoot =
        leftPhone ? workFolder(pair.id) : std::filesystem::path(pair.left.path.toStdWString());
    std::error_code error;
    if (!leftPhone && !std::filesystem::is_directory(localRoot, error)) {
        problem = tr("the local folder is missing");
    }
    if (problem.isEmpty()) {
        const auto listerFor = [this](const QString& serial) {
            return [this, serial](const QString& folder) {
                return listRemoteFolder(m_adb, serial, folder);
            };
        };
        const SyncScanResult local = leftPhone
                                         ? scanRemoteFolder(pair.left.path, pair, listerFor(pair.left.serial))
                                         : scanLocalFolder(localRoot, pair);
        const SyncScanResult remote = scanRemoteFolder(pair.right.path, pair, listerFor(pair.right.serial));
        if (!local.ok()) {
            problem = local.problem;
        } else if (!remote.ok()) {
            problem = remote.problem;
        }
        if (problem.isEmpty()) {
            const FolderSyncState baseline = loadFolderSyncState(stateFile(pair.id), &baselineProblem);
            const std::vector<SyncStep> steps = planFolderSync(
                pair, baselineLocalTree(baseline), baselineRemoteTree(baseline), local.tree, remote.tree,
                SyncPlanOptions{.mtimeSlack = tuning.mtimeSlack});
            int onlyLocal = 0;
            int onlyRemote = 0;
            int conflicts = 0;
            int copies = 0;
            int removals = 0;
            int same = 0;
            int skipped = 0;
            for (const SyncStep& step : steps) {
                const SyncEntry* const here = findEntry(local.tree, step.rel);
                const SyncEntry* const there = findEntry(remote.tree, step.rel);
                switch (step.action) {
                case SyncAction::Conflict:
                    ++conflicts;
                    break;
                case SyncAction::Push:
                case SyncAction::Pull:
                    ++copies;
                    break;
                case SyncAction::QuarantineLocal:
                case SyncAction::DeleteLocal:
                case SyncAction::TrashRemote:
                case SyncAction::DeleteRemote:
                    ++removals;
                    break;
                case SyncAction::Skipped:
                case SyncAction::Forget:
                    ++skipped;
                    break;
                // Adopt means both sides already hold the same file and only the baseline is
                // missing; the run writes that record and moves nothing. Counting it as a copy told
                // the person 130 files were about to be copied when nothing would move.
                case SyncAction::Adopt:
                case SyncAction::None:
                    ++same;
                    break;
                }
                // What the manual's table calls the file: it is this, not the action, that a reader
                // recognises as "only here" or "only there".
                if (here != nullptr && there == nullptr) {
                    ++onlyLocal;
                } else if (there != nullptr && here == nullptr) {
                    ++onlyRemote;
                }
                if (items.size() >= kMostReportRowsForUi) {
                    truncated = true;
                    continue;
                }
                QVariantMap one;
                one.insert(QStringLiteral("rel"), step.rel);
                one.insert(QStringLiteral("action"), syncActionName(step.action));
                one.insert(QStringLiteral("reason"), syncReasonName(step.reason));
                one.insert(QStringLiteral("group"), syncGroupOf(step.action));
                one.insert(QStringLiteral("hasLocal"), here != nullptr);
                one.insert(QStringLiteral("hasRemote"), there != nullptr);
                one.insert(QStringLiteral("localSize"), here != nullptr ? here->size : 0);
                one.insert(QStringLiteral("remoteSize"), there != nullptr ? there->size : 0);
                one.insert(QStringLiteral("localMtime"), here != nullptr ? here->mtime : 0);
                one.insert(QStringLiteral("remoteMtime"), there != nullptr ? there->mtime : 0);
                // The two-column list the user compares by: a folder is drawn as one, and the
                // extension is a column of its own rather than something to read off the name.
                one.insert(QStringLiteral("directory"),
                           here != nullptr ? here->directory : (there != nullptr && there->directory));
                one.insert(QStringLiteral("ext"), syncExtensionOf(step.rel));
                // The choices this row can actually carry out, so the menu that offers them and the
                // bulk choice that is given to several rows read the same answer the run will use.
                QStringList choices;
                for (const SyncChoice choice : syncChoicesFor(here != nullptr, there != nullptr, pair.direction)) {
                    choices.append(syncChoiceName(choice));
                }
                one.insert(QStringLiteral("choices"), choices);
                items.append(one);
            }
            counts.insert(QStringLiteral("onlyLocal"), onlyLocal);
            counts.insert(QStringLiteral("onlyRemote"), onlyRemote);
            counts.insert(QStringLiteral("conflicts"), conflicts);
            counts.insert(QStringLiteral("copies"), copies);
            counts.insert(QStringLiteral("removals"), removals);
            counts.insert(QStringLiteral("same"), same);
            counts.insert(QStringLiteral("skipped"), skipped);
        }
    }

    out.insert(QStringLiteral("problem"), problem);
    out.insert(QStringLiteral("baselineProblem"), baselineProblem);
    out.insert(QStringLiteral("counts"), counts);
    out.insert(QStringLiteral("items"), items);
    out.insert(QStringLiteral("truncated"), truncated);
    QMetaObject::invokeMethod(
        this,
        [this, payload = out] {
            m_preview = payload;
            emit previewChanged();
        },
        Qt::QueuedConnection);
}

std::int64_t FolderSyncService::readPhoneClock(const QString& serial, std::int64_t* referenceMs,
                                               QString* problem)
{
    // Both ends of the round trip are read here, not before and after the whole job: the answer is
    // only comparable to this computer's clock at the moment the phone was asked.
    const std::int64_t before = QDateTime::currentMSecsSinceEpoch();
    const adb::AdbResult<adb::ShellResult> answer =
        m_adb.shell(serial.toStdString(), "date +%s");
    const std::int64_t after = QDateTime::currentMSecsSinceEpoch();
    *referenceMs = clockReferenceMs(before, after);
    if (!answer) {
        *problem = tr("the phone did not answer");
        return 0;
    }
    const QString out = QString::fromStdString(answer->out);
    const std::int64_t seconds = parseClockSeconds(out);
    if (answer->exitCode != 0 || seconds == 0) {
        const QString said = QString::fromStdString(answer->err).trimmed();
        *problem = said.isEmpty() ? tr("this phone does not report its clock") : said;
        return 0;
    }
    return seconds;
}

void FolderSyncService::clockOnWorker(const Job& job)
{
    QVariantMap out;
    out.insert(QStringLiteral("serial"), job.serial);

    std::int64_t reference = 0;
    QString problem;
    std::int64_t phoneSeconds = readPhoneClock(job.serial, &reference, &problem);

    if (problem.isEmpty() && job.clock == Job::ClockWork::Target) {
        // The phone is set to this computer's clock as it is at the moment of writing, not to the
        // reading: a second or two goes by between asking and answering, and carrying that over would
        // bake the round trip into the phone's clock.
        const QString wrote = setPhoneClock(m_adb, job.serial, QDateTime::currentMSecsSinceEpoch());
        if (!wrote.isEmpty()) {
            problem = wrote;
        } else {
            phoneSeconds = readPhoneClock(job.serial, &reference, &problem);
        }
    } else if (problem.isEmpty() && job.clock == Job::ClockWork::Source) {
        // The other direction: the phone's reading is carried forward to now, because a second has
        // passed since it was taken, then written to this computer.
        const std::int64_t now = QDateTime::currentMSecsSinceEpoch();
        const std::int64_t target = phoneSeconds * 1000 + (now - reference);
        QString why;
        if (!setSystemClock(target, &why)) {
            problem = why;
        } else {
            phoneSeconds = readPhoneClock(job.serial, &reference, &problem);
        }
    }

    int slack = kSyncMtimeSlack;
    {
        std::lock_guard lock(m_mutex);
        slack = m_config.tuning.mtimeSlack;
    }
    const std::int64_t localMs = problem.isEmpty() ? reference : 0;
    const std::int64_t phoneMs = problem.isEmpty() ? phoneSeconds * 1000 : 0;
    const std::int64_t offsetMs = phoneMs - localMs;
    out.insert(QStringLiteral("checked"), problem.isEmpty());
    out.insert(QStringLiteral("problem"), problem);
    out.insert(QStringLiteral("localMs"), static_cast<qint64>(localMs));
    out.insert(QStringLiteral("phoneMs"), static_cast<qint64>(phoneMs));
    out.insert(QStringLiteral("offsetMs"), static_cast<qint64>(offsetMs));
    out.insert(QStringLiteral("drift"), static_cast<int>((offsetMs + (offsetMs < 0 ? -500 : 500)) / 1000));
    out.insert(QStringLiteral("matters"), problem.isEmpty() && clockDriftMatters(offsetMs, slack));
    out.insert(QStringLiteral("slack"), slack);

    QMetaObject::invokeMethod(
        this, [this, out] { m_clock = out; emit clockChanged(); }, Qt::QueuedConnection);
}

void FolderSyncService::compareOnWorker(const Job& job)
{
    SyncPair pair;
    QString tool;
    {
        std::lock_guard lock(m_mutex);
        const auto found = std::find_if(m_config.pairs.begin(), m_config.pairs.end(),
                                        [&job](const SyncPair& each) { return each.id == job.id; });
        if (found == m_config.pairs.end()) {
            return;
        }
        pair = *found;
        tool = m_config.compareTool;
    }
    const auto report = [this](const QString& problem) {
        QMetaObject::invokeMethod(
            this, [this, problem] { emit compareProblem(problem); }, Qt::QueuedConnection);
    };
    if (tool.isEmpty()) {
        report(tr("set the path of the comparison program first"));
        return;
    }

    // The comparison program wants two files on this computer, so every phone copy comes down into
    // the scratch folder beside the pair's own folder: same relative path flattened into a name, so
    // two files with the same name in two folders do not overwrite each other.
    const std::filesystem::path scratch = m_data / "folder-sync" / "compare" / pair.id.toStdString();
    std::error_code error;
    std::filesystem::create_directories(scratch, error);
    if (error) {
        report(tr("cannot make room for the phone's copy"));
        return;
    }
    QString flat = job.rel;
    flat.replace(u'/', u'_');

    QString localPath;
    if (pair.left.kind == SyncEndpointKind::Local) {
        localPath = pair.left.path + u'/' + job.rel;
    } else {
        localPath = text(scratch / (flat + QStringLiteral(".left")).toStdWString());
        const SyncTransport leftTransport = makeAdbSyncTransport(m_adb, pair.left.serial);
        const QString pulledLeft = leftTransport.pull(pair.left.path + u'/' + job.rel, localPath, std::stop_token{});
        if (!pulledLeft.isEmpty()) {
            report(pulledLeft);
            return;
        }
    }

    const QString copy = text(scratch / flat.toStdWString());
    const QString remotePath = pair.right.path + u'/' + job.rel;
    const SyncTransport transport = makeAdbSyncTransport(m_adb, pair.right.serial);
    const QString pulled = transport.pull(remotePath, copy, std::stop_token{});
    if (!pulled.isEmpty()) {
        report(pulled);
        return;
    }
    if (!QProcess::startDetached(tool, {localPath, copy})) {
        report(tr("the comparison program did not start"));
    }
}

}

#include "FolderSyncRun.h"

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

#include <algorithm>
#include <chrono>
#include <system_error>
#include <thread>

#if defined(Q_OS_WIN)
#include <windows.h>
#endif

namespace gs::app {

namespace {

constexpr auto kReportFormat = "gamescrcpy.folder-sync.report";
constexpr int kReportVersion = 1;

const SyncEntry* lookup(const SyncTree& tree, const QString& rel)
{
    const auto it = tree.find(rel);
    return it == tree.end() ? nullptr : &it->second;
}

int depthOf(const QString& rel)
{
    return static_cast<int>(rel.count(u'/'));
}

QString parentOf(const QString& rel)
{
    const qsizetype slash = rel.lastIndexOf(u'/');
    return slash < 0 ? QString() : rel.left(slash);
}

QString remoteOf(const QString& root, const QString& rel)
{
    return rel.isEmpty() ? root : root + u'/' + rel;
}

std::filesystem::path localOf(const std::filesystem::path& root, const QString& rel)
{
    std::filesystem::path out = root;
    for (const QString& part : rel.split(u'/', Qt::SkipEmptyParts)) {
        out /= part.toStdWString();
    }
    return out;
}

QString pathText(const std::filesystem::path& path)
{
    return QString::fromStdWString(path.wstring());
}

bool isRemoval(SyncAction action)
{
    return action == SyncAction::QuarantineLocal || action == SyncAction::DeleteLocal ||
           action == SyncAction::TrashRemote || action == SyncAction::DeleteRemote;
}

// A step that overwrites one side's copy. The copy about to be lost is what versioning parks, so
// only these count: a Push with nothing on the phone is a fresh copy, not an overwrite.
bool overwritesRemote(const SyncRunContext& context, const QString& rel)
{
    return context.versioning && context.remote.find(rel) != context.remote.end();
}

bool overwritesLocal(const SyncRunContext& context, const QString& rel)
{
    return context.versioning && context.local.find(rel) != context.local.end();
}

// Park the copy a run is about to overwrite, if the pair asked for versioning. Returns empty on
// success (or when versioning is off), a readable reason otherwise. The parked copy lives under the
// sync folder's versions tree, which is ignored by the scan, so it never travels.
QString parkLeftVersion(const SyncRunContext& context, const QString& rel, const SyncTransport& transport,
                        std::stop_token stop)
{
    const std::filesystem::path target = localOf(context.localRoot, syncVersionPath(rel, context.now));
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    if (error) {
        return QStringLiteral("cannot park the old version: %1").arg(QString::fromStdString(error.message()));
    }
    if (context.pair.left.kind == SyncEndpointKind::Phone) {
        return transport.pullLeft(remoteOf(context.pair.left.path, rel), pathText(target), stop);
    }
    const std::filesystem::path source = localOf(context.localRoot, rel);
    std::filesystem::copy_file(source, target, std::filesystem::copy_options::overwrite_existing, error);
    if (error) {
        return QStringLiteral("cannot park the old version: %1").arg(QString::fromStdString(error.message()));
    }
    return QString();
}

// The right phone's copy of a file a Push is about to overwrite. Pulled into the versions tree so the
// old phone copy survives too, not just the other side's.
QString parkRemoteVersion(const SyncRunContext& context, const QString& rel, const SyncTransport& transport,
                          std::stop_token stop)
{
    const std::filesystem::path target = localOf(context.localRoot, syncVersionPath(rel, context.now));
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    if (error) {
        return QStringLiteral("cannot park the old version: %1").arg(QString::fromStdString(error.message()));
    }
    return transport.pull(remoteOf(context.pair.right.path, rel), pathText(target), stop);
}

// The plan already decided to skip; the report still has to say why, in words a person can read.
QString skipDetail(SyncReason reason)
{
    switch (reason) {
    case SyncReason::OneWayUp:
        return QStringLiteral("one-way up: not downloading");
    case SyncReason::OneWayDown:
        return QStringLiteral("one-way down: not uploading");
    case SyncReason::DeletesKept:
        return QStringLiteral("deletes are kept");
    default:
        return QStringLiteral("skipped");
    }
}

// Windows tells the difference between "somebody has this file open" and "this file cannot be
// written". Only the first means try again later; a read-only file must not be retried forever.
bool localFileBusy(const std::filesystem::path& path)
{
#if defined(Q_OS_WIN)
    const HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return ::GetLastError() == ERROR_SHARING_VIOLATION;
    }
    ::CloseHandle(handle);
    return false;
#else
    (void)path;
    return false;
#endif
}

// Tries, backing off, as often as the user asked for: three is long enough for a preview window to
// let go and short enough that one open document does not stall a whole run. Zero tries is a valid
// answer and means "report it locked and move on".
bool waitForUnlock(const std::filesystem::path& path, int retries)
{
    for (int attempt = 0; attempt < retries; ++attempt) {
        if (!localFileBusy(path)) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200) * (1 << attempt)); // source-rule-allow R9: 等待占用文件释放
    }
    return !localFileBusy(path);
}

bool applyPhoneAttributes(const std::function<QString(const QString&)>& shell, const QString& remotePath,
                          const SyncEntry& entry, QString* problem)
{
    const std::int32_t mode = entry.mode != 0 ? entry.mode : (entry.directory ? 0755 : 0644);
    const QString chmodProblem = shell(syncChmodCommand(remotePath, mode));
    if (!chmodProblem.isEmpty()) {
        if (problem != nullptr) {
            *problem = chmodProblem;
        }
        return false;
    }
    if (entry.mtime <= 0) {
        return true;
    }
    const QString touchProblem = shell(syncTouchCommand(remotePath, entry.mtime));
    if (!touchProblem.isEmpty()) {
        if (problem != nullptr) {
            *problem = touchProblem;
        }
        return false;
    }
    return true;
}

bool applyRemoteAttributes(const SyncTransport& transport, const QString& remotePath, const SyncEntry& entry,
                           QString* problem)
{
    return applyPhoneAttributes(transport.shell, remotePath, entry, problem);
}

bool applyLocalAttributes(const std::filesystem::path& path, const SyncEntry& entry, QString* problem)
{
    const std::int32_t mode = entry.mode != 0 ? entry.mode : (entry.directory ? 0755 : 0644);
    std::error_code error;
    std::filesystem::permissions(path, syncPermissionsFromMode(mode), std::filesystem::perm_options::replace,
                                 error);
    if (error) {
        if (problem != nullptr) {
            *problem = QStringLiteral("cannot set permissions: %1").arg(QString::fromStdString(error.message()));
        }
        return false;
    }
    if (entry.mtime <= 0) {
        return true;
    }
    const auto when = std::chrono::system_clock::from_time_t(0) + std::chrono::seconds(entry.mtime);
    std::error_code stampError;
    // clock_cast takes the destination *clock*, not its time_point type; file_time_type is
    // time_point<file_clock>, which is what last_write_time wants back.
    std::filesystem::last_write_time(path, std::chrono::clock_cast<std::chrono::file_clock>(when), stampError);
    if (stampError) {
        if (problem != nullptr) {
            *problem = QStringLiteral("cannot set modified time: %1").arg(QString::fromStdString(stampError.message()));
        }
        return false;
    }
    return true;
}

QString safeId(const QString& pairId)
{
    QString out = pairId;
    for (QChar& each : out) {
        if (!each.isLetterOrNumber() && each != u'-' && each != u'_') {
            each = u'_';
        }
    }
    return out.isEmpty() ? QStringLiteral("pair") : out;
}

QJsonObject writeCounts(const SyncCounts& counts)
{
    QJsonObject out;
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

SyncCounts readCounts(const QJsonObject& stored)
{
    const auto number = [&stored](const char* key) { return stored.value(QLatin1String(key)).toInt(0); };
    SyncCounts counts;
    counts.addedUp = number("addedUp");
    counts.addedDown = number("addedDown");
    counts.updatedUp = number("updatedUp");
    counts.updatedDown = number("updatedDown");
    counts.deletedLocal = number("deletedLocal");
    counts.deletedRemote = number("deletedRemote");
    counts.conflicts = number("conflicts");
    counts.locked = number("locked");
    counts.failed = number("failed");
    counts.skipped = number("skipped");
    return counts;
}

}

QString syncOutcomeName(SyncOutcome outcome)
{
    switch (outcome) {
    case SyncOutcome::Done:
        return QStringLiteral("done");
    case SyncOutcome::Skipped:
        return QStringLiteral("skipped");
    case SyncOutcome::Failed:
        return QStringLiteral("failed");
    case SyncOutcome::Locked:
        return QStringLiteral("locked");
    case SyncOutcome::Cancelled:
        break;
    }
    return QStringLiteral("cancelled");
}

SyncOutcome parseSyncOutcome(const QString& text)
{
    if (text == QLatin1String("skipped")) {
        return SyncOutcome::Skipped;
    }
    if (text == QLatin1String("failed")) {
        return SyncOutcome::Failed;
    }
    if (text == QLatin1String("locked")) {
        return SyncOutcome::Locked;
    }
    if (text == QLatin1String("cancelled")) {
        return SyncOutcome::Cancelled;
    }
    return SyncOutcome::Done;
}

bool SyncTransport::complete() const noexcept
{
    return push && pull && shell && makeRemoteFolder && removeRemote && renameRemote;
}

bool SyncTransport::completeLeft() const noexcept
{
    return pushLeft && pullLeft && shellLeft && makeLeftFolder && removeLeft && renameLeft && !stagingRoot.empty();
}

SyncCounts countSyncItems(const std::vector<SyncRunItem>& items)
{
    SyncCounts counts;
    for (const SyncRunItem& item : items) {
        switch (item.outcome) {
        case SyncOutcome::Locked:
            ++counts.locked;
            continue;
        case SyncOutcome::Failed:
            ++counts.failed;
            continue;
        case SyncOutcome::Skipped:
        case SyncOutcome::Cancelled:
            ++counts.skipped;
            continue;
        case SyncOutcome::Done:
            break;
        }
        switch (item.action) {
        case SyncAction::Push:
            if (item.reason == SyncReason::NewLocal) {
                ++counts.addedUp;
            } else {
                ++counts.updatedUp;
            }
            break;
        case SyncAction::Pull:
            if (item.reason == SyncReason::NewRemote) {
                ++counts.addedDown;
            } else {
                ++counts.updatedDown;
            }
            break;
        case SyncAction::QuarantineLocal:
        case SyncAction::DeleteLocal:
            ++counts.deletedLocal;
            break;
        case SyncAction::TrashRemote:
        case SyncAction::DeleteRemote:
            ++counts.deletedRemote;
            break;
        case SyncAction::Conflict:
            ++counts.conflicts;
            break;
        case SyncAction::None:
        case SyncAction::Adopt:
        case SyncAction::Forget:
        case SyncAction::Skipped:
            break;
        }
    }
    return counts;
}

SyncRunResult executeSyncPlan(const SyncRunContext& context, const std::vector<SyncStep>& steps,
                              const SyncTransport& transport, std::stop_token stop)
{
    SyncRunResult result;
    const bool leftPhone = context.pair.left.kind == SyncEndpointKind::Phone;
    if (context.pair.right.kind != SyncEndpointKind::Phone) {
        result.problem = QStringLiteral("the right folder is not on a phone");
        return result;
    }
    if (!transport.complete()) {
        result.problem = QStringLiteral("the phone side is not connected");
        return result;
    }
    if (leftPhone && !transport.completeLeft()) {
        result.problem = QStringLiteral("the left phone is not connected");
        return result;
    }
    std::error_code rootError;
    if (!leftPhone && !std::filesystem::is_directory(context.localRoot, rootError)) {
        result.problem = QStringLiteral("local folder is missing");
        return result;
    }

    const QString leftRoot = leftPhone ? context.pair.left.path : QString();
    const QString rightRoot = context.pair.right.path;
    const std::filesystem::path stagingRoot = transport.stagingRoot;

    const auto leftFullOf = [&](const QString& rel) -> QString {
        return leftPhone ? remoteOf(leftRoot, rel) : pathText(localOf(context.localRoot, rel));
    };
    const auto rightFullOf = [&](const QString& rel) -> QString {
        return remoteOf(rightRoot, rel);
    };

    int stageSeq = 0;
    const auto freshStage = [&]() -> std::filesystem::path {
        std::error_code ignored;
        std::filesystem::create_directories(stagingRoot, ignored);
        return stagingRoot / (L"stage-" + std::to_wstring(++stageSeq));
    };
    const auto transferLeftToRight = [&](const QString& source, const QString& target,
                                         std::stop_token stop) -> QString {
        if (!leftPhone) {
            return transport.push(source, target, stop);
        }
        // Two phones cannot be copied between directly: pull the file to the staging folder first,
        // push it to the other phone, then drop the local copy.
        const std::filesystem::path stage = freshStage();
        QString problem = transport.pullLeft(source, pathText(stage), stop);
        if (problem.isEmpty()) {
            problem = transport.push(pathText(stage), target, stop);
        }
        std::error_code ignored;
        std::filesystem::remove(stage, ignored);
        return problem;
    };
    const auto transferRightToLeft = [&](const QString& source, const QString& target,
                                         std::stop_token stop) -> QString {
        if (!leftPhone) {
            return transport.pull(source, target, stop);
        }
        const std::filesystem::path stage = freshStage();
        QString problem = transport.pull(source, pathText(stage), stop);
        if (problem.isEmpty()) {
            problem = transport.pushLeft(pathText(stage), target, stop);
        }
        std::error_code ignored;
        std::filesystem::remove(stage, ignored);
        return problem;
    };
    const auto makeLeftFolder = [&](const QString& path) -> QString {
        if (leftPhone) {
            return transport.makeLeftFolder(path);
        }
        std::error_code error;
        std::filesystem::create_directories(std::filesystem::path(path.toStdWString()), error);
        if (error) {
            return QStringLiteral("cannot create folder: %1").arg(QString::fromStdString(error.message()));
        }
        return QString();
    };
    const auto removeLeft = [&](const QString& path) -> QString {
        if (leftPhone) {
            return transport.removeLeft(path);
        }
        std::error_code error;
        std::filesystem::remove_all(std::filesystem::path(path.toStdWString()), error);
        if (error) {
            return QStringLiteral("cannot delete: %1").arg(QString::fromStdString(error.message()));
        }
        return QString();
    };
    const auto applyLeftAttributes = [&](const QString& path, const SyncEntry& entry, QString* detail) -> bool {
        if (leftPhone) {
            return applyPhoneAttributes(transport.shellLeft, path, entry, detail);
        }
        return applyLocalAttributes(std::filesystem::path(path.toStdWString()), entry, detail);
    };

    // Folders go in before their children, and go out after them: removing a folder first would take
    // the children with it and leave their steps talking about paths that no longer exist.
    std::vector<const SyncStep*> order;
    order.reserve(steps.size());
    for (const SyncStep& step : steps) {
        if (step.action != SyncAction::None) {
            order.push_back(&step);
        }
    }
    std::stable_sort(order.begin(), order.end(), [](const SyncStep* left, const SyncStep* right) {
        const bool leftRemoval = isRemoval(left->action);
        const bool rightRemoval = isRemoval(right->action);
        if (leftRemoval != rightRemoval) {
            return !leftRemoval;
        }
        const int leftDepth = depthOf(left->rel);
        const int rightDepth = depthOf(right->rel);
        return leftRemoval ? leftDepth > rightDepth : leftDepth < rightDepth;
    });

    // Folder attributes wait until every child is written: each child write moves the folder's mtime,
    // so setting it earlier would simply be undone.
    struct PendingAttribute {
        std::size_t item = 0;
        bool left = false;
        QString path;
        SyncEntry entry;
    };
    std::vector<PendingAttribute> pending;

    const auto notePending = [&pending, &result](const SyncEntry& entry, const QString& path, bool left) {
        PendingAttribute each;
        each.item = result.items.size();
        each.left = left;
        each.path = path;
        each.entry = entry;
        pending.push_back(each);
    };

    for (const SyncStep* step : order) {
        SyncRunItem item;
        item.rel = step->rel;
        item.action = step->action;
        item.reason = step->reason;

        if (step->action == SyncAction::Skipped) {
            item.outcome = SyncOutcome::Skipped;
            item.detail = skipDetail(step->reason);
            result.items.push_back(std::move(item));
            continue;
        }
        if (stop.stop_requested()) {
            result.cancelled = true;
            item.outcome = SyncOutcome::Cancelled;
            item.detail = QStringLiteral("run cancelled");
            result.items.push_back(std::move(item));
            continue;
        }

        const SyncEntry* here = lookup(context.local, step->rel);
        const SyncEntry* there = lookup(context.remote, step->rel);
        const bool directory = (here != nullptr && here->directory) || (there != nullptr && there->directory);
        const QString rightPath = rightFullOf(step->rel);
        const QString leftPath = leftFullOf(step->rel);
        const std::filesystem::path localPath = localOf(context.localRoot, step->rel);

        switch (step->action) {
        case SyncAction::None:
        case SyncAction::Adopt:
        case SyncAction::Forget:
            // Nothing to move: both sides already agree, or both sides are already gone.
            break;

        case SyncAction::Push: {
            if (directory) {
                const QString problem = transport.makeRemoteFolder(rightPath);
                if (!problem.isEmpty()) {
                    item.outcome = SyncOutcome::Failed;
                    item.detail = problem;
                    break;
                }
                if (context.pair.preserveAttributes && here != nullptr) {
                    notePending(*here, rightPath, false);
                }
                break;
            }
            if (!leftPhone && !waitForUnlock(localPath, context.lockRetries)) {
                item.outcome = SyncOutcome::Locked;
                item.detail = QStringLiteral("open in another program");
                break;
            }
            // A Push over a copy the right phone already holds is the one overwrite that would lose
            // its version; park it first when the pair keeps versions.
            if (overwritesRemote(context, step->rel)) {
                const QString parked = parkRemoteVersion(context, step->rel, transport, stop);
                if (!parked.isEmpty()) {
                    item.outcome = SyncOutcome::Failed;
                    item.detail = parked;
                    break;
                }
            }
            const QString problem = transferLeftToRight(leftPath, rightPath, stop);
            if (!problem.isEmpty()) {
                item.outcome = SyncOutcome::Failed;
                item.detail = problem;
                break;
            }
            if (context.pair.preserveAttributes && here != nullptr) {
                QString detail;
                if (!applyRemoteAttributes(transport, rightPath, *here, &detail)) {
                    item.attributeSkipped = true;
                    item.detail = detail;
                }
            }
            break;
        }

        case SyncAction::Pull: {
            std::error_code error;
            if (directory) {
                const QString problem = makeLeftFolder(leftPath);
                if (!problem.isEmpty()) {
                    item.outcome = SyncOutcome::Failed;
                    item.detail = problem;
                    break;
                }
                if (context.pair.preserveAttributes && there != nullptr) {
                    notePending(*there, leftPath, true);
                }
                break;
            }
            if (!leftPhone) {
                std::filesystem::create_directories(localPath.parent_path(), error);
                if (error) {
                    item.outcome = SyncOutcome::Failed;
                    item.detail =
                        QStringLiteral("cannot create folder: %1").arg(QString::fromStdString(error.message()));
                    break;
                }
            }
            // A Pull over a copy this side already holds loses that copy; park it first when the
            // pair keeps versions.
            if (overwritesLocal(context, step->rel)) {
                const QString parked = parkLeftVersion(context, step->rel, transport, stop);
                if (!parked.isEmpty()) {
                    item.outcome = SyncOutcome::Failed;
                    item.detail = parked;
                    break;
                }
            }
            const QString problem = transferRightToLeft(rightPath, leftPath, stop);
            if (!problem.isEmpty()) {
                item.outcome = SyncOutcome::Failed;
                item.detail = problem;
                break;
            }
            if (context.pair.preserveAttributes && there != nullptr) {
                QString detail;
                if (!applyLeftAttributes(leftPath, *there, &detail)) {
                    item.attributeSkipped = true;
                    item.detail = detail;
                }
            }
            break;
        }

        case SyncAction::Conflict: {
            if (directory) {
                // Both sides have a folder of that name; there is no content of its own to disagree
                // about, and making a second folder would only double the tree.
                item.detail = QStringLiteral("both sides are folders");
                break;
            }
            // Both copies survive: the right phone's version is kept under a conflict name next to
            // the file on the left, and the left's version takes the original name on both sides.
            // One run then ends in agreement instead of leaving the pair to fight over the name on
            // every later run.
            const QString spareRel = syncConflictName(step->rel, QStringLiteral("remote"), context.now);
            const QString sparePath = leftPhone ? remoteOf(leftRoot, spareRel)
                                                : pathText(localOf(context.localRoot, spareRel));
            if (!leftPhone) {
                std::error_code error;
                std::filesystem::create_directories(localOf(context.localRoot, spareRel).parent_path(), error);
                if (error) {
                    item.outcome = SyncOutcome::Failed;
                    item.detail =
                        QStringLiteral("cannot create folder: %1").arg(QString::fromStdString(error.message()));
                    break;
                }
            }
            QString problem = transferRightToLeft(rightPath, sparePath, stop);
            if (!problem.isEmpty()) {
                item.outcome = SyncOutcome::Failed;
                item.detail = QStringLiteral("could not keep the phone's copy: %1").arg(problem);
                break;
            }
            problem = transferLeftToRight(leftPath, rightPath, stop);
            if (!problem.isEmpty()) {
                item.outcome = SyncOutcome::Failed;
                item.detail = QStringLiteral("could not send this computer's copy: %1").arg(problem);
                break;
            }
            if (context.pair.preserveAttributes && there != nullptr) {
                QString detail;
                if (!applyLeftAttributes(sparePath, *there, &detail)) {
                    item.attributeSkipped = true;
                    item.detail = detail;
                }
            }
            if (context.pair.preserveAttributes && here != nullptr) {
                QString detail;
                if (!applyRemoteAttributes(transport, rightPath, *here, &detail)) {
                    item.attributeSkipped = true;
                    item.detail = detail;
                }
            }
            break;
        }

        case SyncAction::QuarantineLocal: {
            const QString trashRel = syncTrashPath(step->rel, context.now);
            const QString folder = parentOf(trashRel);
            if (!folder.isEmpty()) {
                const QString parentPath = leftPhone ? remoteOf(leftRoot, folder)
                                                     : pathText(localOf(context.localRoot, folder));
                const QString problem = makeLeftFolder(parentPath);
                if (!problem.isEmpty()) {
                    item.outcome = SyncOutcome::Failed;
                    item.detail = problem;
                    break;
                }
            }
            if (leftPhone) {
                const QString target = remoteOf(leftRoot, trashRel);
                if (directory) {
                    // Children moved first may already have created this folder on the phone, and
                    // `mv` refuses an existing target; the empty shell goes first.
                    const QString cleared = transport.removeLeft(target);
                    if (!cleared.isEmpty()) {
                        item.outcome = SyncOutcome::Failed;
                        item.detail = cleared;
                        break;
                    }
                }
                const QString problem = transport.renameLeft(leftPath, target);
                if (!problem.isEmpty()) {
                    item.outcome = SyncOutcome::Failed;
                    item.detail = problem;
                }
                break;
            }
            const std::filesystem::path target = localOf(context.localRoot, trashRel);
            std::error_code error;
            if (directory) {
                // A folder's children were moved first, which already created the folder it is about
                // to be moved into. `rename` refuses an existing target on Windows, and on POSIX `mv`
                // would put the folder inside itself; the empty shell goes first.
                std::filesystem::remove(target, error);
                error.clear();
            }
            std::filesystem::rename(localPath, target, error);
            if (error) {
                item.outcome = SyncOutcome::Failed;
                item.detail = QStringLiteral("cannot move to trash: %1").arg(QString::fromStdString(error.message()));
            }
            break;
        }

        case SyncAction::DeleteLocal: {
            const QString problem = removeLeft(leftPath);
            if (!problem.isEmpty()) {
                item.outcome = SyncOutcome::Failed;
                item.detail = problem;
            }
            break;
        }

        case SyncAction::TrashRemote: {
            const QString trashRel = syncTrashPath(step->rel, context.now);
            const QString folder = parentOf(trashRel);
            if (!folder.isEmpty()) {
                const QString problem = transport.makeRemoteFolder(remoteOf(rightRoot, folder));
                if (!problem.isEmpty()) {
                    item.outcome = SyncOutcome::Failed;
                    item.detail = problem;
                    break;
                }
            }
            const QString problem = transport.renameRemote(rightPath, remoteOf(rightRoot, trashRel));
            if (!problem.isEmpty()) {
                item.outcome = SyncOutcome::Failed;
                item.detail = problem;
            }
            break;
        }

        case SyncAction::DeleteRemote: {
            const QString problem = transport.removeRemote(rightPath);
            if (!problem.isEmpty()) {
                item.outcome = SyncOutcome::Failed;
                item.detail = problem;
            }
            break;
        }

        case SyncAction::Skipped:
            break; // handled above
        }

        result.items.push_back(std::move(item));
    }

    for (const PendingAttribute& each : pending) {
        QString detail;
        const bool applied = each.left ? applyLeftAttributes(each.path, each.entry, &detail)
                                       : applyRemoteAttributes(transport, each.path, each.entry, &detail);
        if (!applied && each.item < result.items.size()) {
            SyncRunItem& item = result.items[each.item];
            item.attributeSkipped = true;
            item.detail = detail;
        }
    }

    return result;
}

SyncTrashSweep sweepRemoteSyncTrash(const QString& trashRoot, int keepDays, std::int64_t now,
                                    const SyncLister& lister, const SyncTransport& transport)
{
    SyncTrashSweep sweep;
    if (keepDays <= 0 || trashRoot.isEmpty()) {
        return sweep;
    }
    const SyncListing listed = lister(trashRoot);
    if (!listed.problem.isEmpty()) {
        sweep.problem = listed.problem;
        return sweep;
    }
    QStringList days;
    days.reserve(static_cast<qsizetype>(listed.entries.size()));
    for (const auto& [name, entry] : listed.entries) {
        if (entry.directory) {
            days.append(name);
        }
    }
    for (const QString& day : staleSyncTrashDays(days, keepDays, now)) {
        const QString problem = transport.removeRemote(remoteOf(trashRoot, day));
        if (problem.isEmpty()) {
            sweep.removed.append(day);
        } else if (sweep.problem.isEmpty()) {
            // One stuck folder must not leave the rest of the trash growing forever; the report keeps
            // the first reason and the list of days that did go.
            sweep.problem = QStringLiteral("%1: %2").arg(day, problem);
        }
    }
    return sweep;
}

SyncReport makeSyncReport(const SyncPair& pair, std::int64_t startedAt, const SyncRunResult& result,
                          std::int64_t finishedAt, int mostItems)
{
    SyncReport report;
    report.pairId = pair.id;
    report.pairName = pair.name;
    report.startedAt = startedAt;
    report.finishedAt = finishedAt;
    report.counts = countSyncItems(result.items);
    report.problem = result.problem;
    const int kept = std::max(0, mostItems);
    if (static_cast<int>(result.items.size()) > kept) {
        report.truncated = true;
        report.items.assign(result.items.begin(), result.items.begin() + kept);
    } else {
        report.items = result.items;
    }
    return report;
}

QByteArray writeSyncReport(const SyncReport& report)
{
    QJsonObject root;
    root.insert(QStringLiteral("format"), QLatin1String(kReportFormat));
    root.insert(QStringLiteral("version"), kReportVersion);
    root.insert(QStringLiteral("pairId"), report.pairId);
    root.insert(QStringLiteral("pairName"), report.pairName);
    root.insert(QStringLiteral("startedAt"), static_cast<double>(report.startedAt));
    root.insert(QStringLiteral("finishedAt"), static_cast<double>(report.finishedAt));
    root.insert(QStringLiteral("counts"), writeCounts(report.counts));
    root.insert(QStringLiteral("truncated"), report.truncated);
    if (!report.problem.isEmpty()) {
        root.insert(QStringLiteral("problem"), report.problem);
    }
    // Only written when the phone's trash actually changed or refused: an ordinary run stays as short
    // as it was before this field existed.
    if (!report.trashedDays.isEmpty()) {
        root.insert(QStringLiteral("trashedDays"), QJsonArray::fromStringList(report.trashedDays));
    }
    if (!report.trashProblem.isEmpty()) {
        root.insert(QStringLiteral("trashProblem"), report.trashProblem);
    }
    QJsonArray items;
    for (const SyncRunItem& item : report.items) {
        QJsonObject one;
        one.insert(QStringLiteral("rel"), item.rel);
        one.insert(QStringLiteral("action"), syncActionName(item.action));
        one.insert(QStringLiteral("reason"), syncReasonName(item.reason));
        one.insert(QStringLiteral("outcome"), syncOutcomeName(item.outcome));
        if (!item.detail.isEmpty()) {
            one.insert(QStringLiteral("detail"), item.detail);
        }
        if (item.attributeSkipped) {
            one.insert(QStringLiteral("attributeSkipped"), true);
        }
        items.append(one);
    }
    root.insert(QStringLiteral("items"), items);
    return QJsonDocument(root).toJson(QJsonDocument::Compact) + '\n';
}

std::optional<SyncReport> parseSyncReport(const QByteArray& json, QString* problem)
{
    const auto fail = [problem](const QString& why) {
        if (problem != nullptr) {
            *problem = why;
        }
        return std::nullopt;
    };
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return fail(QStringLiteral("not a JSON object: %1").arg(error.errorString()));
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String(kReportFormat)) {
        return fail(QStringLiteral("not a folder sync report"));
    }
    if (root.value(QStringLiteral("version")).toInt() > kReportVersion) {
        return fail(QStringLiteral("written by a newer GameScrcpy"));
    }

    SyncReport report;
    report.pairId = root.value(QStringLiteral("pairId")).toString();
    report.pairName = root.value(QStringLiteral("pairName")).toString();
    report.startedAt = static_cast<std::int64_t>(root.value(QStringLiteral("startedAt")).toDouble(0));
    report.finishedAt = static_cast<std::int64_t>(root.value(QStringLiteral("finishedAt")).toDouble(0));
    report.counts = readCounts(root.value(QStringLiteral("counts")).toObject());
    report.truncated = root.value(QStringLiteral("truncated")).toBool(false);
    report.problem = root.value(QStringLiteral("problem")).toString();
    for (const QJsonValue& day : root.value(QStringLiteral("trashedDays")).toArray()) {
        if (day.isString()) {
            report.trashedDays.append(day.toString());
        }
    }
    report.trashProblem = root.value(QStringLiteral("trashProblem")).toString();
    const QJsonArray items = root.value(QStringLiteral("items")).toArray();
    report.items.reserve(static_cast<std::size_t>(std::min<qsizetype>(items.size(), kMostReportItems)));
    for (const QJsonValue& value : items) {
        if (static_cast<int>(report.items.size()) >= kMostReportItems) {
            report.truncated = true;
            break;
        }
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject one = value.toObject();
        SyncRunItem item;
        item.rel = one.value(QStringLiteral("rel")).toString();
        if (item.rel.isEmpty()) {
            continue;
        }
        item.action = [&one] {
            const QString name = one.value(QStringLiteral("action")).toString();
            for (const SyncAction each : {SyncAction::None, SyncAction::Adopt, SyncAction::Push, SyncAction::Pull,
                                          SyncAction::Conflict, SyncAction::QuarantineLocal, SyncAction::DeleteLocal,
                                          SyncAction::TrashRemote, SyncAction::DeleteRemote, SyncAction::Forget,
                                          SyncAction::Skipped}) {
                if (syncActionName(each) == name) {
                    return each;
                }
            }
            return SyncAction::None;
        }();
        item.reason = [&one] {
            const QString name = one.value(QStringLiteral("reason")).toString();
            for (const SyncReason each : {SyncReason::Unchanged, SyncReason::NewLocal, SyncReason::NewRemote,
                                          SyncReason::SameContent, SyncReason::BothNew, SyncReason::ChangedLocal,
                                          SyncReason::ChangedRemote, SyncReason::BothChanged, SyncReason::DeletedLocal,
                                          SyncReason::DeletedRemote, SyncReason::DeletedBoth,
                                          SyncReason::RemoteChangedLocalDeleted,
                                          SyncReason::LocalChangedRemoteDeleted, SyncReason::OneWayUp,
                                          SyncReason::OneWayDown, SyncReason::DeletesKept,
                                          SyncReason::ConflictLocalWon, SyncReason::ConflictRemoteWon}) {
                if (syncReasonName(each) == name) {
                    return each;
                }
            }
            return SyncReason::Unchanged;
        }();
        item.outcome = parseSyncOutcome(one.value(QStringLiteral("outcome")).toString());
        item.detail = one.value(QStringLiteral("detail")).toString();
        item.attributeSkipped = one.value(QStringLiteral("attributeSkipped")).toBool(false);
        report.items.push_back(std::move(item));
    }
    return report;
}

QString syncReportFileName(const QString& pairId, std::int64_t when)
{
    const QString stamp = QDateTime::fromSecsSinceEpoch(when).toUTC().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    return QStringLiteral("%1-%2.json").arg(safeId(pairId), stamp);
}

bool saveSyncReport(const std::filesystem::path& logFolder, const SyncReport& report, QString* problem)
{
    std::error_code error;
    std::filesystem::create_directories(logFolder, error);
    if (error) {
        if (problem != nullptr) {
            *problem = QStringLiteral("cannot create log folder: %1").arg(QString::fromStdString(error.message()));
        }
        return false;
    }
    const QString fileName = syncReportFileName(report.pairId, report.startedAt);
    const QString path = QDir(pathText(logFolder)).filePath(fileName);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (problem != nullptr) {
            *problem = QStringLiteral("cannot write %1: %2").arg(fileName, file.errorString());
        }
        return false;
    }
    const QByteArray text = writeSyncReport(report);
    if (file.write(text) != text.size()) {
        if (problem != nullptr) {
            *problem = file.errorString();
        }
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        if (problem != nullptr) {
            *problem = file.errorString();
        }
        return false;
    }
    return true;
}

QStringList listSyncReports(const std::filesystem::path& logFolder, const QString& pairId)
{
    std::error_code error;
    if (!std::filesystem::is_directory(logFolder, error)) {
        return {};
    }
    QDir folder(pathText(logFolder));
    // The name starts with the run's own timestamp, so reverse alphabetical order is newest first and
    // does not depend on when the file happened to be written.
    return folder.entryList({safeId(pairId) + QStringLiteral("-*.json")}, QDir::Files, QDir::Name | QDir::Reversed);
}

int pruneSyncReports(const std::filesystem::path& logFolder, const QString& pairId, int keep)
{
    const QStringList files = listSyncReports(logFolder, pairId);
    int removed = 0;
    for (qsizetype index = std::max<qsizetype>(keep, 0); index < files.size(); ++index) {
        std::error_code error;
        // A report another program holds open is left for the next run rather than fought over.
        if (std::filesystem::remove(logFolder / files[index].toStdWString(), error)) {
            ++removed;
        }
    }
    return removed;
}

}

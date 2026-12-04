#include "FolderSyncScan.h"

#include <QFileInfo>

#include <optional>
#include <system_error>

namespace gs::app {

namespace {

QString fromPath(const std::filesystem::path& path)
{
    return QString::fromStdWString(path.wstring());
}

QString joinRel(const QString& folder, const QString& name)
{
    return folder.isEmpty() ? name : folder + u'/' + name;
}

SyncEntry entryOf(const std::filesystem::directory_entry& entry, bool directory)
{
    SyncEntry scanned;
    scanned.directory = directory;
    if (!directory) {
        std::error_code sizeError;
        const std::uintmax_t size = entry.file_size(sizeError);
        // A file that cannot be measured is kept with size zero: the size is a hint for the scan, not
        // a reason to hide the file from the plan.
        scanned.size = sizeError ? 0 : static_cast<std::int64_t>(size);
    }
    const QFileInfo info(fromPath(entry.path()));
    scanned.mtime = info.lastModified().toSecsSinceEpoch();
    std::error_code statusError;
    scanned.mode = syncModeFromPermissions(entry.status(statusError).permissions());
    return scanned;
}

}

SyncScanResult scanLocalFolder(const std::filesystem::path& root, const SyncPair& pair, SyncScanLimits limits)
{
    SyncScanResult result;
    // Read once: the same rules answer for every entry below.
    const std::vector<GitIgnoreRule> rules = parseGitIgnoreRules(pair.ignore);
    std::error_code error;
    if (!std::filesystem::is_directory(root, error)) {
        result.problem = QStringLiteral("local folder is missing");
        return result;
    }

    struct Pending {
        std::filesystem::path path;
        QString rel;
        int depth = 0;
    };

    std::vector<Pending> pending;
    pending.push_back({root, QString(), 0});
    int seen = 0;
    while (!pending.empty()) {
        const Pending current = std::move(pending.back());
        pending.pop_back();
        std::error_code listError;
        std::filesystem::directory_iterator it(
            current.path, std::filesystem::directory_options::skip_permission_denied, listError);
        if (listError) {
            if (result.problem.isEmpty()) {
                result.problem = QStringLiteral("cannot list %1")
                                     .arg(current.rel.isEmpty() ? QStringLiteral(".") : current.rel);
            }
            continue;
        }
        const std::filesystem::directory_iterator end;
        while (it != end) {
            const std::filesystem::directory_entry entry = *it;
            it.increment(listError);
            if (listError) {
                if (result.problem.isEmpty()) {
                    result.problem = QStringLiteral("cannot list %1")
                                         .arg(current.rel.isEmpty() ? QStringLiteral(".") : current.rel);
                }
                break;
            }
            std::error_code typeError;
            if (entry.is_symlink(typeError)) {
                continue;
            }
            const QString name = fromPath(entry.path().filename());
            const QString rel = joinRel(current.rel, name);
            const bool directory = entry.is_directory(typeError);
            // A folder that is left behind is not walked into, which is both what git does and what
            // keeps a pair from reading a folder nobody wants.
            if (!syncPathWanted(rel, rules, directory)) {
                continue;
            }
            if (!directory && !entry.is_regular_file(typeError)) {
                continue; // sockets, pipes and the like cannot be copied
            }
            if (++seen > limits.mostEntries) {
                result.problem = QStringLiteral("Too many files");
                return result;
            }
            result.tree.insert_or_assign(rel, entryOf(entry, directory));
            if (directory && current.depth + 1 <= limits.mostDepth) {
                pending.push_back({entry.path(), rel, current.depth + 1});
            }
        }
    }
    return result;
}

SyncScanResult scanRemoteFolder(const QString& root, const SyncPair& pair, const SyncLister& lister,
                                SyncScanLimits limits)
{
    // Read once: the same rules answer for every entry below.
    const std::vector<GitIgnoreRule> rules = parseGitIgnoreRules(pair.ignore);
    SyncScanResult result;
    if (root.isEmpty()) {
        result.problem = QStringLiteral("no folder on the phone");
        return result;
    }

    struct Pending {
        QString folder;
        QString rel;
        int depth = 0;
    };

    std::vector<Pending> pending;
    pending.push_back({root, QString(), 0});
    int seen = 0;
    while (!pending.empty()) {
        const Pending current = std::move(pending.back());
        pending.pop_back();
        const SyncListing listing = lister(current.folder);
        if (!listing.problem.isEmpty()) {
            if (result.problem.isEmpty()) {
                result.problem = listing.problem;
            }
            continue;
        }
        for (const auto& [name, entry] : listing.entries) {
            if (name.isEmpty() || name.contains(u'/') || name == QLatin1String(".") ||
                name == QLatin1String("..")) {
                continue;
            }
            const QString rel = joinRel(current.rel, name);
            if (!syncPathWanted(rel, rules, entry.directory)) {
                continue;
            }
            if (++seen > limits.mostEntries) {
                result.problem = QStringLiteral("Too many files");
                return result;
            }
            result.tree.insert_or_assign(rel, entry);
            if (entry.directory && current.depth + 1 <= limits.mostDepth) {
                pending.push_back({current.folder + u'/' + name, rel, current.depth + 1});
            }
        }
    }
    return result;
}

}

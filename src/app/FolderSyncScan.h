#pragma once

#include "FolderSync.h"

#include <QString>

#include <filesystem>
#include <functional>
#include <utility>
#include <vector>

namespace gs::app {

// A folder of a quarter million files is already a whole storage card; past that the scan stops
// rather than filling memory and the report says why.
struct SyncScanLimits {
    int mostEntries = 200000;
    int mostDepth = 32;
};

struct SyncScanResult {
    SyncTree tree;
    // Empty when everything was read. A non-empty problem still leaves whatever was scanned in
    // `tree`: one unreadable folder must not cost the pair, but the report has to say so.
    QString problem;

    [[nodiscard]] bool ok() const noexcept { return problem.isEmpty(); }
};

// One listing, the shape AdbClient::list hands over: names relative to the folder plus size, mtime
// and mode. Taking it as a callback keeps the walk testable without a phone.
struct SyncListing {
    std::vector<std::pair<QString, SyncEntry>> entries;
    QString problem;
};

using SyncLister = std::function<SyncListing(const QString& folder)>;

// Walks this computer's folder. Symbolic links are skipped on purpose: following one can leave the
// pair's root, and the same file would then be synced twice under two names.
[[nodiscard]] SyncScanResult scanLocalFolder(const std::filesystem::path& root, const SyncPair& pair,
                                             SyncScanLimits limits = {});
// Walks the phone's folder one listing at a time, depth first. adb's sync channel is happier with one
// request at a time, so this never asks for two folders at once.
[[nodiscard]] SyncScanResult scanRemoteFolder(const QString& root, const SyncPair& pair,
                                              const SyncLister& lister, SyncScanLimits limits = {});

}

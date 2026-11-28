#include "FolderSyncState.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <system_error>

namespace gs::app {

namespace {

constexpr auto kFormat = "gamescrcpy.folder-sync.state";
constexpr int kVersion = 1;

bool usableRel(const QString& rel)
{
    if (rel.isEmpty() || rel.size() > kMostSyncRel || rel.startsWith(u'/') || rel.contains(u'\\')) {
        return false;
    }
    const QStringList parts = rel.split(u'/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return false;
    }
    for (const QString& part : parts) {
        if (part == QLatin1String(".") || part == QLatin1String("..")) {
            return false;
        }
    }
    return true;
}

std::int64_t wholeNumber(const QJsonValue& value)
{
    const double number = value.toDouble(0);
    if (!std::isfinite(number)) {
        return 0;
    }
    return static_cast<std::int64_t>(number);
}

QJsonObject writeEntry(const SyncEntry& entry)
{
    QJsonObject out;
    out.insert(QStringLiteral("size"), static_cast<double>(entry.size));
    out.insert(QStringLiteral("mtime"), static_cast<double>(entry.mtime));
    out.insert(QStringLiteral("mode"), entry.mode);
    if (entry.directory) {
        out.insert(QStringLiteral("dir"), true);
    }
    return out;
}

std::optional<SyncEntry> readEntry(const QJsonValue& value)
{
    if (!value.isObject()) {
        return std::nullopt;
    }
    const QJsonObject stored = value.toObject();
    SyncEntry entry;
    entry.size = wholeNumber(stored.value(QStringLiteral("size")));
    entry.mtime = wholeNumber(stored.value(QStringLiteral("mtime")));
    entry.mode = static_cast<std::int32_t>(wholeNumber(stored.value(QStringLiteral("mode"))));
    entry.directory = stored.value(QStringLiteral("dir")).toBool(false);
    if (entry.size < 0 || entry.mtime < 0) {
        return std::nullopt;
    }
    return entry;
}

}

FolderSyncState parseFolderSyncState(const QByteArray& json, QString* problem, int mostEntries)
{
    const auto fail = [problem](const QString& why) {
        if (problem != nullptr) {
            *problem = why;
        }
        return FolderSyncState{};
    };
    if (json.isEmpty()) {
        return FolderSyncState{};
    }
    if (json.size() > kMostStateBytes) {
        return fail(QStringLiteral("baseline too large"));
    }
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return fail(QStringLiteral("not a JSON object: %1").arg(error.errorString()));
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String(kFormat)) {
        return fail(QStringLiteral("not a folder sync baseline"));
    }
    if (root.value(QStringLiteral("version")).toInt() > kVersion) {
        return fail(QStringLiteral("written by a newer GameScrcpy"));
    }

    FolderSyncState state;
    state.pairId = root.value(QStringLiteral("pairId")).toString();
    state.generatedAt = wholeNumber(root.value(QStringLiteral("generatedAt")));
    const QJsonObject entries = root.value(QStringLiteral("entries")).toObject();
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        if (static_cast<int>(state.entries.size()) >= mostEntries) {
            break;
        }
        if (!usableRel(it.key()) || !it.value().isObject()) {
            continue;
        }
        const QJsonObject stored = it.value().toObject();
        const std::optional<SyncEntry> local = readEntry(stored.value(QStringLiteral("local")));
        const std::optional<SyncEntry> remote = readEntry(stored.value(QStringLiteral("remote")));
        if (!local || !remote) {
            continue;
        }
        state.entries.insert_or_assign(
            it.key(), SyncBaselineEntry{.local = *local,
                                         .remote = *remote,
                                         .syncedAt = wholeNumber(stored.value(QStringLiteral("syncedAt")))});
    }
    return state;
}

QByteArray writeFolderSyncState(const FolderSyncState& state)
{
    QJsonObject entries;
    for (const auto& [rel, entry] : state.entries) {
        QJsonObject stored;
        stored.insert(QStringLiteral("local"), writeEntry(entry.local));
        stored.insert(QStringLiteral("remote"), writeEntry(entry.remote));
        stored.insert(QStringLiteral("syncedAt"), static_cast<double>(entry.syncedAt));
        entries.insert(rel, stored);
    }
    QJsonObject root;
    root.insert(QStringLiteral("format"), QLatin1String(kFormat));
    root.insert(QStringLiteral("version"), kVersion);
    root.insert(QStringLiteral("pairId"), state.pairId);
    root.insert(QStringLiteral("generatedAt"), static_cast<double>(state.generatedAt));
    root.insert(QStringLiteral("entries"), entries);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

FolderSyncState loadFolderSyncState(const std::filesystem::path& file, QString* problem, int mostEntries)
{
    QFile handle(QString::fromStdWString(file.wstring()));
    if (!handle.exists()) {
        return FolderSyncState{};
    }
    if (!handle.open(QIODevice::ReadOnly)) {
        if (problem != nullptr) {
            const QString name = QString::fromStdWString(file.filename().wstring());
            *problem = QStringLiteral("cannot read %1").arg(name);
        }
        return FolderSyncState{};
    }
    const QByteArray json = handle.read(kMostStateBytes + 1);
    handle.close();
    return parseFolderSyncState(json, problem, mostEntries);
}

bool saveFolderSyncState(const std::filesystem::path& file, const FolderSyncState& state)
{
    // The first run of a pair has no state folder yet, and QSaveFile will not make one: it opens a
    // temporary file beside the target. Without this the first sync moves every file and then throws
    // the record away, so the next run treats the whole phone as new and pulls deleted files back.
    std::error_code folderError;
    const std::filesystem::path folder = file.parent_path();
    if (!folder.empty()) {
        std::filesystem::create_directories(folder, folderError);
        if (folderError) {
            return false;
        }
    }
    QSaveFile out(QString::fromStdWString(file.wstring()));
    if (!out.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QByteArray json = writeFolderSyncState(state);
    if (out.write(json) != json.size() || !out.commit()) {
        return false;
    }
    return true;
}

SyncTree baselineLocalTree(const FolderSyncState& state){
    SyncTree tree;
    for (const auto& [rel, entry] : state.entries) {
        tree.insert_or_assign(rel, entry.local);
    }
    return tree;
}

SyncTree baselineRemoteTree(const FolderSyncState& state)
{
    SyncTree tree;
    for (const auto& [rel, entry] : state.entries) {
        tree.insert_or_assign(rel, entry.remote);
    }
    return tree;
}

void recordSynced(FolderSyncState& state, SyncAction action, const QString& rel,
                  const std::optional<SyncEntry>& local, const std::optional<SyncEntry>& remote,
                  std::int64_t now)
{
    switch (action) {
    case SyncAction::Push:
    case SyncAction::Pull:
    case SyncAction::Adopt:
        if (local && remote) {
            state.entries.insert_or_assign(rel, SyncBaselineEntry{.local = *local,
                                                                  .remote = *remote,
                                                                  .syncedAt = now});
        } else {
            state.entries.erase(rel);
        }
        break;
    case SyncAction::QuarantineLocal:
    case SyncAction::DeleteLocal:
    case SyncAction::TrashRemote:
    case SyncAction::DeleteRemote:
    case SyncAction::Forget:
        state.entries.erase(rel);
        break;
    case SyncAction::None:
    case SyncAction::Conflict:
    case SyncAction::Skipped:
        break;
    }
}

QString syncStateFileName(const QString& pairId)
{
    QString name;
    name.reserve(pairId.size());
    for (const QChar letter : pairId) {
        name.append(letter.isLetterOrNumber() || letter == u'-' || letter == u'_' ? letter : u'_');
    }
    while (name.startsWith(u'.')) {
        name.remove(0, 1);
    }
    if (name.isEmpty()) {
        name = QStringLiteral("pair");
    }
    return name.left(64) + QStringLiteral(".state.json");
}

}

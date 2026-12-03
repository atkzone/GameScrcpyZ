#include "FolderSync.h"

#include <gs/adb/ShellProtocol.h>

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QStringView>

#include <algorithm>
#include <cstdlib>
#include <set>
#include <utility>
namespace gs::app {

namespace {

constexpr auto kFormat = "gamescrcpy.folder-sync";
constexpr int kVersion = 1;
constexpr qsizetype kMostConfigBytes = 4 * 1024 * 1024;
constexpr qsizetype kMostPairId = 64;

QString quotedRemote(const QString& path)
{
    return QString::fromStdString(adb::shellQuote(path.toStdString()));
}

// A file written before these knobs existed has no `tuning` object at all, so every key falls back to
// the default instead of being required. The result is cleaned, so a hand-edited 5000 becomes 200
// rather than a reason to refuse the whole file.
SyncTuning readTuning(const QJsonObject& stored)
{
    SyncTuning tuning;
    tuning.keepReports = stored.value(QStringLiteral("keepReports")).toInt(tuning.keepReports);
    tuning.lockRetries = stored.value(QStringLiteral("lockRetries")).toInt(tuning.lockRetries);
    tuning.quarantineDays = stored.value(QStringLiteral("quarantineDays")).toInt(tuning.quarantineDays);
    tuning.mtimeSlack = stored.value(QStringLiteral("mtimeSlack")).toInt(tuning.mtimeSlack);
    tuning.versioning = stored.value(QStringLiteral("versioning")).toBool(tuning.versioning);
    tuning.keepVersions = stored.value(QStringLiteral("keepVersions")).toInt(tuning.keepVersions);
    return cleanSyncTuning(tuning);
}

bool matchSegment(QStringView pattern, QStringView text)
{
    qsizetype p = 0;
    qsizetype t = 0;
    qsizetype star = -1;
    qsizetype mark = 0;
    while (t < text.size()) {
        if (p < pattern.size() && (pattern[p] == u'?' || pattern[p] == text[t])) {
            ++p;
            ++t;
        } else if (p < pattern.size() && pattern[p] == u'*') {
            star = p++;
            mark = t;
        } else if (star >= 0) {
            p = star + 1;
            t = ++mark;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == u'*') {
        ++p;
    }
    return p == pattern.size();
}

bool matchSegments(const QStringList& pattern, qsizetype step, const QStringList& parts, qsizetype at)
{
    while (step < pattern.size()) {
        if (pattern[step] == QLatin1String("**")) {
            for (qsizetype skip = at; skip <= parts.size(); ++skip) {
                if (matchSegments(pattern, step + 1, parts, skip)) {
                    return true;
                }
            }
            return false;
        }
        if (at >= parts.size() || !matchSegment(pattern[step], parts[at])) {
            return false;
        }
        ++step;
        ++at;
    }
    return at == parts.size();
}

}

SyncDirection parseSyncDirection(const QString& text)
{
    if (text == QLatin1String("up")) {
        return SyncDirection::Up;
    }
    if (text == QLatin1String("down")) {
        return SyncDirection::Down;
    }
    return SyncDirection::TwoWay;
}

SyncDeletePolicy parseSyncDeletePolicy(const QString& text)
{
    if (text == QLatin1String("propagate")) {
        return SyncDeletePolicy::Propagate;
    }
    if (text == QLatin1String("keep")) {
        return SyncDeletePolicy::Keep;
    }
    return SyncDeletePolicy::Quarantine;
}

QString syncDirectionName(SyncDirection direction)
{
    switch (direction) {
    case SyncDirection::Up:
        return QStringLiteral("up");
    case SyncDirection::Down:
        return QStringLiteral("down");
    case SyncDirection::TwoWay:
        break;
    }
    return QStringLiteral("two-way");
}

QString syncDeletePolicyName(SyncDeletePolicy policy)
{
    switch (policy) {
    case SyncDeletePolicy::Propagate:
        return QStringLiteral("propagate");
    case SyncDeletePolicy::Keep:
        return QStringLiteral("keep");
    case SyncDeletePolicy::Quarantine:
        break;
    }
    return QStringLiteral("quarantine");
}

SyncConflictPolicy parseSyncConflictPolicy(const QString& text)
{
    if (text == QLatin1String("local-wins")) {
        return SyncConflictPolicy::LocalWins;
    }
    if (text == QLatin1String("remote-wins")) {
        return SyncConflictPolicy::RemoteWins;
    }
    if (text == QLatin1String("newer-wins")) {
        return SyncConflictPolicy::NewerWins;
    }
    return SyncConflictPolicy::KeepBoth;
}

QString syncConflictPolicyName(SyncConflictPolicy policy)
{
    switch (policy) {
    case SyncConflictPolicy::LocalWins:
        return QStringLiteral("local-wins");
    case SyncConflictPolicy::RemoteWins:
        return QStringLiteral("remote-wins");
    case SyncConflictPolicy::NewerWins:
        return QStringLiteral("newer-wins");
    case SyncConflictPolicy::KeepBoth:
        break;
    }
    return QStringLiteral("keep-both");
}

std::optional<QString> cleanSyncRemoteRoot(const QString& path)
{
    const QString root = QStringLiteral("/sdcard");
    QString folder = path.trimmed();
    while (folder.size() > 1 && folder.endsWith(u'/')) {
        folder.chop(1);
    }
    if (folder != root && !folder.startsWith(root + u'/')) {
        return std::nullopt;
    }
    const QStringList parts = folder.mid(root.size()).split(u'/', Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        if (part == QLatin1String(".") || part == QLatin1String("..")) {
            return std::nullopt;
        }
    }
    return parts.isEmpty() ? root : root + u'/' + parts.join(u'/');
}

std::optional<QString> cleanSyncLocalRoot(const QString& path)
{
    QString folder = path.trimmed();
    if (folder.isEmpty()) {
        return std::nullopt;
    }
    folder = QDir::fromNativeSeparators(folder);
    if (!QDir::isAbsolutePath(folder)) {
        return std::nullopt;
    }
    folder = QDir::cleanPath(folder);
    while (folder.size() > 1 && folder.endsWith(u'/')) {
        folder.chop(1);
    }
    if (folder.isEmpty() || folder == QLatin1String(".")) {
        return std::nullopt;
    }
    return folder;
}

bool syncPatternMatches(const QString& pattern, const QString& path)
{
    QString clean = pattern.trimmed();
    while (clean.startsWith(u'/')) {
        clean.remove(0, 1);
    }
    if (clean.isEmpty() || path.isEmpty()) {
        return false;
    }
    if (clean.endsWith(u'/')) {
        clean += QStringLiteral("**");
    }
    const QStringList parts = path.split(u'/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return false;
    }
    if (!clean.contains(u'/')) {
        return matchSegment(clean, parts.back());
    }
    return matchSegments(clean.split(u'/', Qt::SkipEmptyParts), 0, parts, 0);
}

bool syncPathIgnored(const QString& rel)
{
    const QStringList parts = rel.split(u'/', Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        if (part == QLatin1String(".gamescrcpy-sync") || part == QLatin1String(".gamescrcpy-sync.lock")) {
            return true;
        }
    }
    return false;
}

bool syncPathWanted(const QString& rel, const QStringList& include, const QStringList& exclude)
{
    if (syncPathIgnored(rel)) {
        return false;
    }
    bool included = include.isEmpty();
    for (const QString& pattern : include) {
        if (syncPatternMatches(pattern, rel)) {
            included = true;
            break;
        }
    }
    if (!included) {
        return false;
    }
    for (const QString& pattern : exclude) {
        if (syncPatternMatches(pattern, rel)) {
            return false;
        }
    }
    return true;
}

namespace {

// Trims, drops empties and repeats, and holds the list at what a pair may store. Both the field the
// user types in and a hand-edited file go through this, so the run behaves the same either way.
QStringList cleanSyncPatterns(const QStringList& patterns)
{
    QStringList kept;
    for (const QString& raw : patterns) {
        const QString pattern = raw.trimmed();
        if (pattern.isEmpty() || pattern.size() > kMostSyncPattern ||
            kept.size() >= kMostSyncFilters || kept.contains(pattern)) {
            continue;
        }
        kept.append(pattern);
    }
    return kept;
}

}

QStringList parseSyncFilterList(const QString& text)
{
    QStringList pieces;
    QString current;
    for (const QChar character : text) {
        if (character == u'\n' || character == u'\r' || character == u',' || character == u';') {
            pieces.append(current);
            current.clear();
            continue;
        }
        current.append(character);
    }
    pieces.append(current);
    return cleanSyncPatterns(pieces);
}

QStringList parseSyncIncludeList(const QString& text)
{
    QStringList patterns = parseSyncFilterList(text);
    // An empty field means everything travels. Storing that as `**` keeps the file readable: a pair
    // with an empty include list would be one stray edit away from "sync nothing".
    if (patterns.isEmpty()) {
        patterns = QStringList{kEverythingPattern};
    }
    return patterns;
}

QString syncFilterListText(const QStringList& patterns)
{
    return patterns.join(u'\n');
}

std::vector<SyncSubentry> listSyncSubentries(const std::filesystem::path& root, const QString& rel,
                                             std::size_t most)
{
    QString below = rel;
    while (below.startsWith(u'/')) {
        below.remove(0, 1);
    }
    while (below.endsWith(u'/')) {
        below.chop(1);
    }
    for (const QString& step : below.split(u'/', Qt::SkipEmptyParts)) {
        if (step == QLatin1String("..") || step == QLatin1String(".")) {
            return {};
        }
    }
    std::filesystem::path where = root;
    if (!below.isEmpty()) {
        where /= std::filesystem::path(below.toStdString());
    }
    std::error_code failed;
    if (!std::filesystem::is_directory(where, failed)) {
        return {};
    }
    std::vector<SyncSubentry> out;
    std::filesystem::directory_iterator it(where, failed);
    if (failed) {
        return out;
    }
    for (const std::filesystem::directory_entry& entry : it) {
        if (out.size() >= most) {
            break;
        }
        const std::filesystem::file_status status = entry.symlink_status(failed);
        if (failed || std::filesystem::is_symlink(status)) {
            continue;
        }
        const bool directory = std::filesystem::is_directory(status);
        if (!directory && !std::filesystem::is_regular_file(status)) {
            continue;
        }
        const QString name = QString::fromStdString(entry.path().filename().string());
        if (name.isEmpty()) {
            continue;
        }
        SyncSubentry one;
        one.name = name;
        one.rel = below.isEmpty() ? name : below + u'/' + name;
        one.directory = directory;
        one.bytes = directory ? 0 : static_cast<std::int64_t>(std::filesystem::file_size(entry.path(), failed));
        if (failed) {
            one.bytes = 0;
        }
        out.push_back(std::move(one));
    }
    std::sort(out.begin(), out.end(), [](const SyncSubentry& a, const SyncSubentry& b) {
        if (a.directory != b.directory) {
            return a.directory;
        }
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QStringList syncFilterWithPattern(const QStringList& current, const QString& rel, bool directory, bool include)
{
    QString pattern = rel;
    while (pattern.startsWith(u'/')) {
        pattern.remove(0, 1);
    }
    if (pattern.isEmpty() || current.contains(pattern)) {
        return current;
    }
    if (directory && !pattern.endsWith(QLatin1String("/**"))) {
        pattern += QStringLiteral("/**");
    }
    QStringList next = current;
    if (include && next == QStringList{kEverythingPattern}) {
        next.clear();
    }
    if (next.size() >= kMostSyncFilters) {
        return current;
    }
    next.append(pattern);
    return next;
}

QStringList syncFilterWithoutPattern(const QStringList& current, const QString& pattern, bool include)
{
    QStringList next = current;
    if (!next.removeAll(pattern)) {
        return current;
    }
    if (include && next.isEmpty()) {
        next = QStringList{kEverythingPattern};
    }
    return next;
}

FolderSyncConfig parseFolderSyncConfig(const QByteArray& json, QString* problem)
{
    const auto fail = [problem](const QString& why) {
        if (problem != nullptr) {
            *problem = why;
        }
        return FolderSyncConfig{};
    };
    if (json.isEmpty()) {
        return FolderSyncConfig{};
    }
    if (json.size() > kMostConfigBytes) {
        return fail(QStringLiteral("file too large"));
    }
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return fail(QStringLiteral("not a JSON object: %1").arg(error.errorString()));
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String(kFormat)) {
        return fail(QStringLiteral("not a folder sync file"));
    }
    if (root.value(QStringLiteral("version")).toInt() > kVersion) {
        return fail(QStringLiteral("written by a newer GameScrcpy"));
    }

    FolderSyncConfig config;
    std::set<QString> ids;
    std::set<QString> places;
    for (const QJsonValue& value : root.value(QStringLiteral("pairs")).toArray()) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject stored = value.toObject();
        SyncPair pair;
        pair.id = stored.value(QStringLiteral("id")).toString().trimmed();
        if (pair.id.isEmpty() || pair.id.size() > kMostPairId || !ids.insert(pair.id).second) {
            continue;
        }
        pair.serial = stored.value(QStringLiteral("serial")).toString().trimmed();
        if (pair.serial.isEmpty()) {
            continue;
        }
        const std::optional<QString> local =
            cleanSyncLocalRoot(stored.value(QStringLiteral("local")).toString());
        const std::optional<QString> remote =
            cleanSyncRemoteRoot(stored.value(QStringLiteral("remote")).toString());
        if (!local || !remote) {
            continue;
        }
        pair.local = *local;
        pair.remote = *remote;
        // Two pairs over the same two folders would fight over the same files and both would look
        // wrong in the report. The first one wins; the repeat is dropped like any other bad entry.
        const QString place = pair.serial + u'\n' + pair.local + u'\n' + pair.remote;
        if (!places.insert(place).second) {
            continue;
        }
        pair.name = stored.value(QStringLiteral("name")).toString().trimmed();
        if (pair.name.isEmpty()) {
            pair.name = pair.local.section(u'/', -1);
        }
        if (pair.name.isEmpty()) {
            pair.name = pair.id;
        }
        pair.direction = parseSyncDirection(stored.value(QStringLiteral("direction")).toString());
        pair.deletePolicy = parseSyncDeletePolicy(stored.value(QStringLiteral("deletePolicy")).toString());
        pair.conflictPolicy =
            parseSyncConflictPolicy(stored.value(QStringLiteral("conflicts")).toString());
        pair.enabled = stored.value(QStringLiteral("enabled")).toBool(true);
        pair.preserveAttributes = stored.value(QStringLiteral("preserveAttributes")).toBool(true);
        pair.lastRunAt = static_cast<std::int64_t>(stored.value(QStringLiteral("lastRunAt")).toDouble(0));

        const QJsonObject filters = stored.value(QStringLiteral("filters")).toObject();
        const auto readPatterns = [](const QJsonValue& value) {
            QStringList patterns;
            for (const QJsonValue& each : value.toArray()) {
                if (each.isString()) {
                    patterns.append(each.toString());
                }
            }
            return cleanSyncPatterns(patterns);
        };
        QStringList include = readPatterns(filters.value(QStringLiteral("include")));
        pair.include = include.isEmpty() ? QStringList{kEverythingPattern} : include;
        pair.exclude = readPatterns(filters.value(QStringLiteral("exclude")));
        config.pairs.push_back(std::move(pair));
    }
    config.tuning = readTuning(root.value(QStringLiteral("tuning")).toObject());
    // A path that is longer than any installation, or one with a newline in it, would only be a
    // mistake; dropping it leaves the feature off instead of handing the shell something odd.
    const QString tool = root.value(QStringLiteral("compareTool")).toString().trimmed();
    if (!tool.isEmpty() && tool.size() <= kMostCompareToolLength && !tool.contains(u'\n')) {
        config.compareTool = tool;
    }
    return config;
}

QByteArray writeFolderSyncConfig(const FolderSyncConfig& config)
{
    QJsonArray pairs;
    for (const SyncPair& pair : config.pairs) {
        QJsonObject filters;
        filters.insert(QStringLiteral("include"), QJsonArray::fromStringList(pair.include));
        if (!pair.exclude.isEmpty()) {
            filters.insert(QStringLiteral("exclude"), QJsonArray::fromStringList(pair.exclude));
        }
        QJsonObject out;
        out.insert(QStringLiteral("id"), pair.id);
        out.insert(QStringLiteral("name"), pair.name);
        out.insert(QStringLiteral("serial"), pair.serial);
        out.insert(QStringLiteral("local"), pair.local);
        out.insert(QStringLiteral("remote"), pair.remote);
        out.insert(QStringLiteral("direction"), syncDirectionName(pair.direction));
        out.insert(QStringLiteral("enabled"), pair.enabled);
        out.insert(QStringLiteral("preserveAttributes"), pair.preserveAttributes);
        out.insert(QStringLiteral("deletePolicy"), syncDeletePolicyName(pair.deletePolicy));
        out.insert(QStringLiteral("conflicts"), syncConflictPolicyName(pair.conflictPolicy));
        out.insert(QStringLiteral("filters"), filters);
        if (pair.lastRunAt > 0) {
            out.insert(QStringLiteral("lastRunAt"), static_cast<double>(pair.lastRunAt));
        }
        pairs.append(out);
    }
    QJsonObject root;
    root.insert(QStringLiteral("format"), QLatin1String(kFormat));
    root.insert(QStringLiteral("version"), kVersion);
    root.insert(QStringLiteral("pairs"), pairs);
    QJsonObject tuning;
    tuning.insert(QStringLiteral("keepReports"), config.tuning.keepReports);
    tuning.insert(QStringLiteral("lockRetries"), config.tuning.lockRetries);
    tuning.insert(QStringLiteral("quarantineDays"), config.tuning.quarantineDays);
    tuning.insert(QStringLiteral("mtimeSlack"), config.tuning.mtimeSlack);
    tuning.insert(QStringLiteral("versioning"), config.tuning.versioning);
    tuning.insert(QStringLiteral("keepVersions"), config.tuning.keepVersions);
    root.insert(QStringLiteral("tuning"), tuning);
    if (!config.compareTool.isEmpty()) {
        root.insert(QStringLiteral("compareTool"), config.compareTool);
    }
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

FolderSyncConfig loadFolderSyncConfig(const std::filesystem::path& file, QString* problem)
{
    QFile handle(QString::fromStdWString(file.wstring()));
    if (!handle.exists()) {
        return FolderSyncConfig{};
    }
    if (!handle.open(QIODevice::ReadOnly)) {
        if (problem != nullptr) {
            const QString name = QString::fromStdWString(file.filename().wstring());
            *problem = QStringLiteral("cannot read %1").arg(name);
        }
        return FolderSyncConfig{};
    }
    const QByteArray json = handle.read(kMostConfigBytes + 1);
    handle.close();
    return parseFolderSyncConfig(json, problem);
}

bool saveFolderSyncConfig(const std::filesystem::path& file, const FolderSyncConfig& config)
{
    QSaveFile out(QString::fromStdWString(file.wstring()));
    if (!out.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QByteArray json = writeFolderSyncConfig(config);
    if (out.write(json) != json.size() || !out.commit()) {
        return false;
    }
    return true;
}

std::int32_t syncModeFromPermissions(std::filesystem::perms permissions)
{
    using Perms = std::filesystem::perms;
    const auto has = [permissions](Perms bit) { return (permissions & bit) != Perms::none; };
    std::int32_t mode = 0;
    if (has(Perms::owner_read)) {
        mode |= 0400;
    }
    if (has(Perms::owner_write)) {
        mode |= 0200;
    }
    if (has(Perms::owner_exec)) {
        mode |= 0100;
    }
    if (has(Perms::group_read)) {
        mode |= 0040;
    }
    if (has(Perms::group_write)) {
        mode |= 0020;
    }
    if (has(Perms::group_exec)) {
        mode |= 0010;
    }
    if (has(Perms::others_read)) {
        mode |= 0004;
    }
    if (has(Perms::others_write)) {
        mode |= 0002;
    }
    if (has(Perms::others_exec)) {
        mode |= 0001;
    }
    return mode;
}

std::filesystem::perms syncPermissionsFromMode(std::int32_t mode)
{
    using Perms = std::filesystem::perms;
    Perms permissions = Perms::none;
    if ((mode & 0400) != 0) {
        permissions |= Perms::owner_read;
    }
    if ((mode & 0200) != 0) {
        permissions |= Perms::owner_write;
    }
    if ((mode & 0100) != 0) {
        permissions |= Perms::owner_exec;
    }
    if ((mode & 0040) != 0) {
        permissions |= Perms::group_read;
    }
    if ((mode & 0020) != 0) {
        permissions |= Perms::group_write;
    }
    if ((mode & 0010) != 0) {
        permissions |= Perms::group_exec;
    }
    if ((mode & 0004) != 0) {
        permissions |= Perms::others_read;
    }
    if ((mode & 0002) != 0) {
        permissions |= Perms::others_write;
    }
    if ((mode & 0001) != 0) {
        permissions |= Perms::others_exec;
    }
    return permissions;
}

QString syncChmodCommand(const QString& remotePath, std::int32_t mode)
{
    const QString octal = QString::number(mode, 8).rightJustified(4, u'0');
    return QStringLiteral("chmod %1 %2").arg(octal, quotedRemote(remotePath));
}

QString syncTouchCommand(const QString& remotePath, std::int64_t mtime)
{
    const QString stamp =
        QDateTime::fromSecsSinceEpoch(mtime).toUTC().toString(QStringLiteral("yyyyMMddHHmm.ss"));
    return QStringLiteral("TZ=UTC touch -t %1 %2").arg(stamp, quotedRemote(remotePath));
}

QString syncTrashRoot()
{
    return QStringLiteral(".gamescrcpy-sync/trash");
}

QString syncTrashFolder(std::int64_t when)
{
    const QString day = QDateTime::fromSecsSinceEpoch(when).toUTC().toString(QStringLiteral("yyyyMMdd"));
    return syncTrashRoot() + u'/' + day;
}

QString syncTrashPath(const QString& rel, std::int64_t when)
{
    return syncTrashFolder(when) + u'/' + rel;
}

QString syncVersionsRoot()
{
    return QStringLiteral(".gamescrcpy-sync/versions");
}

QString syncVersionsFolder(const QString& rel)
{
    // Versions of `DCIM/a.png` sit in `versions/DCIM/`, one entry per overwrite, so the history of a
    // file lives beside the file's own parent and cannot collide with the file itself.
    const qsizetype slash = rel.lastIndexOf(u'/');
    const QString parent = slash < 0 ? QString() : rel.left(slash);
    return parent.isEmpty() ? syncVersionsRoot() : syncVersionsRoot() + u'/' + parent;
}

QString syncVersionPath(const QString& rel, std::int64_t when)
{
    const QString stamp =
        QDateTime::fromSecsSinceEpoch(when).toUTC().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const qsizetype slash = rel.lastIndexOf(u'/');
    const QString name = slash < 0 ? rel : rel.mid(slash + 1);
    return syncVersionsFolder(rel) + u'/' + stamp + u'-' + name;
}

QStringList staleSyncTrashDays(const QStringList& names, int keepDays, std::int64_t now)
{
    QStringList stale;
    if (keepDays <= 0) {
        return stale;
    }
    // Keeping three days means today and the two before it, so the cutoff day itself goes.
    const QDate cutoff = QDateTime::fromSecsSinceEpoch(now).toUTC().date().addDays(-keepDays);
    for (const QString& name : names) {
        // Days written by this program are exactly eight digits; anything else in the trash is the
        // user's own doing and is left where it is.
        if (name.size() != 8) {
            continue;
        }
        const QDate day = QDate::fromString(name, QStringLiteral("yyyyMMdd"));
        if (!day.isValid() || day > cutoff) {
            continue;
        }
        stale.append(name);
    }
    return stale;
}

std::int64_t parseClockSeconds(const QString& text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        return 0;
    }
    bool ok = false;
    const qint64 seconds = trimmed.toLongLong(&ok);
    return ok && seconds > 0 ? static_cast<std::int64_t>(seconds) : 0;
}

std::int64_t clockReferenceMs(std::int64_t beforeMs, std::int64_t afterMs)
{
    return beforeMs + (afterMs - beforeMs) / 2;
}

bool clockDriftMatters(std::int64_t offsetMs, int slackSeconds)
{
    const std::int64_t slackMs = static_cast<std::int64_t>(std::max(slackSeconds, 0)) * 1000;
    return std::llabs(offsetMs) > slackMs;
}

SyncPair copiedSyncPair(const SyncPair& pair, const QString& id, const QString& suffix)
{
    SyncPair copy = pair;
    copy.id = id;
    copy.name = pair.name.trimmed().isEmpty() ? suffix : pair.name + u' ' + suffix;
    copy.enabled = false;
    copy.lastRunAt = 0;
    return copy;
}

SyncTuning cleanSyncTuning(SyncTuning tuning) noexcept
{
    tuning.keepReports = std::clamp(tuning.keepReports, 1, kMostKeptReports);
    tuning.lockRetries = std::clamp(tuning.lockRetries, 0, kMostLockRetries);
    tuning.quarantineDays = std::clamp(tuning.quarantineDays, 0, kMostQuarantineDays);
    tuning.mtimeSlack = std::clamp(tuning.mtimeSlack, 0, kMostMtimeSlack);
    tuning.keepVersions = std::clamp(tuning.keepVersions, 1, kMostKeptVersions);
    return tuning;
}

int pruneSyncTrash(const std::filesystem::path& localRoot, int keepDays, std::int64_t now)
{
    if (keepDays <= 0) {
        return 0;
    }
    const std::filesystem::path trash = localRoot / L".gamescrcpy-sync" / L"trash";
    QDir folder(QString::fromStdWString(trash.wstring()));
    if (!folder.exists()) {
        return 0;
    }
    int removed = 0;
    const QStringList stale =
        staleSyncTrashDays(folder.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name), keepDays, now);
    for (const QString& name : stale) {
        QDir old(folder.filePath(name));
        if (old.removeRecursively()) {
            ++removed;
        }
    }
    return removed;
}

int pruneSyncVersions(const std::filesystem::path& localRoot, int keep)
{
    if (keep <= 0) {
        return 0;
    }
    const std::filesystem::path versions = localRoot / L".gamescrcpy-sync" / L"versions";
    std::error_code error;
    if (!std::filesystem::exists(versions, error) || !std::filesystem::is_directory(versions, error)) {
        return 0;
    }
    // Group every version file by the folder it sits in: one folder holds the whole history of one
    // file, so "keep the newest N" is "drop the oldest of each folder's contents". Names are
    // `<yyyyMMdd-HHmmss>-<name>`, which sorts oldest first.
    std::map<std::filesystem::path, std::vector<std::filesystem::path>> grouped;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::recursive_directory_iterator(versions, std::filesystem::directory_options::none, error)) {
        if (error) {
            return 0;
        }
        if (entry.is_regular_file(error) && !error) {
            grouped[entry.path().parent_path()].push_back(entry.path());
        }
    }
    int removed = 0;
    for (auto& [folder, files] : grouped) {
        if (files.size() <= static_cast<std::size_t>(keep)) {
            continue;
        }
        std::sort(files.begin(), files.end());
        const std::size_t over = files.size() - static_cast<std::size_t>(keep);
        for (std::size_t i = 0; i < over; ++i) {
            std::filesystem::remove(files[i], error);
            if (error) {
                error.clear();
            } else {
                ++removed;
            }
        }
    }
    return removed;
}

}

#include "FolderSyncPlan.h"

#include <QDateTime>

#include <algorithm>
#include <optional>
#include <set>

namespace gs::app {

namespace {

const SyncEntry* lookup(const SyncTree& tree, const QString& rel)
{
    const auto it = tree.find(rel);
    return it == tree.end() ? nullptr : &it->second;
}

}

bool syncEntriesAgree(const SyncEntry& one, const SyncEntry& other, std::int64_t slack)
{
    if (one.directory != other.directory) {
        return false;
    }
    if (one.directory) {
        // A folder has no content of its own: its mtime moves whenever a child is written, which would
        // make every folder look changed on every run.
        return true;
    }
    if (one.size != other.size) {
        return false;
    }
    const std::int64_t gap = one.mtime > other.mtime ? one.mtime - other.mtime : other.mtime - one.mtime;
    return gap <= slack;
}

QString syncActionName(SyncAction action)
{
    switch (action) {
    case SyncAction::None:
        return QStringLiteral("none");
    case SyncAction::Adopt:
        return QStringLiteral("adopt");
    case SyncAction::Push:
        return QStringLiteral("push");
    case SyncAction::Pull:
        return QStringLiteral("pull");
    case SyncAction::Conflict:
        return QStringLiteral("conflict");
    case SyncAction::QuarantineLocal:
        return QStringLiteral("quarantine-local");
    case SyncAction::DeleteLocal:
        return QStringLiteral("delete-local");
    case SyncAction::TrashRemote:
        return QStringLiteral("trash-remote");
    case SyncAction::DeleteRemote:
        return QStringLiteral("delete-remote");
    case SyncAction::Forget:
        return QStringLiteral("forget");
    case SyncAction::Skipped:
        break;
    }
    return QStringLiteral("skipped");
}

QString syncReasonName(SyncReason reason)
{
    switch (reason) {
    case SyncReason::Unchanged:
        return QStringLiteral("unchanged");
    case SyncReason::NewLocal:
        return QStringLiteral("new-local");
    case SyncReason::NewRemote:
        return QStringLiteral("new-remote");
    case SyncReason::SameContent:
        return QStringLiteral("same-content");
    case SyncReason::BothNew:
        return QStringLiteral("both-new");
    case SyncReason::ChangedLocal:
        return QStringLiteral("changed-local");
    case SyncReason::ChangedRemote:
        return QStringLiteral("changed-remote");
    case SyncReason::BothChanged:
        return QStringLiteral("both-changed");
    case SyncReason::DeletedLocal:
        return QStringLiteral("deleted-local");
    case SyncReason::DeletedRemote:
        return QStringLiteral("deleted-remote");
    case SyncReason::DeletedBoth:
        return QStringLiteral("deleted-both");
    case SyncReason::RemoteChangedLocalDeleted:
        return QStringLiteral("remote-changed-local-deleted");
    case SyncReason::LocalChangedRemoteDeleted:
        return QStringLiteral("local-changed-remote-deleted");
    case SyncReason::OneWayUp:
        return QStringLiteral("one-way-up");
    case SyncReason::OneWayDown:
        return QStringLiteral("one-way-down");
    case SyncReason::Chosen:
        return QStringLiteral("chosen");
    case SyncReason::ConflictLocalWon:
        return QStringLiteral("conflict-local-won");
    case SyncReason::ConflictRemoteWon:
        return QStringLiteral("conflict-remote-won");
    case SyncReason::DeletesKept:
        break;
    }
    return QStringLiteral("deletes-kept");
}

QString syncChoiceName(SyncChoice choice)
{
    switch (choice) {
    case SyncChoice::Follow:
        return QStringLiteral("follow");
    case SyncChoice::Push:
        return QStringLiteral("push");
    case SyncChoice::Pull:
        return QStringLiteral("pull");
    case SyncChoice::DeleteBoth:
        return QStringLiteral("delete-both");
    case SyncChoice::Skip:
        return QStringLiteral("skip");
    }
    return QStringLiteral("follow");
}

std::optional<SyncChoice> parseSyncChoice(const QString& text)
{
    if (text == QLatin1String("follow")) {
        return SyncChoice::Follow;
    }
    if (text == QLatin1String("push")) {
        return SyncChoice::Push;
    }
    if (text == QLatin1String("pull")) {
        return SyncChoice::Pull;
    }
    if (text == QLatin1String("delete-both")) {
        return SyncChoice::DeleteBoth;
    }
    if (text == QLatin1String("skip")) {
        return SyncChoice::Skip;
    }
    return std::nullopt;
}

QString syncExtensionOf(const QString& rel)
{
    const qsizetype slash = rel.lastIndexOf(u'/');
    const QString name = slash >= 0 ? rel.mid(slash + 1) : rel;
    // `.gitignore` is a name, not an extension, and `notes.` has nothing after the dot.
    const qsizetype dot = name.lastIndexOf(u'.');
    if (dot <= 0 || dot == name.size() - 1) {
        return {};
    }
    return name.mid(dot + 1).toLower();
}

QString syncConflictName(const QString& rel, const QString& from, std::int64_t when)
{
    const QString side = from == QLatin1String("local") ? QStringLiteral("local") : QStringLiteral("remote");
    const QString stamp =
        QDateTime::fromSecsSinceEpoch(when).toUTC().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const qsizetype slash = rel.lastIndexOf(u'/');
    const QString folder = slash < 0 ? QString() : rel.left(slash + 1);
    const QString name = slash < 0 ? rel : rel.mid(slash + 1);
    const QString suffix = QStringLiteral(".sync-conflict-%1-%2").arg(side, stamp);
    const qsizetype dot = name.lastIndexOf(u'.');
    // A leading dot is part of the name, not an extension: ".gitignore" has none.
    if (dot <= 0) {
        return folder + name + suffix;
    }
    return folder + name.left(dot) + suffix + name.mid(dot);
}

std::vector<SyncStep> planFolderSync(const SyncPair& pair, const SyncTree& baselineLocal,
                                     const SyncTree& baselineRemote, const SyncTree& local,
                                     const SyncTree& remote, SyncPlanOptions options)
{
    std::set<QString> keys;
    for (const SyncTree* tree : {&baselineLocal, &baselineRemote, &local, &remote}) {
        for (const auto& each : *tree) {
            keys.insert(each.first);
        }
    }

    std::vector<SyncStep> steps;
    steps.reserve(keys.size());
    // Read once: the same rules answer for every path below.
    const std::vector<GitIgnoreRule> rules = parseGitIgnoreRules(pair.ignore);
    for (const QString& rel : keys) {
        const SyncEntry* const baseHere = lookup(baselineLocal, rel);
        const SyncEntry* const baseThere = lookup(baselineRemote, rel);
        const SyncEntry* const here = lookup(local, rel);
        const SyncEntry* const there = lookup(remote, rel);
        // A path can come from a record that is no longer on either side; the folder flag then
        // decides whether a rule ending in '/' speaks about it.
        const bool directory = here != nullptr ? here->directory
                              : there != nullptr ? there->directory
                              : baseHere != nullptr ? baseHere->directory
                                                    : (baseThere != nullptr && baseThere->directory);
        if (!syncPathWanted(rel, rules, directory)) {
            continue;
        }

        SyncStep step{.rel = rel};
        const bool hadBaseline = baseHere != nullptr && baseThere != nullptr;
        if (!hadBaseline) {
            if (here != nullptr && there != nullptr) {
                if (syncEntriesAgree(*here, *there, options.mtimeSlack)) {
                    step.action = SyncAction::Adopt;
                    step.reason = SyncReason::SameContent;
                } else {
                    step.action = SyncAction::Conflict;
                    step.reason = SyncReason::BothNew;
                }
            } else if (here != nullptr) {
                step.action = SyncAction::Push;
                step.reason = SyncReason::NewLocal;
            } else if (there != nullptr) {
                step.action = SyncAction::Pull;
                step.reason = SyncReason::NewRemote;
            } else {
                continue;
            }
        } else if (here != nullptr && there != nullptr) {
            // When the two sides already agree there is normally nothing to move, and a baseline
            // taken at a different instant must not re-copy the file forever just because its time
            // drifted a second or two. But "agree" must not paper over a real edit: when both sides
            // changed size since the baseline and happened to land on the same size, that is a
            // both-changed conflict the conflict policy still has to settle (NewerWins leaves a
            // whole-second tie alone). A pure mtime drift with the size untouched is not a change.
            if (syncEntriesAgree(*here, *there, options.mtimeSlack)) {
                const bool localResized = baseHere->size != here->size;
                const bool remoteResized = baseThere->size != there->size;
                if (localResized && remoteResized) {
                    step.action = SyncAction::Conflict;
                    step.reason = SyncReason::BothChanged;
                } else {
                    step.action = SyncAction::None;
                    step.reason = SyncReason::Unchanged;
                }
            } else {
                const bool localChanged = !syncEntriesAgree(*baseHere, *here, options.mtimeSlack);
                const bool remoteChanged = !syncEntriesAgree(*baseThere, *there, options.mtimeSlack);
                if (!localChanged && !remoteChanged) {
                    step.action = SyncAction::None;
                    step.reason = SyncReason::Unchanged;
                } else if (localChanged && remoteChanged) {
                    step.action = SyncAction::Conflict;
                    step.reason = SyncReason::BothChanged;
                } else if (localChanged) {
                    step.action = SyncAction::Push;
                    step.reason = SyncReason::ChangedLocal;
                } else {
                    step.action = SyncAction::Pull;
                    step.reason = SyncReason::ChangedRemote;
                }
            }
        } else if (here != nullptr) {
            // Rows 11 and 12: the phone lost the file. A local change has to go back up, otherwise
            // the deletion is what travels — and it travels by moving this computer's copy aside,
            // because that is the copy still standing.
            if (!syncEntriesAgree(*baseHere, *here, options.mtimeSlack)) {
                step.action = SyncAction::Push;
                step.reason = SyncReason::LocalChangedRemoteDeleted;
            } else {
                step.action = SyncAction::QuarantineLocal;
                step.reason = SyncReason::DeletedRemote;
            }
        } else if (there != nullptr) {
            // Rows 9 and 10: this computer lost the file, the phone still has it. The deletion goes to
            // the phone: the copy that has to move aside is the one on the phone, not this side's,
            // which is exactly the file the user just deleted.
            if (!syncEntriesAgree(*baseThere, *there, options.mtimeSlack)) {
                step.action = SyncAction::Pull;
                step.reason = SyncReason::RemoteChangedLocalDeleted;
            } else {
                step.action = SyncAction::TrashRemote;
                step.reason = SyncReason::DeletedLocal;
            }
        } else {
            step.action = SyncAction::Forget;
            step.reason = SyncReason::DeletedBoth;
        }

        // The pair's conflict policy, applied before the direction check so a one-way pair still has
        // the last word: promising "this computer wins" must not make an upload-only pair download.
        // A row where one side holds a folder and the other a file is left as a conflict: those are
        // not two versions of one file, and "overwrite" would destroy a whole tree either way.
        if (step.action == SyncAction::Conflict && here != nullptr && there != nullptr &&
            here->directory == there->directory) {
            switch (pair.conflictPolicy) {
            case SyncConflictPolicy::KeepBoth:
                break;
            case SyncConflictPolicy::LocalWins:
                step.action = SyncAction::Push;
                step.reason = SyncReason::ConflictLocalWon;
                break;
            case SyncConflictPolicy::RemoteWins:
                step.action = SyncAction::Pull;
                step.reason = SyncReason::ConflictRemoteWon;
                break;
            case SyncConflictPolicy::NewerWins: {
                // adb rounds mtimes to the whole second, so a gap no larger than the slack is a tie.
                // A tie keeps both copies, which is the reading that cannot lose a version.
                const std::int64_t gap = here->mtime - there->mtime;
                if (gap > options.mtimeSlack) {
                    step.action = SyncAction::Push;
                    step.reason = SyncReason::ConflictLocalWon;
                } else if (gap < -options.mtimeSlack) {
                    step.action = SyncAction::Pull;
                    step.reason = SyncReason::ConflictRemoteWon;
                }
                break;
            }
            }
        }

        if (pair.direction == SyncDirection::Up &&
            (step.action == SyncAction::Pull || step.action == SyncAction::QuarantineLocal ||
             step.action == SyncAction::DeleteLocal)) {
            step.action = SyncAction::Skipped;
            step.reason = SyncReason::OneWayUp;
        } else if (pair.direction == SyncDirection::Down &&
                   (step.action == SyncAction::Push || step.action == SyncAction::TrashRemote ||
                    step.action == SyncAction::DeleteRemote)) {
            step.action = SyncAction::Skipped;
            step.reason = SyncReason::OneWayDown;
        }

        if (step.action == SyncAction::QuarantineLocal || step.action == SyncAction::DeleteLocal ||
            step.action == SyncAction::TrashRemote || step.action == SyncAction::DeleteRemote) {
            switch (pair.deletePolicy) {
            case SyncDeletePolicy::Keep:
                step.action = SyncAction::Skipped;
                step.reason = SyncReason::DeletesKept;
                break;
            case SyncDeletePolicy::Propagate:
                // DeletedLocal means this computer's copy went away, so the phone's copy is the one to
                // remove, and the other way round.
                step.action = step.reason == SyncReason::DeletedLocal ? SyncAction::DeleteRemote
                                                                     : SyncAction::DeleteLocal;
                break;
            case SyncDeletePolicy::Quarantine:
                break;
            }
        }
        steps.push_back(step);
    }
    return steps;
}

std::vector<SyncChoice> syncChoicesFor(bool hasLocal, bool hasRemote, SyncDirection direction)
{
    std::vector<SyncChoice> out;
    if (hasLocal && direction != SyncDirection::Down) {
        out.push_back(SyncChoice::Push);
    }
    if (hasRemote && direction != SyncDirection::Up) {
        out.push_back(SyncChoice::Pull);
    }
    if (hasLocal || hasRemote) {
        out.push_back(SyncChoice::DeleteBoth);
    }
    out.push_back(SyncChoice::Skip);
    return out;
}

std::vector<SyncStep> applySyncChoices(const std::vector<SyncStep>& steps, const SyncChoices& choices,
                                       const SyncPair& pair, const SyncTree& local, const SyncTree& remote)
{
    std::vector<SyncStep> out;
    out.reserve(steps.size());
    for (const SyncStep& step : steps) {
        const auto found = choices.find(step.rel);
        if (found == choices.end() || found->second == SyncChoice::Follow) {
            out.push_back(step);
            continue;
        }
        const bool localHas = lookup(local, step.rel) != nullptr;
        const bool remoteHas = lookup(remote, step.rel) != nullptr;
        if (found->second == SyncChoice::DeleteBoth) {
            // One line per copy that goes, so the report says where each removal happened.
            if (localHas) {
                out.push_back({step.rel,
                               pair.deletePolicy == SyncDeletePolicy::Propagate ? SyncAction::DeleteLocal
                                                                               : SyncAction::QuarantineLocal,
                               SyncReason::Chosen});
            }
            if (remoteHas) {
                out.push_back({step.rel,
                               pair.deletePolicy == SyncDeletePolicy::Propagate ? SyncAction::DeleteRemote
                                                                               : SyncAction::TrashRemote,
                               SyncReason::Chosen});
            }
            if (!localHas && !remoteHas) {
                out.push_back(step);
            }
            continue;
        }
        // The same answer the preview's menu was built from, asked once more because the folders may
        // have moved on since it was drawn. A decision that no longer applies is dropped and the
        // plan's own action stays, rather than a run inventing work.
        const std::vector<SyncChoice> allowed = syncChoicesFor(localHas, remoteHas, pair.direction);
        if (std::ranges::find(allowed, found->second) == allowed.end()) {
            out.push_back(step);
            continue;
        }
        SyncStep decided = step;
        switch (found->second) {
        case SyncChoice::Follow:
        case SyncChoice::DeleteBoth:
            break;
        case SyncChoice::Skip:
            decided.action = SyncAction::Skipped;
            decided.reason = SyncReason::Chosen;
            break;
        case SyncChoice::Push:
            decided.action = SyncAction::Push;
            decided.reason = SyncReason::Chosen;
            break;
        case SyncChoice::Pull:
            decided.action = SyncAction::Pull;
            decided.reason = SyncReason::Chosen;
            break;
        }
        out.push_back(decided);
    }
    return out;
}

SyncCounts countSyncSteps(const std::vector<SyncStep>& steps)
{
    SyncCounts counts;
    for (const SyncStep& step : steps) {
        switch (step.action) {
        case SyncAction::Push:
            if (step.reason == SyncReason::NewLocal) {
                ++counts.addedUp;
            } else {
                ++counts.updatedUp;
            }
            break;
        case SyncAction::Pull:
            if (step.reason == SyncReason::NewRemote) {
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
        case SyncAction::Skipped:
            ++counts.skipped;
            break;
        case SyncAction::None:
        case SyncAction::Adopt:
        case SyncAction::Forget:
            break;
        }
    }
    return counts;
}

}

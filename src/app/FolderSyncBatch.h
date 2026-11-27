#pragma once

#include "FolderSync.h"

#include <QString>
#include <QStringList>

namespace gs::app {

// One click on "Sync" can mean several pairs: everything the page has selected, or every enabled pair
// of the phone the capsule button belongs to. Deciding that is a small pure step, kept apart from the
// queue that runs it, so the choice can be checked without a phone and without a thread.
struct SyncBatchPlan {
    // In configuration order: the order the user arranged the pairs in is the order they run in.
    QStringList ids;
    // Pairs that were asked for but cannot run, with the reason. Empty when everything was accepted.
    QString problem;
    // Asked for something that is not configured, or a pair that is switched off.
    QStringList rejected;
};

// An empty `requested` means "all of them". Unknown ids and disabled pairs are rejected rather than
// silently dropped: the page has to be able to say why nothing happened.
[[nodiscard]] SyncBatchPlan planSyncBatch(const FolderSyncConfig& config, const QStringList& requested = {});

// The capsule button's request: every enabled pair that belongs to this phone.
[[nodiscard]] SyncBatchPlan planDeviceSyncBatch(const FolderSyncConfig& config, const QString& serial);

}

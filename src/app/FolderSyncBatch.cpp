#include "FolderSyncBatch.h"

#include <QCoreApplication>
#include <QSet>

namespace gs::app {

SyncBatchPlan planSyncBatch(const FolderSyncConfig& config, const QStringList& requested)
{
    SyncBatchPlan plan;
    const bool all = requested.isEmpty();
    QSet<QString> asked;
    for (const QString& id : requested) {
        if (!id.isEmpty()) {
            asked.insert(id);
        }
    }

    if (!all) {
        QSet<QString> known;
        for (const SyncPair& pair : config.pairs) {
            known.insert(pair.id);
        }
        // An id the page remembered but the configuration no longer has. Saying so is better than
        // syncing nothing and leaving the user to guess.
        for (const QString& id : requested) {
            if (!id.isEmpty() && !known.contains(id) && !plan.rejected.contains(id)) {
                plan.rejected << id;
            }
        }
    }

    for (const SyncPair& pair : config.pairs) {
        if (pair.id.isEmpty() || (!all && !asked.contains(pair.id))) {
            continue;
        }
        if (!pair.enabled) {
            // A switched-off pair that was explicitly asked for is a rejection; one that was simply
            // part of "all of them" is not worth mentioning.
            if (!all && !plan.rejected.contains(pair.id)) {
                plan.rejected << pair.id;
            }
            continue;
        }
        plan.ids << pair.id;
    }

    if (!plan.rejected.isEmpty()) {
        plan.problem = QCoreApplication::translate("FolderSyncService", "%1 requested pair(s) cannot run")
                           .arg(plan.rejected.size());
    } else if (plan.ids.isEmpty()) {
        plan.problem = QCoreApplication::translate("FolderSyncService", "nothing to sync");
    }
    return plan;
}

SyncBatchPlan planDeviceSyncBatch(const FolderSyncConfig& config, const QString& serial)
{
    SyncBatchPlan plan;
    if (serial.isEmpty()) {
        plan.problem = QCoreApplication::translate("FolderSyncService", "no phone");
        return plan;
    }
    int matching = 0;
    for (const SyncPair& pair : config.pairs) {
        if (pair.id.isEmpty() || !syncPairTouchesPhone(pair, serial)) {
            continue;
        }
        ++matching;
        if (pair.enabled) {
            plan.ids << pair.id;
        }
    }
    if (plan.ids.isEmpty()) {
        plan.problem =
            matching == 0
                ? QCoreApplication::translate("FolderSyncService", "this phone has no sync pairs")
                : QCoreApplication::translate("FolderSyncService", "every pair of this phone is switched off");
    }
    return plan;
}

}

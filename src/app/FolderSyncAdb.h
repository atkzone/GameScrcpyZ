#pragma once

#include "FolderSyncRun.h"

#include <gs/adb/AdbClient.h>

#include <QString>

namespace gs::app {

// Wires a run to a real phone. Kept apart from FolderSyncRun so the run itself stays testable without
// a device: the unit tests hand in their own transport and never touch this file.
[[nodiscard]] SyncTransport makeAdbSyncTransport(adb::AdbClient client, QString serial);

}

#include "AppCommandHost.h"

#include "DeviceManager.h"
#include "FilePanes.h"
#include "FolderSyncService.h"
#include "WirelessController.h"

#include <QCoreApplication>

namespace gs::app {

namespace {

// The command table asks for these facts on every refresh, so this stays a count under the service's
// own lock rather than building the whole pair list to throw it away.
int syncPairsOf(const QString& serial)
{
    const FolderSyncService* sync = FolderSyncService::instance();
    return sync == nullptr ? 0 : sync->enabledPairCount(serial);
}

}

AppCommandHost::AppCommandHost(DeviceManager& devices, WirelessController& wireless)
    : m_devices(devices), m_wireless(wireless)
{
}

std::vector<DeviceFacts> AppCommandHost::devices() const
{
    std::vector<DeviceFacts> all = m_devices.facts();
    for (DeviceFacts& facts : all) {
        facts.syncPairs = syncPairsOf(facts.serial);
    }
    return all;
}

std::optional<DeviceFacts> AppCommandHost::device(const QString& serial) const
{
    std::optional<DeviceFacts> facts = m_devices.facts(serial);
    if (facts) {
        facts->syncPairs = syncPairsOf(serial);
    }
    return facts;
}

bool AppCommandHost::canRetryAdb() const
{
    return m_devices.canRetryAdb() && !m_devices.adbStarting();
}

void AppCommandHost::retryAdb()
{
    m_devices.retryAdb();
}

void AppCommandHost::connectDevice(const QString& serial)
{
    m_devices.connectDevice(serial);
}

void AppCommandHost::disconnectDevice(const QString& serial)
{
    m_devices.disconnectDevice(serial);
}

void AppCommandHost::showWindow(const QString& serial)
{
    m_devices.showWindow(serial);
}

void AppCommandHost::setTransport(const QString& serial, int transport)
{
    m_devices.setTransport(serial, transport);
}

void AppCommandHost::setMuted(const QString& serial, bool muted)
{
    m_devices.setMuted(serial, muted);
}

void AppCommandHost::setVolume(const QString& serial, double volume)
{
    m_devices.setVolume(serial, volume);
}

void AppCommandHost::setScreenOff(const QString& serial, bool off)
{
    m_devices.setScreenOff(serial, off);
}

void AppCommandHost::setStayLit(const QString& serial, bool on)
{
    m_devices.setStayLit(serial, on);
}

void AppCommandHost::setSoundTakenOver(const QString& serial, bool on)
{
    m_devices.setSoundTakenOver(serial, on);
}

void AppCommandHost::setOrientation(const QString& serial, int orientation)
{
    m_devices.setOrientation(serial, orientation);
}

void AppCommandHost::pressKey(const QString& serial, int keycode)
{
    m_devices.pressKey(serial, keycode);
}

void AppCommandHost::copyOnPhone(const QString& serial)
{
    m_devices.copyOnPhone(serial);
}

void AppCommandHost::pasteOnPhone(const QString& serial)
{
    m_devices.pasteOnPhone(serial);
}

void AppCommandHost::setDiagnostics(const QString& serial, bool shown)
{
    m_devices.setDiagnostics(serial, shown);
}

void AppCommandHost::setFullScreen(const QString& serial, bool on)
{
    m_devices.setFullScreen(serial, on);
}

void AppCommandHost::setMini(const QString& serial, bool on)
{
    m_devices.setMini(serial, on);
}

void AppCommandHost::setEditing(const QString& serial, bool on)
{
    m_devices.setEditing(serial, on);
}

void AppCommandHost::editorAction(const QString& serial, const QString& action)
{
    m_devices.editorAction(serial, action);
}

void AppCommandHost::setMeasuringLatency(const QString& serial, bool on)
{
    m_devices.setMeasuringLatency(serial, on);
}

void AppCommandHost::toggleToolbar(const QString& serial)
{
    m_devices.toggleToolbar(serial);
}

void AppCommandHost::setKeymap(const QString& serial, bool on)
{
    m_devices.setKeymap(serial, on);
}

void AppCommandHost::setCameraLocked(const QString& serial, bool locked)
{
    m_devices.setCameraLocked(serial, locked);
}

void AppCommandHost::setKeyHints(const QString&, bool shown)
{
    m_devices.setKeyHints(shown);
}

void AppCommandHost::stepProfile(const QString& serial, int step)
{
    m_devices.stepProfile(serial, step);
}

void AppCommandHost::endWireless(const QString& serial)
{
    if (const auto facts = m_devices.facts(serial); facts && (facts->connected || facts->busy)) {
        m_devices.disconnectDevice(serial);
    }
    m_wireless.disconnectDevice(serial);
}

void AppCommandHost::connectOverNetwork(const QString& serial, const QString& name)
{
    m_wireless.connectOverNetwork(serial, name);
}

void AppCommandHost::setRecording(const QString& serial, bool on)
{
    m_devices.setRecording(serial, on);
}

void AppCommandHost::showSystemPanel(const QString& serial, protocol::SystemPanelAction action)
{
    m_devices.showSystemPanel(serial, action);
}

void AppCommandHost::syncFolders(const QString& serial)
{
    FolderSyncService* sync = FolderSyncService::instance();
    if (sync == nullptr) {
        return;
    }
    const QString problem = sync->syncDevice(serial);
    // The palette is not the sync page, so the queue's answer has to be a line in the window that
    // asked: either why nothing will run, or that the work went in.
    m_devices.notifyUser(problem.isEmpty()
                             ? QCoreApplication::translate("AppCommandHost", "Syncing this phone's folder pairs")
                             : problem,
                         problem.isEmpty() ? QStringLiteral("info") : QStringLiteral("bad"));
}

bool AppCommandHost::filePanesReady() const
{
    return FilePanes::instance() != nullptr;
}

bool AppCommandHost::filePanesSplit() const
{
    const FilePanes* panes = FilePanes::instance();
    return panes != nullptr && panes->split();
}

QString AppCommandHost::filePanesOrientation() const
{
    const FilePanes* panes = FilePanes::instance();
    return panes != nullptr ? panes->orientation() : QString();
}

namespace {

// The pane that owns the keyboard is the one a chord acts on, the same rule the page uses.
const PhoneFiles* focusedFiles()
{
    const FilePanes* panes = FilePanes::instance();
    if (panes == nullptr) {
        return nullptr;
    }
    return panes->focus() == 1 ? panes->secondPane() : panes->firstPane();
}

}

int AppCommandHost::fileSelectedCount() const
{
    const PhoneFiles* files = focusedFiles();
    return files != nullptr ? files->selectedCount() : 0;
}

bool AppCommandHost::fileCanChange() const
{
    const PhoneFiles* files = focusedFiles();
    return files != nullptr && files->online() && !files->busy();
}

void AppCommandHost::toggleFilePanesSplit()
{
    if (FilePanes* panes = FilePanes::instance()) {
        panes->setSplit(!panes->split());
    }
}

void AppCommandHost::quickSend(const QString& target)
{
    if (FilePanes* panes = FilePanes::instance()) {
        panes->quickSend(target);
    }
}

void AppCommandHost::toggleFilePanesOrientation()
{
    if (FilePanes* panes = FilePanes::instance(); panes != nullptr && panes->split()) {
        panes->setOrientation(panes->orientation() == QStringLiteral("vertical")
                                  ? QStringLiteral("horizontal")
                                  : QStringLiteral("vertical"));
    }
}

}

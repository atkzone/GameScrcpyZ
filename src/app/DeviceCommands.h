#pragma once

#include "CommandTable.h"

#include <gs/protocol/Enums.h>

#include <QString>

#include <functional>
#include <optional>
#include <vector>

namespace gs::app {

struct DeviceFacts {
    QString serial;
    QString name;
    QString deviceId;
    bool canConnect = false;
    bool connected = false;
    bool busy = false;
    bool audio = false;
    bool muted = false;
    double volume = 1.0;
    bool diagnostics = false;
    bool fullScreen = false;
    bool mini = false;
    bool editing = false;
    bool trying = false;
    bool logic = false;
    bool latencyTest = false;
    bool measuringLatency = false;
    bool keymap = false;
    bool hasProfile = false;
    bool cameraLocked = false;
    bool keyHints = false;
    int profiles = 0;
    bool screenControl = false;
    bool screenOff = false;
    // This phone is set to keep its display on while mirrored: Android 17 stops the launcher from
    // turning its pages once the panel is off, so a phone that must still be usable needs this.
    bool stayLit = false;
    // Whether this computer plays the phone's sound. When it does not, the volume control acts on the
    // phone's own volume instead.
    bool soundTakenOver = true;
    bool rotationControl = false;
    int orientation = 0;
    int transport = 0;
    bool transportChoice = true;
    bool wireless = false;
    bool usbDebugging = false;
    bool apps = false;
    bool files = false;
    bool noPicture = false;
    bool recording = false;
    bool systemPanel = false;
    // Folder pairs of this phone that a Sync all would run. Zero keeps "Sync now" out of the list
    // rather than offering a command that would report "nothing to do".
    int syncPairs = 0;
};

class DeviceCommandHost
{
public:
    virtual ~DeviceCommandHost() = default;

    [[nodiscard]] virtual std::vector<DeviceFacts> devices() const = 0;
    [[nodiscard]] virtual std::optional<DeviceFacts> device(const QString& serial) const = 0;
    [[nodiscard]] virtual bool canRetryAdb() const = 0;

    virtual void retryAdb() = 0;
    virtual void connectDevice(const QString& serial) = 0;
    virtual void disconnectDevice(const QString& serial) = 0;
    virtual void showWindow(const QString& serial) = 0;
    virtual void setTransport(const QString& serial, int transport) = 0;
    virtual void setMuted(const QString& serial, bool muted) = 0;
    virtual void setVolume(const QString& serial, double volume) = 0;
    virtual void setScreenOff(const QString& serial, bool off) = 0;
    // Keeps this phone's display on while mirrored, remembered per phone: Android 17 stops the
    // launcher from turning its pages after the panel is switched off, which no setting here can fix.
    virtual void setStayLit(const QString& /*serial*/, bool /*on*/) {}
    // Leaves the phone's sound on the phone: the settings page's audio.enabled written per phone.
    virtual void setSoundTakenOver(const QString& /*serial*/, bool /*on*/) {}
    virtual void setOrientation(const QString& serial, int orientation) = 0;
    virtual void pressKey(const QString& serial, int keycode) = 0;
    // Copy in the mirror window: the phone presses Ctrl+C itself, so the app in front copies what it
    // has selected, and the result comes back as the clipboard changing.
    virtual void copyOnPhone(const QString& /*serial*/) {}
    // Paste in the mirror window: the newest thing copied goes onto the phone's clipboard and the
    // phone presses Ctrl+V, so a text box there takes what was copied here.
    virtual void pasteOnPhone(const QString& /*serial*/) {}
    virtual void setDiagnostics(const QString& serial, bool shown) = 0;
    virtual void setFullScreen(const QString& serial, bool on) = 0;
    virtual void setMini(const QString& serial, bool on) = 0;
    virtual void setEditing(const QString& serial, bool on) = 0;
    virtual void editorAction(const QString& serial, const QString& action) = 0;
    virtual void setMeasuringLatency(const QString& serial, bool on) = 0;
    virtual void toggleToolbar(const QString& serial) = 0;
    virtual void setKeymap(const QString& serial, bool on) = 0;
    virtual void setCameraLocked(const QString& serial, bool locked) = 0;
    virtual void setKeyHints(const QString& serial, bool shown) = 0;
    virtual void stepProfile(const QString& serial, int step) = 0;
    virtual void endWireless(const QString& serial) = 0;
    virtual void connectOverNetwork(const QString&, const QString&) {}
    virtual void setRecording(const QString&, bool) {}
    virtual void showSystemPanel(const QString&, protocol::SystemPanelAction) {}
    // Runs every enabled folder pair of this phone, the same as the capsule button does, so the
    // palette can start a backup without walking to the sync page first.
    virtual void syncFolders(const QString&) {}
    // The files page's two-pane state outlives the page, so the palette can turn it over with the
    // page closed. These live on the host rather than reaching for the FilePanes singleton here, so
    // the command table stays testable without the whole file module behind it.
    [[nodiscard]] virtual bool filePanesReady() const { return false; }
    [[nodiscard]] virtual bool filePanesSplit() const { return false; }
    [[nodiscard]] virtual QString filePanesOrientation() const { return {}; }
    // What the file list has picked, so that a chord is only live while it would do something.
    // Enter and F2 want a row to act on, the rest want at least one entry.
    [[nodiscard]] virtual int fileSelectedCount() const { return 0; }
    // Online and not in the middle of an operation, which is what "may delete or rename" means.
    [[nodiscard]] virtual bool fileCanChange() const { return false; }
    virtual void toggleFilePanesSplit() {}
    // Sends what the file list has picked to one of the quick paths, by id.
    virtual void quickSend(const QString&) {}
    virtual void toggleFilePanesOrientation() {}
};

using UiRequest = std::function<void(const QString& id, const QString& target)>;

void addDeviceCommands(CommandTable& table, DeviceCommandHost& host, const UiRequest& request);
void addHubCommands(CommandTable& table, DeviceCommandHost& host, const UiRequest& request);
// The file manager and the folder sync page. Their keys are fixed for now -- only the mirror
// window can be rebound -- but they are commands so that the shortcut page can list them out of the
// same table the dispatcher reads, instead of a second list that would drift.
void addFileCommands(CommandTable& table, DeviceCommandHost& host, const UiRequest& request);
void addSyncCommands(CommandTable& table, DeviceCommandHost& host, const UiRequest& request);
[[nodiscard]] bool passesTyping(QStringView command) noexcept;

}

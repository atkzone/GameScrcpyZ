#pragma once

#include "CommandTable.h"
#include "DeviceCommands.h"
#include "KeyBinding.h"

#include <QKeyCombination>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

class QJSEngine;
class QKeyEvent;
class QQmlEngine;

namespace gs::app {

using ShortcutMap = std::map<std::string, std::string, std::less<>>;

struct ShortcutInfo {
    QString id;
    QString title;
    bool device = false;
    CommandScope scope = CommandScope::Global;
    // Listed but fixed: the page shows the keys and hides the record button.
    bool editable = true;
    QKeyCombination keys;
    QKeyCombination defaults;
    // The default in the form the page shows it: a chord can be a mouse button as well, which the
    // keyboard combination above cannot carry.
    Binding defaultChord;
    bool custom = false;
    bool conflicted = false;
    Binding binding;
    bool bound = false;
    QStringList caps;

    friend bool operator==(const ShortcutInfo&, const ShortcutInfo&) = default;
};

class Commands : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString currentDevice READ currentDevice NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool customized READ customized NOTIFY shortcutsChanged FINAL)
    Q_PROPERTY(QString pinchChord READ pinchChord NOTIFY pinchChordChanged FINAL)

public:
    static constexpr std::size_t kMaxRecent = 8;

    explicit Commands(DeviceCommandHost& host, QObject* parent = nullptr);
    ~Commands() override;

    static Commands* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);
    [[nodiscard]] static Commands* instance() noexcept { return s_instance; }

    [[nodiscard]] const CommandTable& table() const noexcept { return m_table; }
    [[nodiscard]] QString currentDevice() const;
    [[nodiscard]] QString resolve(const Command& command, const QString& target) const;
    [[nodiscard]] static QStringList keyCaps(QKeyCombination combination);
    [[nodiscard]] static QString keyText(QKeyCombination combination);
    [[nodiscard]] static QKeyCombination parseKeys(const QString& portable);
    [[nodiscard]] static QString portableKeys(QKeyCombination combination);
    [[nodiscard]] static QKeyCombination keysOf(const QKeyEvent& event);
    [[nodiscard]] static bool plain(QKeyCombination combination);

    void applyUserShortcuts(const ShortcutMap& shortcuts);
    void setShortcutStore(std::function<void(const ShortcutMap&)> store);
    [[nodiscard]] QKeyCombination shortcut(QStringView id) const;
    [[nodiscard]] Binding shortcutBinding(QStringView id) const;
    // Which module is being used right now, reported by the page that is showing: the file list and
    // the folder sync page each say so when they come up, and the main window says Hub when they go.
    // Chords are looked up in it first and in Global second.
    [[nodiscard]] CommandScope activeScope() const noexcept { return m_activeScope; }
    Q_INVOKABLE void setActiveScope(const QString& name);
    [[nodiscard]] Q_INVOKABLE QString activeScopeName() const;
    [[nodiscard]] QString match(QKeyCombination keys, CommandScope window) const;
    [[nodiscard]] QString matchMouse(Qt::MouseButton button, Qt::KeyboardModifiers modifiers, bool hold,
                                     CommandScope window) const;
    // Whether a shortcut uses the button with no modifiers at all. The mirror window asks this before
    // offering the extension menu on the right button: a chord such as Ctrl+right click still leaves
    // the bare click free for the menu, so only a bare binding has to take it away.
    [[nodiscard]] bool usesPlainMouse(Qt::MouseButton button, CommandScope window) const;
    // The chord whose held button turns a drag into a two-finger pinch. It is not a command: nothing
    // fires when it is pressed, the picture reads it while the button is down. It lives in the same
    // store as the shortcuts so that it is listed, recorded and reset next to them, and an empty
    // chord turns the gesture off.
    [[nodiscard]] static QString defaultPinchChord();
    [[nodiscard]] QString pinchChord() const;
    [[nodiscard]] Q_INVOKABLE QString pinchText() const;
    [[nodiscard]] Q_INVOKABLE QStringList pinchCaps() const;
    // Whether the pinch chord was changed from Ctrl with the left button, including turning it off.
    [[nodiscard]] Q_INVOKABLE bool pinchCustomized() const;
    Q_INVOKABLE bool setPinchChord(const QString& keys);
    Q_INVOKABLE void resetPinchChord();
    [[nodiscard]] std::vector<ShortcutInfo> shortcutList() const;
    [[nodiscard]] bool customized() const { return !m_user.empty(); }

    void applyRecentCommands(const std::vector<std::string>& ids);
    void setRecentStore(std::function<void(const std::vector<std::string>&)> store);
    [[nodiscard]] const QStringList& recentCommands() const noexcept { return m_recent; }
    void remember(const QString& id);

    Q_INVOKABLE bool trigger(const QString& id, const QString& target = {});
    // A quick path chord fired. The entries are not commands -- they come and go with the folders
    // the user names -- so the dispatcher hands the id straight over instead of looking one up.
    void quickSend(const QString& target);
    Q_INVOKABLE bool isEnabled(const QString& id, const QString& target = {}) const;
    Q_INVOKABLE bool isChecked(const QString& id, const QString& target = {}) const;
    Q_INVOKABLE QString title(const QString& id, const QString& target = {}) const;
    Q_INVOKABLE QString icon(const QString& id) const;
    Q_INVOKABLE QString shortcutText(const QString& id) const;
    Q_INVOKABLE QStringList shortcutCaps(const QString& id) const;
    Q_INVOKABLE QVariantMap device(const QString& serial) const;

    Q_INVOKABLE QStringList keyCapsOf(const QString& keys) const;
    Q_INVOKABLE bool plainKeys(const QString& keys) const;
    Q_INVOKABLE QString shortcutProblem(const QString& keys) const;
    Q_INVOKABLE QStringList conflicts(const QString& id, const QString& keys) const;
    // Which commands in these scopes already answer to the chord. Used by the quick paths, whose
    // keys live outside the table but must not collide with the ones inside it.
    [[nodiscard]] Q_INVOKABLE QStringList chordOwners(const QString& keys, const QString& scope) const;
    Q_INVOKABLE bool setShortcut(const QString& id, const QString& keys);
    Q_INVOKABLE void resetShortcut(const QString& id);
    Q_INVOKABLE void resetAllShortcuts();

public slots:
    void refresh();
    void scheduleRefresh();
    void retranslate();

Q_SIGNALS:
    // The module being used changed, which is what the shortcut page groups by.
    void activeScopeChanged();

    void stateChanged();
    void shortcutsChanged();
    void pinchChordChanged();
    void recentChanged();
    void uiRequested(const QString& id, const QString& target);

private:
    struct Entry {
        Binding chord;
        bool user = false;
        bool active = false;
    };

    [[nodiscard]] const Entry* binding(QStringView id) const;
    void setOverride(const Command& command, const Binding& chord);
    void rebuildShortcuts();
    void storeShortcuts();

    // The pinch chord is stored beside the shortcuts under this name, and is not a command.
    static constexpr std::string_view kPinchShortcut = "mirror.pinch";

    static inline Commands* s_instance = nullptr;

    DeviceCommandHost& m_host;
    CommandTable m_table;
    CommandScope m_activeScope = CommandScope::Hub;
    QString m_lastDevice;
    bool m_refreshQueued = false;
    ShortcutMap m_user;
    ShortcutMap m_kept;
    std::vector<Entry> m_bindings;
    std::function<void(const ShortcutMap&)> m_store;
    QStringList m_recent;
    std::function<void(const std::vector<std::string>&)> m_recentStore;
};

}

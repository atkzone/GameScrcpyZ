#include "Commands.h"

#include <QCoreApplication>
#include <QJSEngine>
#include <QKeyEvent>
#include <QKeySequence>
#include <QStringList>

#include <algorithm>
#include <numeric>

namespace gs::app {

using namespace Qt::StringLiterals;

namespace {

constexpr Qt::KeyboardModifiers kShortcutModifiers = kBindingModifiers;

bool bound(QKeyCombination keys)
{
    return boundKey(keys);
}

bool overlaps(CommandScope a, CommandScope b)
{
    return a == CommandScope::Global || b == CommandScope::Global || a == b;
}

Binding defaultBinding(const Command& command)
{
    if (boundChord(command.defaultChord)) {
        return command.defaultChord;
    }
    return Binding{.kind = boundKey(command.shortcut) ? BindingKind::Key : BindingKind::None,
                   .keys = command.shortcut};
}

QString keyName(Qt::Key key)
{
    switch (key) {
    case Qt::Key_Up:
        return u"↑"_s;
    case Qt::Key_Down:
        return u"↓"_s;
    case Qt::Key_Left:
        return u"←"_s;
    case Qt::Key_Right:
        return u"→"_s;
    case Qt::Key_Space:
        return QCoreApplication::translate("Keys", "Space");
    case Qt::Key_VolumeUp:
        return QCoreApplication::translate("Keys", "Volume Up");
    case Qt::Key_VolumeDown:
        return QCoreApplication::translate("Keys", "Volume Down");
    case Qt::Key_VolumeMute:
        return QCoreApplication::translate("Keys", "Mute");
    case Qt::Key_MediaPlay:
    case Qt::Key_MediaTogglePlayPause:
        return QCoreApplication::translate("Keys", "Play/Pause");
    case Qt::Key_MediaNext:
        return QCoreApplication::translate("Keys", "Next Track");
    case Qt::Key_MediaPrevious:
        return QCoreApplication::translate("Keys", "Previous Track");
    case Qt::Key_MediaStop:
        return QCoreApplication::translate("Keys", "Stop");
    default:
        return QKeySequence(key).toString(QKeySequence::PortableText);
    }
}

std::vector<std::string> standardIds(const QStringList& ids)
{
    std::vector<std::string> standard;
    standard.reserve(static_cast<std::size_t>(ids.size()));
    for (const QString& id : ids) {
        standard.push_back(id.toStdString());
    }
    return standard;
}

}

Commands::Commands(DeviceCommandHost& host, QObject* parent) : QObject(parent), m_host(host)
{
    Q_ASSERT(s_instance == nullptr);
    s_instance = this;
    const UiRequest request = [this](const QString& id, const QString& target) { emit uiRequested(id, target); };
    addDeviceCommands(m_table, m_host, request);
    addHubCommands(m_table, m_host, request);
    addFileCommands(m_table, m_host, request);
    addSyncCommands(m_table, m_host, request);
    rebuildShortcuts();
}

Commands::~Commands()
{
    s_instance = nullptr;
}

Commands* Commands::create(QQmlEngine*, QJSEngine*)
{
    Q_ASSERT(s_instance != nullptr);
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QString Commands::currentDevice() const
{
    const std::vector<DeviceFacts> devices = m_host.devices();
    const auto listed = [&devices](const QString& serial) {
        return std::ranges::any_of(devices, [&serial](const DeviceFacts& facts) { return facts.serial == serial; });
    };
    if (!m_lastDevice.isEmpty() && listed(m_lastDevice)) {
        return m_lastDevice;
    }
    if (std::ranges::count_if(devices, &DeviceFacts::connected) == 1) {
        return std::ranges::find_if(devices, &DeviceFacts::connected)->serial;
    }
    return devices.size() == 1 ? devices.front().serial : QString();
}

QString Commands::resolve(const Command& command, const QString& target) const
{
    if (command.target != CommandTarget::Device) {
        return {};
    }
    return target.isEmpty() ? currentDevice() : target;
}

QStringList Commands::keyCaps(QKeyCombination combination)
{
    if (!bound(combination)) {
        return {};
    }
    QStringList keys;
    const Qt::KeyboardModifiers modifiers = combination.keyboardModifiers();
    if (modifiers.testFlag(Qt::ControlModifier)) {
        keys.append(u"Ctrl"_s);
    }
    if (modifiers.testFlag(Qt::AltModifier)) {
        keys.append(u"Alt"_s);
    }
    if (modifiers.testFlag(Qt::ShiftModifier)) {
        keys.append(u"Shift"_s);
    }
    if (modifiers.testFlag(Qt::MetaModifier)) {
        keys.append(u"Win"_s);
    }
    keys.append(keyName(combination.key()));
    return keys;
}

QString Commands::keyText(QKeyCombination combination)
{
    return keyCaps(combination).join(u' ');
}

bool Commands::plain(QKeyCombination combination)
{
    const int key = combination.key();
    const bool function = key >= Qt::Key_F1 && key <= Qt::Key_F35;
    const bool media = key >= Qt::Key_Back && key < Qt::Key_unknown;
    return bound(combination) && !function && !media &&
           !combination.keyboardModifiers().testAnyFlags(Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
}

QKeyCombination Commands::parseKeys(const QString& portable)
{
    return parseKeyCombination(portable);
}

QString Commands::portableKeys(QKeyCombination combination)
{
    return bound(combination) ? QKeySequence(combination).toString(QKeySequence::PortableText) : QString();
}

QKeyCombination Commands::keysOf(const QKeyEvent& event)
{
    int key = event.key();
    const quint32 virtualKey = event.nativeVirtualKey();
    if ((virtualKey >= '0' && virtualKey <= '9') || (virtualKey >= 'A' && virtualKey <= 'Z')) {
        key = static_cast<int>(virtualKey);
    }
    if (key == 0 || key == Qt::Key_unknown || modifierKey(key)) {
        return {};
    }
    return QKeyCombination(event.modifiers() & kShortcutModifiers, static_cast<Qt::Key>(key));
}

void Commands::applyUserShortcuts(const ShortcutMap& shortcuts)
{
    m_user.clear();
    m_kept.clear();
    for (const auto& [id, keys] : shortcuts) {
        if (id == kPinchShortcut) {
            m_user.emplace(id, keys);
            continue;
        }
        const Command* command = m_table.find(QString::fromStdString(id));
        if (command == nullptr) {
            qInfo("keeping the shortcut for the unknown command %s unused", id.c_str());
            m_kept.emplace(id, keys);
            continue;
        }
        const std::optional<Binding> parsed = parseBinding(QString::fromStdString(keys));
        if (!keys.empty() && (!parsed || !bindingAllowed(*parsed))) {
            qWarning("keeping the shortcut \"%s\" for %s unused: not a usable binding", keys.c_str(), id.c_str());
            m_kept.emplace(id, keys);
            continue;
        }
        setOverride(*command, parsed.value_or(Binding{}));
    }
    rebuildShortcuts();
}

void Commands::setShortcutStore(std::function<void(const ShortcutMap&)> store)
{
    m_store = std::move(store);
}

QKeyCombination Commands::shortcut(QStringView id) const
{
    const Entry* found = binding(id);
    return found != nullptr && found->active && found->chord.kind == BindingKind::Key ? found->chord.keys
                                                                                     : QKeyCombination();
}

Binding Commands::shortcutBinding(QStringView id) const
{
    const Entry* found = binding(id);
    return found != nullptr && found->active ? found->chord : Binding{};
}

void Commands::setActiveScope(const QString& name)
{
    const CommandScope scope = commandScopeOf(name);
    if (scope == m_activeScope) {
        return;
    }
    m_activeScope = scope;
    emit activeScopeChanged();
}

QString Commands::activeScopeName() const
{
    return QString::fromLatin1(commandScopeName(m_activeScope));
}

QString Commands::match(QKeyCombination keys, CommandScope window) const
{
    if (!bound(keys)) {
        return {};
    }
    const auto& commands = m_table.all();
    for (std::size_t i = 0; i < commands.size(); ++i) {
        const Entry& candidate = m_bindings[i];
        const CommandScope scope = commands[i].scope;
        if (candidate.active && candidate.chord.kind == BindingKind::Key && candidate.chord.keys == keys &&
            (scope == CommandScope::Global || scope == window)) {
            return commands[i].id;
        }
    }
    return {};
}

QString Commands::matchMouse(Qt::MouseButton button, Qt::KeyboardModifiers modifiers, bool hold,
                             CommandScope window) const
{
    if (button == Qt::NoButton) {
        return {};
    }
    const auto& commands = m_table.all();
    for (std::size_t i = 0; i < commands.size(); ++i) {
        const Entry& candidate = m_bindings[i];
        const CommandScope scope = commands[i].scope;
        if (candidate.active && candidate.chord.kind == BindingKind::Mouse && candidate.chord.button == button &&
            candidate.chord.modifiers == modifiers && candidate.chord.hold == hold &&
            (scope == CommandScope::Global || scope == window)) {
            return commands[i].id;
        }
    }
    return {};
}

bool Commands::usesPlainMouse(Qt::MouseButton button, CommandScope window) const
{
    if (button == Qt::NoButton) {
        return false;
    }
    const auto& commands = m_table.all();
    for (std::size_t i = 0; i < commands.size(); ++i) {
        const Entry& candidate = m_bindings[i];
        const CommandScope scope = commands[i].scope;
        if (candidate.active && candidate.chord.kind == BindingKind::Mouse && candidate.chord.button == button &&
            candidate.chord.modifiers == Qt::NoModifier && (scope == CommandScope::Global || scope == window)) {
            return true;
        }
    }
    return false;
}

bool Commands::trigger(const QString& id, const QString& target)
{
    const Command* command = m_table.find(id);
    if (command == nullptr) {
        return false;
    }
    const QString resolved = command->target == CommandTarget::Topic ? target : resolve(*command, target);
    if (command->target == CommandTarget::Device && resolved.isEmpty()) {
        return false;
    }
    if (!command->enabled(resolved)) {
        return false;
    }
    command->run(resolved);
    if (command->target == CommandTarget::Device && resolved != m_lastDevice) {
        m_lastDevice = resolved;
        emit stateChanged();
    }
    return true;
}

void Commands::quickSend(const QString& target)
{
    if (m_host.fileSelectedCount() > 0) {
        m_host.quickSend(target);
    }
}

bool Commands::isEnabled(const QString& id, const QString& target) const
{
    const Command* command = m_table.find(id);
    if (command == nullptr) {
        return false;
    }
    const QString resolved = resolve(*command, target);
    return (command->target != CommandTarget::Device || !resolved.isEmpty()) && command->enabled(resolved);
}

bool Commands::isChecked(const QString& id, const QString& target) const
{
    const Command* command = m_table.find(id);
    if (command == nullptr || !command->checked) {
        return false;
    }
    const QString resolved = resolve(*command, target);
    return (command->target != CommandTarget::Device || !resolved.isEmpty()) && command->checked(resolved);
}

QString Commands::title(const QString& id, const QString& target) const
{
    const Command* command = m_table.find(id);
    if (command == nullptr) {
        return {};
    }
    const bool checked = command->checkedTitle != nullptr && isChecked(id, target);
    return QCoreApplication::translate("Commands", checked ? command->checkedTitle : command->title);
}

QString Commands::icon(const QString& id) const
{
    const Command* command = m_table.find(id);
    return command == nullptr ? QString() : command->icon;
}

QString Commands::shortcutText(const QString& id) const
{
    return bindingText(shortcutBinding(id));
}

QStringList Commands::shortcutCaps(const QString& id) const
{
    return bindingCaps(shortcutBinding(id));
}

QVariantMap Commands::device(const QString& serial) const
{
    const auto facts = m_host.device(serial);
    if (!facts) {
        return {};
    }
    return {{u"serial"_s, facts->serial}, {u"name"_s, facts->name}, {u"deviceId"_s, facts->deviceId}};
}

std::vector<ShortcutInfo> Commands::shortcutList() const
{
    std::vector<ShortcutInfo> list;
    const auto& commands = m_table.all();
    list.reserve(commands.size());
    for (std::size_t i = 0; i < commands.size(); ++i) {
        const Command& command = commands[i];
        const Entry& assigned = m_bindings[i];
        list.push_back({.id = command.id,
                        .title = QCoreApplication::translate("Commands", command.title),
                        .device = command.target == CommandTarget::Device,
                        .scope = command.scope,
                        .editable = commandEditable(command.scope),
                        .keys = assigned.chord.kind == BindingKind::Key ? assigned.chord.keys : QKeyCombination(),
                        .defaults = command.shortcut,
                        .defaultChord = defaultBinding(command),
                        .custom = assigned.user,
                        .conflicted = boundChord(assigned.chord) && !assigned.active,
                        .binding = assigned.chord,
                        .bound = boundChord(assigned.chord),
                        .caps = bindingCaps(assigned.chord)});
    }
    return list;
}

QStringList Commands::keyCapsOf(const QString& keys) const
{
    return bindingCaps(parseBinding(keys).value_or(Binding{}));
}

bool Commands::plainKeys(const QString& keys) const
{
    if (keys.trimmed().startsWith(u"Mouse:"_s, Qt::CaseInsensitive)) {
        return false;
    }
    return plain(parseKeys(keys));
}

QString Commands::shortcutProblem(const QString& keys) const
{
    const QString text = keys.trimmed();
    if (text.isEmpty()) {
        return {};
    }
    const std::optional<Binding> parsed = parseBinding(text);
    if (!parsed) {
        return QCoreApplication::translate("Commands", "This app cannot bind that chord.");
    }
    return bindingProblem(*parsed);
}

void Commands::applyRecentCommands(const std::vector<std::string>& ids)
{
    m_recent.clear();
    for (const std::string& id : ids) {
        const QString text = QString::fromStdString(id);
        if (!text.isEmpty() && !m_recent.contains(text) && static_cast<std::size_t>(m_recent.size()) < kMaxRecent) {
            m_recent.append(text);
        }
    }
    emit recentChanged();
}

void Commands::setRecentStore(std::function<void(const std::vector<std::string>&)> store)
{
    m_recentStore = std::move(store);
}

void Commands::remember(const QString& id)
{
    if (id.isEmpty() || (!m_recent.isEmpty() && m_recent.front() == id)) {
        return;
    }
    m_recent.removeAll(id);
    m_recent.prepend(id);
    while (static_cast<std::size_t>(m_recent.size()) > kMaxRecent) {
        m_recent.removeLast();
    }
    emit recentChanged();
    if (m_recentStore) {
        m_recentStore(standardIds(m_recent));
    }
}

QStringList Commands::conflicts(const QString& id, const QString& keys) const
{
    QStringList titles;
    const Command* command = m_table.find(id);
    const std::optional<Binding> wanted = parseBinding(keys);
    if (command == nullptr || !wanted || !boundChord(*wanted)) {
        return titles;
    }
    const auto& commands = m_table.all();
    for (std::size_t i = 0; i < commands.size(); ++i) {
        if (commands[i].id != id && sameChord(m_bindings[i].chord, *wanted) &&
            overlaps(command->scope, commands[i].scope)) {
            titles.append(QCoreApplication::translate("Commands", commands[i].title));
        }
    }
    return titles;
}

QStringList Commands::chordOwners(const QString& keys, const QString& scope) const
{
    QStringList titles;
    const std::optional<Binding> wanted = parseBinding(keys);
    const CommandScope where = commandScopeOf(scope);
    if (!wanted || !boundChord(*wanted)) {
        return titles;
    }
    const auto& commands = m_table.all();
    for (std::size_t i = 0; i < commands.size(); ++i) {
        if (sameChord(m_bindings[i].chord, *wanted) && overlaps(where, commands[i].scope)) {
            titles.append(QCoreApplication::translate("Commands", commands[i].title));
        }
    }
    return titles;
}

bool Commands::setShortcut(const QString& id, const QString& keys)
{
    const Command* command = m_table.find(id);
    const std::optional<Binding> wanted = parseBinding(keys);
    if (command == nullptr || !commandEditable(command->scope) ||
        (!keys.trimmed().isEmpty() && (!wanted || !bindingAllowed(*wanted)))) {
        return false;
    }
    const Binding chord = wanted.value_or(Binding{});
    if (boundChord(chord)) {
        const auto& commands = m_table.all();
        for (std::size_t i = 0; i < commands.size(); ++i) {
            if (commands[i].id != id && sameChord(m_bindings[i].chord, chord) &&
                overlaps(command->scope, commands[i].scope)) {
                setOverride(commands[i], {});
            }
        }
    }
    setOverride(*command, chord);
    rebuildShortcuts();
    storeShortcuts();
    return true;
}

void Commands::resetShortcut(const QString& id)
{
    const std::string key = id.toStdString();
    const bool user = m_user.erase(key) > 0;
    const bool kept = m_kept.erase(key) > 0;
    if (!user && !kept) {
        return;
    }
    rebuildShortcuts();
    storeShortcuts();
}

void Commands::resetAllShortcuts()
{
    const std::size_t kept = std::erase_if(
        m_kept, [this](const auto& entry) { return m_table.find(QString::fromStdString(entry.first)) != nullptr; });
    if (m_user.empty() && kept == 0) {
        return;
    }
    m_user.clear();
    rebuildShortcuts();
    storeShortcuts();
    emit pinchChordChanged();
}

QString Commands::defaultPinchChord()
{
    return u"Mouse:Left:Ctrl:hold"_s;
}

QString Commands::pinchChord() const
{
    const auto found = m_user.find(std::string(kPinchShortcut));
    return found == m_user.end() ? defaultPinchChord() : QString::fromStdString(found->second);
}

bool Commands::setPinchChord(const QString& keys)
{
    const QString trimmed = keys.trimmed();
    std::string stored;
    if (trimmed.isEmpty()) {
        // An empty chord is how the gesture is turned off; it is not the same as never setting it.
        stored.clear();
    } else {
        const std::optional<Binding> wanted = parseBinding(trimmed);
        if (!wanted || wanted->kind != BindingKind::Mouse || !bindingAllowed(*wanted)) {
            return false;
        }
        stored = portableBinding(*wanted).toStdString();
    }
    const auto found = m_user.find(std::string(kPinchShortcut));
    if (found != m_user.end() && found->second == stored) {
        return true;
    }
    m_user.insert_or_assign(std::string(kPinchShortcut), stored);
    storeShortcuts();
    emit pinchChordChanged();
    emit shortcutsChanged();
    return true;
}

QString Commands::pinchText() const
{
    const std::optional<Binding> chord = parseBinding(pinchChord());
    return chord ? bindingText(*chord) : QString();
}

QStringList Commands::pinchCaps() const
{
    const std::optional<Binding> chord = parseBinding(pinchChord());
    return chord ? bindingCaps(*chord) : QStringList();
}

bool Commands::pinchCustomized() const
{
    return m_user.contains(std::string(kPinchShortcut));
}

void Commands::resetPinchChord()
{
    if (m_user.erase(std::string(kPinchShortcut)) == 0) {
        return;
    }
    storeShortcuts();
    emit pinchChordChanged();
    emit shortcutsChanged();
}

void Commands::refresh()
{
    emit stateChanged();
}

void Commands::retranslate()
{
    emit shortcutsChanged();
    emit stateChanged();
}

void Commands::scheduleRefresh()
{
    if (m_refreshQueued) {
        return;
    }
    m_refreshQueued = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            m_refreshQueued = false;
            emit stateChanged();
        },
        Qt::QueuedConnection);
}

const Commands::Entry* Commands::binding(QStringView id) const
{
    const auto& commands = m_table.all();
    const auto found = std::ranges::find_if(commands, [id](const Command& command) { return command.id == id; });
    return found == commands.end() ? nullptr : &m_bindings[static_cast<std::size_t>(found - commands.begin())];
}

void Commands::setOverride(const Command& command, const Binding& chord)
{
    const std::string id = command.id.toStdString();
    m_kept.erase(id);
    const Binding defaults = defaultBinding(command);
    const bool unchanged = chord == defaults;
    if (unchanged) {
        m_user.erase(id);
    } else {
        m_user.insert_or_assign(id, portableBinding(chord).toStdString());
    }
}

void Commands::rebuildShortcuts()
{
    const auto& commands = m_table.all();
    m_bindings.assign(commands.size(), {});
    for (std::size_t i = 0; i < commands.size(); ++i) {
        const auto user = m_user.find(commands[i].id.toStdString());
        if (user == m_user.end()) {
            m_bindings[i].chord = defaultBinding(commands[i]);
        } else {
            m_bindings[i].chord = parseBinding(QString::fromStdString(user->second)).value_or(Binding{});
            m_bindings[i].user = true;
        }
    }
    std::vector<std::size_t> order(commands.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_partition(order, [this](std::size_t i) { return m_bindings[i].user; });
    for (const std::size_t i : order) {
        Entry& candidate = m_bindings[i];
        if (!boundChord(candidate.chord)) {
            continue;
        }
        candidate.active = std::ranges::none_of(order, [&](std::size_t j) {
            const Entry& other = m_bindings[j];
            return other.active && sameChord(other.chord, candidate.chord) &&
                   overlaps(commands[i].scope, commands[j].scope);
        });
    }
    emit shortcutsChanged();
    emit stateChanged();
}

void Commands::storeShortcuts()
{
    if (!m_store) {
        return;
    }
    ShortcutMap stored = m_kept;
    for (const auto& [id, keys] : m_user) {
        stored.insert_or_assign(id, keys);
    }
    m_store(stored);
}

}

#pragma once

#include "KeyBinding.h"

#include <QKeyCombination>
#include <QString>
#include <QStringView>

#include <cstdint>
#include <functional>
#include <vector>

namespace gs::app {

// Where a chord is looked up. One key can mean different things in different modules, so a binding
// is unique within its scope rather than across the program: Ctrl+F may search the file list and do
// something else entirely while a phone is mirrored.
enum class CommandScope : std::uint8_t { Global, Hub, Mirror, Files, Sync };

// The scope a page reports while it is the one being used.
[[nodiscard]] const char* commandScopeName(CommandScope scope);
[[nodiscard]] CommandScope commandScopeOf(const QString& name);
// Whether the key may be changed from the shortcut page. Only the mirror window can be rebound for
// now; the file manager and the sync page are listed so that their keys are visible, but fixed.
[[nodiscard]] bool commandEditable(CommandScope scope) noexcept;
enum class CommandTarget : std::uint8_t { None, Device, Topic };

struct Command {
    QString id;
    const char* title = "";
    const char* checkedTitle = nullptr;
    const char* description = "";
    const char* keywords = "";
    QString icon;
    QString group;
    const char* groupTitle = nullptr;
    CommandScope scope = CommandScope::Global;
    CommandTarget target = CommandTarget::None;
    QKeyCombination shortcut;
    // A default that is not a keyboard chord: the back and forward buttons and the wheel click are
    // what a phone's own navigation keys sit next to on a mouse. When it is unbound the keyboard
    // shortcut above is the default, so a command only ever names one of the two.
    Binding defaultChord{};
    std::function<bool(const QString& target)> enabled;
    std::function<bool(const QString& target)> checked;
    std::function<void(const QString& target)> run;
};

class CommandTable
{
public:
    static constexpr qsizetype kMaxIdLength = 64;

    [[nodiscard]] static bool validId(QStringView id);

    bool add(Command command);
    [[nodiscard]] const Command* find(QStringView id) const;
    [[nodiscard]] const std::vector<Command>& all() const noexcept { return m_commands; }

private:
    std::vector<Command> m_commands;
};

}

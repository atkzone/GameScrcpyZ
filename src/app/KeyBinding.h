#pragma once

#include <QKeyCombination>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <cstdint>
#include <optional>

namespace gs::app {

enum class BindingKind : std::uint8_t { None, Key, Mouse };

enum class MouseGesture : std::uint8_t { None, Click, Hold };

// The long-press threshold is a behaviour of its own: it is the time after which a
// press counts as a different gesture, not a wait for something to happen.
inline constexpr int kHoldMinMs = 200;
inline constexpr int kHoldDefaultMs = 350;
inline constexpr int kHoldMaxMs = 1000;
// A press that wanders further than this belongs to the pointer, not to the shortcut.
inline constexpr int kHoldMoveTolerancePx = 4;

struct Binding
{
    BindingKind kind = BindingKind::None;
    QKeyCombination keys;                  // kind == Key
    Qt::MouseButton button = Qt::NoButton; // kind == Mouse
    Qt::KeyboardModifiers modifiers;       // kind == Mouse
    bool hold = false;                     // kind == Mouse: long press instead of click

    friend bool operator==(const Binding&, const Binding&) = default;
};

// Portable text: keys keep QKeySequence::PortableText ("Ctrl+Shift+K"), mouse bindings
// read "Mouse:<button>:<modifiers>:<click|hold>", for example "Mouse:Back::click".
[[nodiscard]] std::optional<Binding> parseBinding(QStringView portable);
[[nodiscard]] QString portableBinding(const Binding& binding);
[[nodiscard]] QString bindingText(const Binding& binding);
[[nodiscard]] QStringList bindingCaps(const Binding& binding);

// Whether the chord may be bound at all (see the rules in docs/dev/FEATURE_MANUAL.md 5.3).
[[nodiscard]] bool bindingAllowed(const Binding& binding);
// Why this binding is refused, in the user's words; empty when it can be used. It lives next
// to bindingAllowed so the rule and the sentence explaining it cannot drift apart.
[[nodiscard]] QString bindingProblem(const Binding& binding);
// Whether the chord can fire anything: a bound key, or a known mouse button.
[[nodiscard]] bool boundChord(const Binding& binding);

// Two chords collide when they would both match the same event.
[[nodiscard]] bool sameChord(const Binding& a, const Binding& b);

[[nodiscard]] int clampHoldMs(int milliseconds);
// Decides the gesture of a finished press. Pure, so tests need no clock.
[[nodiscard]] MouseGesture classifyMouse(qint64 elapsedMs, int distancePx, int thresholdMs);

// 1..5 as printed on the keycaps: left, middle, right, back (X1), forward (X2).
[[nodiscard]] int mouseNumber(Qt::MouseButton button);
[[nodiscard]] QString mouseButtonToken(Qt::MouseButton button);
[[nodiscard]] Qt::MouseButton mouseButtonFromToken(QStringView token);

// The keyboard half, shared with Commands so both accept exactly the same strings.
inline constexpr Qt::KeyboardModifiers kBindingModifiers =
    Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier;

[[nodiscard]] QKeyCombination parseKeyCombination(QStringView portable);
[[nodiscard]] bool boundKey(QKeyCombination keys);
[[nodiscard]] bool modifierKey(int key);

}

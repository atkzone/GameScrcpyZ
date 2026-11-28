#include "KeyBinding.h"

#include "Commands.h"

#include <QCoreApplication>
#include <QKeySequence>

#include <algorithm>

namespace gs::app {

using namespace Qt::StringLiterals;

namespace {

constexpr Qt::KeyboardModifiers kButtonModifiers = Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier;

std::optional<Qt::KeyboardModifiers> parseModifiers(QStringView text)
{
    const QString trimmed = text.trimmed().toString();
    if (trimmed.isEmpty()) {
        return Qt::NoModifier;
    }
    Qt::KeyboardModifiers modifiers = Qt::NoModifier;
    const QStringList tokens = trimmed.split(u'+', Qt::SkipEmptyParts);
    if (tokens.isEmpty()) {
        return Qt::NoModifier;
    }
    for (const QString& token : tokens) {
        const QString name = token.trimmed().toLower();
        if (name == u"ctrl" || name == u"control") {
            modifiers |= Qt::ControlModifier;
        } else if (name == u"alt") {
            modifiers |= Qt::AltModifier;
        } else if (name == u"shift") {
            modifiers |= Qt::ShiftModifier;
        } else if (name == u"win" || name == u"meta") {
            modifiers |= Qt::MetaModifier;
        } else {
            return std::nullopt;
        }
    }
    return modifiers;
}

QString modifierText(Qt::KeyboardModifiers modifiers)
{
    QStringList tokens;
    if (modifiers.testFlag(Qt::ControlModifier)) {
        tokens.append(u"Ctrl"_s);
    }
    if (modifiers.testFlag(Qt::AltModifier)) {
        tokens.append(u"Alt"_s);
    }
    if (modifiers.testFlag(Qt::ShiftModifier)) {
        tokens.append(u"Shift"_s);
    }
    if (modifiers.testFlag(Qt::MetaModifier)) {
        tokens.append(u"Win"_s);
    }
    return tokens.join(u'+');
}

}

bool boundKey(QKeyCombination keys)
{
    const Qt::Key key = keys.key();
    return key != Qt::Key_unknown && key != Qt::Key(0);
}

bool modifierKey(int key)
{
    switch (key) {
    case Qt::Key_Shift:
    case Qt::Key_Control:
    case Qt::Key_Meta:
    case Qt::Key_Alt:
    case Qt::Key_AltGr:
    case Qt::Key_CapsLock:
    case Qt::Key_NumLock:
    case Qt::Key_ScrollLock:
    case Qt::Key_Super_L:
    case Qt::Key_Super_R:
    case Qt::Key_Hyper_L:
    case Qt::Key_Hyper_R:
        return true;
    default:
        return false;
    }
}

QKeyCombination parseKeyCombination(QStringView portable)
{
    const QKeySequence sequence = QKeySequence::fromString(portable.toString(), QKeySequence::PortableText);
    if (sequence.count() != 1) {
        return {};
    }
    const QKeyCombination keys = sequence[0];
    if (!boundKey(keys) || modifierKey(keys.key()) || (keys.keyboardModifiers() & ~kBindingModifiers).toInt() != 0) {
        return {};
    }
    return keys;
}

int mouseNumber(Qt::MouseButton button)
{
    switch (button) {
    case Qt::LeftButton:
        return 1;
    case Qt::MiddleButton:
        return 2;
    case Qt::RightButton:
        return 3;
    case Qt::BackButton:
        return 4;
    case Qt::ForwardButton:
        return 5;
    default:
        return 0;
    }
}

QString mouseButtonToken(Qt::MouseButton button)
{
    switch (button) {
    case Qt::LeftButton:
        return u"Left"_s;
    case Qt::MiddleButton:
        return u"Middle"_s;
    case Qt::RightButton:
        return u"Right"_s;
    case Qt::BackButton:
        return u"Back"_s;
    case Qt::ForwardButton:
        return u"Forward"_s;
    default:
        return {};
    }
}

Qt::MouseButton mouseButtonFromToken(QStringView token)
{
    // QStringView has trimmed() but no toLower(), so the copy to QString happens first.
    const QString name = token.toString().trimmed().toLower();
    if (name == u"left") {
        return Qt::LeftButton;
    }
    if (name == u"middle") {
        return Qt::MiddleButton;
    }
    if (name == u"right") {
        return Qt::RightButton;
    }
    if (name == u"back" || name == u"x1") {
        return Qt::BackButton;
    }
    if (name == u"forward" || name == u"x2") {
        return Qt::ForwardButton;
    }
    return Qt::NoButton;
}

std::optional<Binding> parseBinding(QStringView portable)
{
    const QString text = portable.trimmed().toString();
    if (text.isEmpty()) {
        return std::nullopt;
    }
    if (!text.startsWith(u"Mouse:"_s, Qt::CaseInsensitive)) {
        const QKeyCombination keys = parseKeyCombination(text);
        if (!boundKey(keys)) {
            return std::nullopt;
        }
        return Binding{.kind = BindingKind::Key, .keys = keys};
    }
    const QStringList parts = text.split(u':', Qt::KeepEmptyParts);
    if (parts.size() != 4) {
        return std::nullopt;
    }
    const Qt::MouseButton button = mouseButtonFromToken(parts.at(1));
    if (button == Qt::NoButton) {
        return std::nullopt;
    }
    const std::optional<Qt::KeyboardModifiers> modifiers = parseModifiers(parts.at(2));
    if (!modifiers) {
        return std::nullopt;
    }
    const QString action = parts.at(3).trimmed().toLower();
    if (action != u"click" && action != u"hold") {
        return std::nullopt;
    }
    return Binding{.kind = BindingKind::Mouse,
                   .button = button,
                   .modifiers = *modifiers,
                   .hold = action == u"hold"};
}

QString portableBinding(const Binding& binding)
{
    switch (binding.kind) {
    case BindingKind::Key:
        return boundKey(binding.keys) ? QKeySequence(binding.keys).toString(QKeySequence::PortableText) : QString();
    case BindingKind::Mouse: {
        const QString token = mouseButtonToken(binding.button);
        if (token.isEmpty()) {
            return {};
        }
        return u"Mouse:%1:%2:%3"_s.arg(token, modifierText(binding.modifiers),
                                       binding.hold ? u"hold"_s : u"click"_s);
    }
    case BindingKind::None:
        break;
    }
    return {};
}

QString bindingText(const Binding& binding)
{
    if (binding.kind == BindingKind::Key) {
        return Commands::keyText(binding.keys);
    }
    if (binding.kind != BindingKind::Mouse) {
        return {};
    }
    QString text = QCoreApplication::translate("Commands", "Mouse %1").arg(mouseNumber(binding.button));
    if (binding.modifiers != Qt::NoModifier) {
        text += u" + "_s + modifierText(binding.modifiers);
    }
    if (binding.hold) {
        text += u" \u00b7 "_s + QCoreApplication::translate("Commands", "Hold");
    }
    return text;
}

QStringList bindingCaps(const Binding& binding)
{
    if (binding.kind == BindingKind::Key) {
        return Commands::keyCaps(binding.keys);
    }
    if (binding.kind != BindingKind::Mouse) {
        return {};
    }
    QStringList caps;
    if (binding.modifiers.testFlag(Qt::ControlModifier)) {
        caps.append(u"Ctrl"_s);
    }
    if (binding.modifiers.testFlag(Qt::AltModifier)) {
        caps.append(u"Alt"_s);
    }
    if (binding.modifiers.testFlag(Qt::ShiftModifier)) {
        caps.append(u"Shift"_s);
    }
    if (binding.modifiers.testFlag(Qt::MetaModifier)) {
        caps.append(u"Win"_s);
    }
    caps.append(QCoreApplication::translate("Commands", "Mouse %1").arg(mouseNumber(binding.button)));
    if (binding.hold) {
        caps.append(QCoreApplication::translate("Commands", "Hold"));
    }
    return caps;
}

bool boundChord(const Binding& binding)
{
    if (binding.kind == BindingKind::Key) {
        return boundKey(binding.keys);
    }
    return binding.kind == BindingKind::Mouse && mouseNumber(binding.button) > 0;
}

bool bindingAllowed(const Binding& binding)
{
    if (binding.kind == BindingKind::Key) {
        return boundKey(binding.keys) && !modifierKey(binding.keys.key()) &&
               (binding.keys.keyboardModifiers() & ~kBindingModifiers).toInt() == 0;
    }
    if (binding.kind != BindingKind::Mouse || mouseNumber(binding.button) <= 0) {
        return false;
    }
    if ((binding.modifiers & ~kBindingModifiers).toInt() != 0) {
        return false;
    }
    // A bare left click is the finger on the picture and cannot mean anything else. Every other
    // button may stand alone: the right button only opens the extension menu, and that menu steps
    // aside by itself once the button is bound (MirrorWindow::applyClaims).
    return binding.button != Qt::LeftButton || (binding.modifiers & kButtonModifiers).toInt() != 0;
}

QString bindingProblem(const Binding& binding)
{
    if (bindingAllowed(binding)) {
        return {};
    }
    if (binding.kind == BindingKind::Mouse) {
        if (binding.button == Qt::LeftButton) {
            return QCoreApplication::translate(
                "Commands", "The left button clicks the picture, so it needs Ctrl, Alt or Win.");
        }
        return QCoreApplication::translate("Commands", "This app cannot bind that mouse button.");
    }
    return QCoreApplication::translate("Commands", "This app cannot bind that chord.");
}

bool sameChord(const Binding& a, const Binding& b)
{
    if (a.kind != b.kind) {
        return false;
    }
    switch (a.kind) {
    case BindingKind::Key:
        return a.keys == b.keys;
    case BindingKind::Mouse:
        return a.button == b.button && a.modifiers == b.modifiers && a.hold == b.hold;
    case BindingKind::None:
        break;
    }
    return false;
}

int clampHoldMs(int milliseconds)
{
    return std::clamp(milliseconds, kHoldMinMs, kHoldMaxMs);
}

MouseGesture classifyMouse(qint64 elapsedMs, int distancePx, int thresholdMs)
{
    if (elapsedMs < 0 || distancePx > kHoldMoveTolerancePx) {
        return MouseGesture::None;
    }
    return elapsedMs >= clampHoldMs(thresholdMs) ? MouseGesture::Hold : MouseGesture::Click;
}

}

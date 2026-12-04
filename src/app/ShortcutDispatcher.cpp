#include "ShortcutDispatcher.h"

#include "Commands.h"
#include "CommandTable.h"
#include "DeviceCommands.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>

#include <utility>

namespace gs::app {

namespace {

bool insidePopup(const QQuickItem* item)
{
    for (; item != nullptr; item = item->parentItem()) {
        if (item->inherits("QQuickPopupItem")) {
            return true;
        }
    }
    return false;
}

bool listOpen(const QQuickItem* item)
{
    if (item == nullptr || !item->inherits("QQuickComboBox")) {
        return false;
    }
    const auto* popup = item->property("popup").value<QObject*>();
    return popup != nullptr && popup->property("visible").toBool();
}

bool modalOpen(const QQuickWindow& window)
{
    for (const QQuickItem* layer : window.contentItem()->childItems()) {
        if (!layer->inherits("QQuickOverlay")) {
            continue;
        }
        for (const QQuickItem* item : layer->childItems()) {
            const QObject* popup = item->inherits("QQuickPopupItem") ? item->parent() : nullptr;
            if (popup != nullptr && item->isVisible() && popup->property("modal").toBool()) {
                return true;
            }
        }
    }
    return false;
}

// While a capture field waits for a chord it owns every button, so an existing binding
// cannot eat the very press the user is trying to record.
bool capturesMouse(const QQuickItem* focus)
{
    return focus != nullptr && focus->inherits("KeyCapture");
}

bool typesText(const QQuickItem* focus, const QKeyEvent& key)
{
    constexpr Qt::KeyboardModifiers altGr = Qt::ControlModifier | Qt::AltModifier;
    const QString text = key.text();
    return focus != nullptr && focus->flags().testFlag(QQuickItem::ItemAcceptsInputMethod) &&
           (key.modifiers() & altGr) == altGr && !text.isEmpty() && text.front().isPrint();
}

bool focusWants(QQuickWindow& window, const QKeyEvent& key)
{
    QKeyEvent query(QEvent::ShortcutOverride, key.key(), key.modifiers(), key.nativeScanCode(),
                    key.nativeVirtualKey(), key.nativeModifiers(), key.text(), key.isAutoRepeat(), key.count());
    query.ignore();
    QCoreApplication::sendEvent(&window, &query);
    return query.isAccepted();
}

quint32 keyCode(const QKeyEvent& key)
{
    return key.nativeVirtualKey() != 0 ? key.nativeVirtualKey() : static_cast<quint32>(key.key());
}

}

ShortcutDispatcher::ShortcutDispatcher(Commands& commands, MirrorOf mirrorOf, QObject* parent)
    : QObject(parent), m_commands(commands), m_mirrorOf(std::move(mirrorOf))
{
}

bool ShortcutDispatcher::eventFilter(QObject* watched, QEvent* event)
{
    const QEvent::Type type = event->type();
    if (type == QEvent::ApplicationStateChange &&
        static_cast<const QApplicationStateChangeEvent*>(event)->applicationState() != Qt::ApplicationActive) {
        m_held.clear();
        m_press.reset();
        return false;
    }
    if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease || type == QEvent::MouseMove) {
        auto* mouseWindow = qobject_cast<QQuickWindow*>(watched);
        return mouseWindow != nullptr && mouseEvent(*mouseWindow, event);
    }
    if (type != QEvent::KeyPress && type != QEvent::KeyRelease) {
        return false;
    }
    auto* window = qobject_cast<QQuickWindow*>(watched);
    if (window == nullptr) {
        return false;
    }
    const auto* key = static_cast<const QKeyEvent*>(event);
    const quint32 code = keyCode(*key);
    if (type == QEvent::KeyRelease) {
        return key->isAutoRepeat() ? m_held.contains(code) : m_held.remove(code);
    }
    if (key->isAutoRepeat()) {
        return m_held.contains(code);
    }
    m_held.remove(code);
    const std::optional<QString> mirror = m_mirrorOf ? m_mirrorOf(*window) : std::nullopt;
    const QString id = m_commands.match(Commands::keysOf(*key), mirror ? CommandScope::Mirror : m_commands.activeScope());
    if (id.isEmpty()) {
        // A quick path is not a command, so it is looked up here -- but only where it can act, and
        // only after everything that should keep the key (a field being typed in, a popup) has had
        // its chance.
        if (!mirror && m_quickOf && m_commands.activeScope() == CommandScope::Files) {
            const QString quick = m_quickOf(Commands::keysOf(*key));
            const QQuickItem* focus = window->activeFocusItem();
            if (!quick.isEmpty() && !insidePopup(focus) && !listOpen(focus) && !modalOpen(*window) &&
                !typesText(focus, *key) && !focusWants(*window, *key)) {
                m_commands.quickSend(quick);
                m_held.insert(code);
                return true;
            }
        }
        return false;
    }
    const QString serial = mirror.value_or(QString());
    if (mirror && m_blocked && m_blocked(serial, *key)) {
        return false;
    }
    const QString target = id == u"app.help" ? (m_topicOf ? m_topicOf(*window) : QString()) : serial;
    const QQuickItem* focus = window->activeFocusItem();
    const bool reserved = mirror && passesTyping(id);
    if (!m_commands.isEnabled(id, target) || insidePopup(focus) || listOpen(focus) || modalOpen(*window) ||
        (!reserved && (typesText(focus, *key) || focusWants(*window, *key))) || !m_commands.trigger(id, target)) {
        return false;
    }
    m_held.insert(code);
    return true;
}

bool ShortcutDispatcher::mouseEvent(QQuickWindow& window, QEvent* event)
{
    const QEvent::Type type = event->type();
    auto* mouse = static_cast<QMouseEvent*>(event);
    if (type == QEvent::MouseMove) {
        // Walking away with the button down hands the gesture back to the picture.
        if (m_press && (mouse->position().toPoint() - m_press->position).manhattanLength() > kHoldMoveTolerancePx) {
            m_press.reset();
        }
        return false;
    }
    const std::optional<QString> mirror = m_mirrorOf ? m_mirrorOf(window) : std::nullopt;
    const CommandScope scope = mirror ? CommandScope::Mirror : m_commands.activeScope();
    const QString serial = mirror.value_or(QString());
    if (type == QEvent::MouseButtonPress) {
        if (m_press) {
            return false;
        }
        // A keymap that already owns this button wins over a global shortcut.
        if (mirror && m_mouseBlocked && m_mouseBlocked(serial, mouse->button())) {
            return false;
        }
        const Qt::KeyboardModifiers modifiers = mouse->modifiers();
        const QString clickId = m_commands.matchMouse(mouse->button(), modifiers, false, scope);
        const QString holdId = m_commands.matchMouse(mouse->button(), modifiers, true, scope);
        if (clickId.isEmpty() && holdId.isEmpty()) {
            return false;
        }
        const QQuickItem* focus = window.activeFocusItem();
        if (insidePopup(focus) || listOpen(focus) || modalOpen(window) || capturesMouse(focus)) {
            return false;
        }
        Press press;
        press.button = mouse->button();
        press.modifiers = modifiers;
        press.clickId = clickId;
        press.holdId = holdId;
        press.target = serial;
        press.position = mouse->position().toPoint();
        press.clock.start();
        m_press = press;
        return true;
    }
    if (!m_press || m_press->button != mouse->button()) {
        return false;
    }
    const Press press = *m_press;
    m_press.reset();
    const int distance = (mouse->position().toPoint() - press.position).manhattanLength();
    const MouseGesture gesture = classifyMouse(press.clock.elapsed(), distance, m_holdMs);
    if (gesture == MouseGesture::None) {
        return true;
    }
    const QString id = gesture == MouseGesture::Hold ? press.holdId : press.clickId;
    if (id.isEmpty()) {
        return true;
    }
    const QString target = id == u"app.help" ? (m_topicOf ? m_topicOf(window) : QString()) : press.target;
    if (m_commands.isEnabled(id, target)) {
        m_commands.trigger(id, target);
    }
    return true;
}

}

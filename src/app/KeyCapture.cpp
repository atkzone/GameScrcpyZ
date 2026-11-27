#include "KeyCapture.h"

#include "Commands.h"

#include <QKeyEvent>
#include <QMouseEvent>

namespace gs::app {

namespace {

bool navigation(const QKeyEvent& event)
{
    return (event.key() == Qt::Key_Tab || event.key() == Qt::Key_Backtab) &&
           !event.modifiers().testAnyFlags(Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
}

}

KeyCapture::KeyCapture(QQuickItem* parent) : QQuickItem(parent)
{
    // Mouse buttons are bindable, so the capture field has to see all of them.
    setAcceptedMouseButtons(Qt::AllButtons);
}

void KeyCapture::setHoldThreshold(int milliseconds)
{
    const int clamped = clampHoldMs(milliseconds);
    if (clamped == m_holdMs) {
        return;
    }
    m_holdMs = clamped;
    emit holdThresholdChanged();
}

bool KeyCapture::event(QEvent* event)
{
    if (event->type() == QEvent::ShortcutOverride) {
        event->setAccepted(!navigation(*static_cast<QKeyEvent*>(event)));
        return true;
    }
    return QQuickItem::event(event);
}

void KeyCapture::keyPressEvent(QKeyEvent* event)
{
    if (navigation(*event)) {
        event->ignore();
        return;
    }
    event->accept();
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
        emit cancelled();
        return;
    }
    if (event->key() == Qt::Key_Backspace && event->modifiers() == Qt::NoModifier) {
        emit cleared();
        return;
    }
    const QString keys = Commands::portableKeys(Commands::keysOf(*event));
    if (!keys.isEmpty()) {
        emit captured(keys);
    }
}

void KeyCapture::mousePressEvent(QMouseEvent* event)
{
    event->accept();
    if (m_held) {
        return;
    }
    Held held;
    held.button = event->button();
    held.modifiers = event->modifiers() & kBindingModifiers;
    held.position = event->position().toPoint();
    held.clock.start();
    m_held = held;
}

void KeyCapture::mouseReleaseEvent(QMouseEvent* event)
{
    if (!m_held || m_held->button != event->button()) {
        event->ignore();
        return;
    }
    event->accept();
    const Held held = *m_held;
    m_held.reset();
    const int distance = (event->position().toPoint() - held.position).manhattanLength();
    const MouseGesture gesture = classifyMouse(held.clock.elapsed(), distance, m_holdMs);
    if (gesture == MouseGesture::None) {
        return;
    }
    const Binding binding{.kind = BindingKind::Mouse,
                          .button = held.button,
                          .modifiers = held.modifiers,
                          .hold = gesture == MouseGesture::Hold};
    const QString keys = portableBinding(binding);
    if (!keys.isEmpty()) {
        emit captured(keys);
    }
}

}

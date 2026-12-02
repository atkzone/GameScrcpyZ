#include "MirrorInputItem.h"

#include "ScreenPower.h"

#include <QGuiApplication>
#include <QHoverEvent>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <utility>

namespace gs::app {

namespace {

constexpr double kWheelStep = 120.0;
constexpr double kScrollUnitsPerStep = 256.0;
// The modifiers a pinch chord is compared against: Ctrl+Shift is not the same chord as Ctrl.
constexpr Qt::KeyboardModifiers kPinchModifiers =
    Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier;
constexpr std::array kKeyButtons{Qt::RightButton, Qt::MiddleButton, Qt::BackButton, Qt::ForwardButton};

std::uint8_t modifierBits(Qt::KeyboardModifiers modifiers) noexcept
{
    std::uint8_t bits = 0;
    if (modifiers.testFlag(Qt::ControlModifier)) {
        bits |= input::modifier::kCtrl;
    }
    if (modifiers.testFlag(Qt::ShiftModifier)) {
        bits |= input::modifier::kShift;
    }
    if (modifiers.testFlag(Qt::AltModifier)) {
        bits |= input::modifier::kAlt;
    }
    return bits;
}

}

MirrorInputItem::MirrorInputItem(QQuickItem* parent)
    : QQuickItem(parent)
{
    setAcceptedMouseButtons(Qt::AllButtons);
}

std::optional<input::Vec2> MirrorInputItem::normalized(const QRectF& content, QPointF position, bool clamped)
{
    if (!(content.width() > 0.0) || !(content.height() > 0.0)) {
        return std::nullopt;
    }
    const double x = (position.x() - content.left()) / content.width();
    const double y = (position.y() - content.top()) / content.height();
    if (!clamped && (x < 0.0 || x > 1.0 || y < 0.0 || y > 1.0)) {
        return std::nullopt;
    }
    return input::Vec2{std::clamp(x, 0.0, 1.0), std::clamp(y, 0.0, 1.0)};
}

std::int16_t MirrorInputItem::scrollUnits(int angleDelta) noexcept
{
    const double units = std::round(angleDelta * kScrollUnitsPerStep / kWheelStep);
    return static_cast<std::int16_t>(std::clamp(units, -32768.0, 32767.0));
}

int MirrorInputItem::mouseButtonBit(Qt::MouseButton button) noexcept
{
    switch (button) {
    case Qt::LeftButton:
        return 0x01;
    case Qt::RightButton:
        return 0x02;
    case Qt::MiddleButton:
        return 0x04;
    case Qt::BackButton:
        return 0x08;
    case Qt::ForwardButton:
        return 0x10;
    default:
        return 0;
    }
}

void MirrorInputItem::setRelativeMouse(bool on, QSizeF target, int turn)
{
    const bool turned = (turn & 3) != m_turn;
    const bool resized = target != m_target;
    m_target = target;
    m_turn = turn & 3;
    if (on == m_relative) {
        if (resized || turned) {
            m_pointerOnPhone.reset();
            m_rest = {};
            m_pendingRecenter = true;
        }
        return;
    }
    cancel();
    m_relative = on;
    m_pointerOnPhone.reset();
    m_rest = {};
    m_pendingRecenter = on;
    setAcceptHoverEvents(on);
}

void MirrorInputItem::follow(QPointF position)
{
    const bool front = window() != nullptr && window()->isActive();
    if (!m_relative || m_capturing || !front || !(m_content.width() > 0.0) || !(m_content.height() > 0.0) ||
        !std::isfinite(position.x()) || !std::isfinite(position.y())) {
        return;
    }
    const double scaleX = m_target.width() > 0.0 ? m_target.width() / m_content.width() : 1.0;
    const double scaleY = m_target.height() > 0.0 ? m_target.height() / m_content.height() : 1.0;
    const QPointF onPhone(std::clamp(position.x() - m_content.left(), 0.0, m_content.width()) * scaleX,
                          std::clamp(position.y() - m_content.top(), 0.0, m_content.height()) * scaleY);
    if (std::exchange(m_pendingRecenter, false)) {
        m_rest = {};
        m_pointerOnPhone = onPhone;
        emit mouseRecenter(static_cast<int>(std::lround(onPhone.x())), static_cast<int>(std::lround(onPhone.y())));
        return;
    }
    if (!m_pointerOnPhone) {
        m_pointerOnPhone = onPhone;
        return;
    }
    m_rest += onPhone - *m_pointerOnPhone;
    m_pointerOnPhone = onPhone;
    const int dx = static_cast<int>(std::trunc(m_rest.x()));
    const int dy = static_cast<int>(std::trunc(m_rest.y()));
    if (dx == 0 && dy == 0) {
        return;
    }
    m_rest -= QPointF(dx, dy);
    emit mouseMoved(dx, dy);
}

bool MirrorInputItem::pressRelative(QMouseEvent* event, bool down)
{
    const int bit = mouseButtonBit(event->button());
    if (bit == 0) {
        return false;
    }
    if (down) {
        constexpr std::array<std::pair<Qt::MouseButton, std::string_view>, 5> kSources{{{Qt::LeftButton, "Mouse.Left"},
                                                                                      {Qt::RightButton, "Mouse.Right"},
                                                                                      {Qt::MiddleButton, "Mouse.Middle"},
                                                                                      {Qt::BackButton, "Mouse.X1"},
                                                                                      {Qt::ForwardButton, "Mouse.X2"}}};
        for (const auto& [button, name] : kSources) {
            const std::optional<input::InputSource> source = input::parseSource(name);
            if (button == event->button() && source && claimed(*source, modifierBits(event->modifiers()))) {
                return false;
            }
        }
    }
    if (down == ((m_buttons & bit) != 0)) {
        return down;
    }
    m_buttons = down ? (m_buttons | bit) : (m_buttons & ~bit);
    if (down) {
        forceActiveFocus(Qt::MouseFocusReason);
        follow(event->position());
    }
    emit mouseButtonsChanged(m_buttons);
    return true;
}

void MirrorInputItem::setButtonKeys(std::map<Qt::MouseButton, std::uint32_t> keys)
{
    if (keys == m_buttonKeys) {
        return;
    }
    for (const Qt::MouseButton button : kKeyButtons) {
        if (m_keysHeld.testFlag(button)) {
            if (const std::optional<std::uint32_t> keycode = keycodeOf(button)) {
                emit androidKey(static_cast<int>(*keycode), 0, false, 0);
            }
        }
    }
    m_keysHeld = Qt::NoButton;
    m_buttonKeys = std::move(keys);
}

std::optional<std::uint32_t> MirrorInputItem::keycodeOf(Qt::MouseButton button) const
{
    const auto found = m_buttonKeys.find(button);
    return found != m_buttonKeys.end() ? std::optional<std::uint32_t>(found->second) : std::nullopt;
}

bool MirrorInputItem::claimed(input::InputSource source, std::uint8_t modifiers) const
{
    return std::ranges::any_of(m_claimed, [&](const input::Chord& chord) {
        return chord.source == source && (modifiers & chord.modifiers) == chord.modifiers;
    });
}

std::vector<input::Chord> MirrorInputItem::liveClaims(const input::Profile& profile,
                                                      const std::vector<input::CursorClaim>& claims,
                                                      const QList<bool>& live)
{
    std::vector<input::Chord> chords;
    for (const input::CursorClaim& claim : claims) {
        bool on = false;
        if (const auto at = static_cast<qsizetype>(claim.index); at < live.size()) {
            on = live[at];
        } else {
            on = claim.index < profile.controls.size() && profile.controls[claim.index].enabled;
        }
        if (on) {
            chords.push_back(claim.chord);
        }
    }
    return chords;
}

void MirrorInputItem::setCapturing(bool on)
{
    if (on == m_capturing) {
        return;
    }
    m_capturing = on;
    if (on) {
        cancel();
        ungrabMouse();
        if (m_relative) {
            emit mouseParked();
        }
    } else if (m_relative) {
        m_pointerOnPhone.reset();
        m_rest = {};
        m_pendingRecenter = true;
    }
    setAcceptedMouseButtons(on ? Qt::NoButton : Qt::AllButtons);
}

void MirrorInputItem::setTyping(bool on)
{
    if (on == m_typing) {
        return;
    }
    m_typing = on;
    if (!on) {
        releaseKeys();
    }
    setFlag(ItemAcceptsInputMethod, on);
    if (hasActiveFocus()) {
        QGuiApplication::inputMethod()->update(Qt::ImEnabled);
    }
}

QVariant MirrorInputItem::inputMethodQuery(Qt::InputMethodQuery query) const
{
    switch (query) {
    case Qt::ImEnabled:
        return m_typing;
    case Qt::ImCursorRectangle:
        return QRectF(m_lastPress.isNull() ? m_content.center() : m_lastPress, QSizeF(1, 1));
    case Qt::ImHints:
        return static_cast<int>(Qt::ImhNoPredictiveText);
    default:
        return QQuickItem::inputMethodQuery(query);
    }
}

bool MirrorInputItem::event(QEvent* event)
{
    if (event->type() == QEvent::ShortcutOverride && m_typing && textBoxWants(*static_cast<QKeyEvent*>(event))) {
        event->accept();
        return true;
    }
    return QQuickItem::event(event);
}

void MirrorInputItem::mousePressEvent(QMouseEvent* event)
{
    const Qt::MouseButton button = event->button();
    if (m_capturing) {
        event->ignore();
        return;
    }
    if (m_relative) {
        event->setAccepted(pressRelative(event, true));
        return;
    }
    // Ctrl with the left button is the second finger of a pinch: the mouse slides up or down and the
    // fingers move apart or together, which is how a zoom is done without a touch screen.
    if (m_pinchButton != Qt::NoButton && button == m_pinchButton &&
        (event->modifiers() & kPinchModifiers) == m_pinchModifiers && !m_touching) {
        const std::optional<input::Vec2> at = normalized(m_content, event->position(), false);
        if (!at) {
            event->ignore();
            return;
        }
        m_pinching = true;
        m_pinchSlide = 0;
        m_pinchCentre = *at;
        m_lastPress = event->position();
        forceActiveFocus(Qt::MouseFocusReason);
        const auto [first, second] = pinchFingers(0);
        emit pinched(input::CursorPhase::Down, first, second);
        event->accept();
        return;
    }
    if (button == Qt::LeftButton) {
        const std::optional<input::Vec2> at = normalized(m_content, event->position(), false);
        if (!at || m_touching) {
            event->setAccepted(m_touching);
            return;
        }
        m_touching = true;
        m_lastPress = event->position();
        forceActiveFocus(Qt::MouseFocusReason);
        emit touched(input::CursorPhase::Down, *at);
        event->accept();
        return;
    }
    const std::optional<std::uint32_t> keycode = keycodeOf(button);
    if (!keycode || m_keysHeld.testFlag(button)) {
        event->setAccepted(keycode.has_value());
        return;
    }
    m_keysHeld.setFlag(button);
    forceActiveFocus(Qt::MouseFocusReason);
    emit androidKey(static_cast<int>(*keycode), 0, true, 0);
    event->accept();
}

void MirrorInputItem::mouseMoveEvent(QMouseEvent* event)
{
    if (m_relative) {
        follow(event->position());
        event->accept();
        return;
    }
    if (m_pinching) {
        // Upwards opens the fingers (zoom in), downwards closes them (zoom out).
        m_pinchSlide = (m_lastPress.y() - event->position().y()) / std::max(m_content.height(), 1.0);
        const auto [first, second] = pinchFingers(m_pinchSlide);
        emit pinched(input::CursorPhase::Move, first, second);
        event->accept();
        return;
    }
    if (m_touching && event->buttons().testFlag(Qt::LeftButton)) {
        if (const std::optional<input::Vec2> at = normalized(m_content, event->position(), true)) {
            emit touched(input::CursorPhase::Move, *at);
        }
    }
    event->accept();
}

void MirrorInputItem::mouseReleaseEvent(QMouseEvent* event)
{
    const Qt::MouseButton button = event->button();
    if (m_relative) {
        static_cast<void>(pressRelative(event, false));
        event->accept();
        return;
    }
    if (m_pinching) {
        m_pinching = false;
        const auto [first, second] = pinchFingers(m_pinchSlide);
        emit pinched(input::CursorPhase::Up, first, second);
        event->accept();
        return;
    }
    if (button == Qt::LeftButton && std::exchange(m_touching, false)) {
        const std::optional<input::Vec2> at = normalized(m_content, event->position(), true);
        emit touched(at ? input::CursorPhase::Up : input::CursorPhase::Cancel, at.value_or(input::Vec2{}));
    } else if (m_keysHeld.testFlag(button)) {
        m_keysHeld.setFlag(button, false);
        if (const std::optional<std::uint32_t> keycode = keycodeOf(button)) {
            emit androidKey(static_cast<int>(*keycode), 0, false, 0);
        }
    }
    event->accept();
}

std::pair<input::Vec2, input::Vec2> MirrorInputItem::pinchFingers(double slide) const
{
    // A quarter of the picture is the comfortable starting spread; a full height of mouse travel
    // then halves or doubles the distance, which is what a pinch needs to feel like one.
    const double half = std::clamp(0.12 + slide * 0.5, 0.01, 0.49);
    const auto clamp01 = [](double value) { return std::clamp(value, 0.0, 1.0); };
    return {input::Vec2{m_pinchCentre.x, clamp01(m_pinchCentre.y - half)},
            input::Vec2{m_pinchCentre.x, clamp01(m_pinchCentre.y + half)}};
}

void MirrorInputItem::setPinchChord(Qt::MouseButton button, Qt::KeyboardModifiers modifiers)
{
    m_pinchButton = button;
    m_pinchModifiers = button == Qt::NoButton ? Qt::NoModifier : modifiers;
    if (m_pinching) {
        cancel();
    }
}

bool MirrorInputItem::tryToggleScreen(QPointF position, Qt::KeyboardModifiers modifiers)
{
    if (m_capturing || m_relative) {
        return false;
    }
    const bool onContent = normalized(m_content, position, false).has_value();
    const bool cooling = m_lastToggle.isValid() && m_lastToggle.elapsed() < screen::kToggleCooldownMs;
    const bool ctrl = modifiers.testFlag(Qt::ControlModifier);
    if (!screen::doubleTapToggles(m_doubleTap, onContent, ctrl, cooling)) {
        return false;
    }
    m_lastToggle.start();
    emit screenToggleWanted();
    return true;
}

void MirrorInputItem::mouseDoubleClickEvent(QMouseEvent* event)
{
    event->setAccepted(m_touching || m_keysHeld != Qt::NoButton || m_buttons != 0);
    if (event->button() == Qt::LeftButton) {
        static_cast<void>(tryToggleScreen(event->position(), event->modifiers()));
    }
}

void MirrorInputItem::mouseUngrabEvent()
{
    cancel();
}

void MirrorInputItem::hoverEnterEvent(QHoverEvent* event)
{
    follow(event->position());
    event->accept();
}

void MirrorInputItem::hoverMoveEvent(QHoverEvent* event)
{
    follow(event->position());
    event->accept();
}

void MirrorInputItem::hoverLeaveEvent(QHoverEvent* event)
{
    event->accept();
}

void MirrorInputItem::wheelEvent(QWheelEvent* event)
{
    const std::optional<input::Vec2> at = m_capturing ? std::nullopt : normalized(m_content, event->position(), false);
    if (!at) {
        event->ignore();
        return;
    }
    std::int16_t horizontal = scrollUnits(-event->angleDelta().x());
    std::int16_t vertical = scrollUnits(event->angleDelta().y());
    const std::uint8_t modifiers = modifierBits(event->modifiers());
    if (vertical != 0 &&
        claimed(*input::parseSource(vertical > 0 ? "Mouse.WheelUp" : "Mouse.WheelDown"), modifiers)) {
        vertical = 0;
    }
    if (horizontal != 0 &&
        claimed(*input::parseSource(horizontal > 0 ? "Mouse.WheelRight" : "Mouse.WheelLeft"), modifiers)) {
        horizontal = 0;
    }
    if (horizontal != 0 || vertical != 0) {
        emit scrolled(*at, horizontal, vertical);
    }
    event->accept();
}

void MirrorInputItem::keyPressEvent(QKeyEvent* event)
{
    if (!m_typing) {
        event->ignore();
        return;
    }
    if (typesText(event->text(), event->modifiers())) {
        emit typed(event->text());
        event->accept();
        return;
    }
    const std::optional<ForwardedKey> key = androidKeyOf(event->key(), event->modifiers());
    if (!key) {
        event->ignore();
        return;
    }
    const auto held = m_heldKeys.find(event->key());
    if (held != m_heldKeys.end() && event->isAutoRepeat()) {
        ++held->second.repeat;
    } else {
        m_heldKeys[event->key()] = HeldKey{.key = *key, .repeat = 0};
    }
    const HeldKey& now = m_heldKeys[event->key()];
    emit androidKey(static_cast<int>(now.key.keycode), static_cast<int>(now.key.metaState), true, now.repeat);
    event->accept();
}

void MirrorInputItem::keyReleaseEvent(QKeyEvent* event)
{
    const auto held = m_heldKeys.find(event->key());
    if (held == m_heldKeys.end()) {
        event->setAccepted(m_typing && typesText(event->text(), event->modifiers()));
        return;
    }
    if (event->isAutoRepeat()) {
        event->accept();
        return;
    }
    const ForwardedKey key = held->second.key;
    m_heldKeys.erase(held);
    emit androidKey(static_cast<int>(key.keycode), static_cast<int>(key.metaState), false, 0);
    event->accept();
}

void MirrorInputItem::inputMethodEvent(QInputMethodEvent* event)
{
    if (m_typing && !event->commitString().isEmpty()) {
        emit typed(event->commitString());
    }
    event->accept();
}

void MirrorInputItem::focusOutEvent(QFocusEvent* event)
{
    releaseKeys();
    if (std::exchange(m_buttons, 0) != 0) {
        emit mouseButtonsChanged(0);
    }
    QQuickItem::focusOutEvent(event);
}

void MirrorInputItem::cancel(){
    if (std::exchange(m_touching, false)) {
        emit touched(input::CursorPhase::Cancel, input::Vec2{});
    }
    if (std::exchange(m_pinching, false)) {
        const auto [first, second] = pinchFingers(m_pinchSlide);
        emit pinched(input::CursorPhase::Cancel, first, second);
    }
    if (std::exchange(m_buttons, 0) != 0) {
        emit mouseButtonsChanged(0);
    }
    for (const Qt::MouseButton button : kKeyButtons) {
        if (m_keysHeld.testFlag(button)) {
            if (const std::optional<std::uint32_t> keycode = keycodeOf(button)) {
                emit androidKey(static_cast<int>(*keycode), 0, false, 0);
            }
        }
    }
    m_keysHeld = Qt::NoButton;
}

void MirrorInputItem::releaseKeys()
{
    const std::map<int, HeldKey> held = std::exchange(m_heldKeys, {});
    for (const auto& entry : held) {
        const ForwardedKey& key = entry.second.key;
        emit androidKey(static_cast<int>(key.keycode), static_cast<int>(key.metaState), false, 0);
    }
}

}

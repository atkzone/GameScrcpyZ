#include "MirrorInputItem.h"

#include <QDebug>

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
    // Ctrl with the left button is a pinch: the mouse is one finger and its reflection through the
    // centre of the picture is the other, so moving the mouse anywhere scales and turns the content.
    if (!m_touching && pinchChord(button, event->modifiers())) {
        const std::optional<input::Vec2> at = normalized(pictureArea(), event->position(), false);
        if (!at) {
            event->ignore();
            return;
        }
        m_pinching = true;
        m_pinchMoves = 0;
        m_pinchLast = pinchFingers(*at);
        m_lastPress = event->position();
        forceActiveFocus(Qt::MouseFocusReason);
        emit pinched(input::CursorPhase::Down, m_pinchLast.first, m_pinchLast.second);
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
        applyPinchMove(event->position());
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
        applyPinchMove(event->position());
        qInfo("pinch: %d moves, lifted at %.3f,%.3f and %.3f,%.3f", m_pinchMoves, m_pinchLast.first.x,
              m_pinchLast.first.y, m_pinchLast.second.x, m_pinchLast.second.y);
        emit pinched(input::CursorPhase::Up, m_pinchLast.first, m_pinchLast.second);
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

std::pair<input::Vec2, input::Vec2> MirrorInputItem::pinchFingers(input::Vec2 mouse)
{
    // The second finger sits where the mouse would be if the picture were turned half a turn, which
    // is what scrcpy does: the two fingers then move together and apart in every direction, so the
    // distance changes with any movement and the angle turns with the mouse.
    const auto clamp01 = [](double value) { return std::clamp(value, 0.0, 1.0); };
    return {input::Vec2{clamp01(mouse.x), clamp01(mouse.y)},
            input::Vec2{clamp01(1.0 - mouse.x), clamp01(1.0 - mouse.y)}};
}

QRectF MirrorInputItem::pictureArea() const
{
    if (m_content.width() > 0.0 && m_content.height() > 0.0) {
        return m_content;
    }
    return QRectF(0.0, 0.0, width(), height());
}

void MirrorInputItem::applyPinchMove(QPointF position)
{
    const std::optional<input::Vec2> at = normalized(pictureArea(), position, true);
    if (!at) {
        return;
    }
    const std::pair<input::Vec2, input::Vec2> fingers = pinchFingers(*at);
    if (fingers == m_pinchLast) {
        return;
    }
    m_pinchLast = fingers;
    ++m_pinchMoves;
    emit pinched(input::CursorPhase::Move, fingers.first, fingers.second);
}

bool MirrorInputItem::pinchChord(Qt::MouseButton button, Qt::KeyboardModifiers modifiers) const
{
    return m_pinchButton != Qt::NoButton && button == m_pinchButton &&
           (modifiers & kPinchModifiers) == m_pinchModifiers;
}

void MirrorInputItem::stepPinch(input::Vec2 at, bool open)
{
    // A wheel step is one short pinch: the fingers start a tenth of the picture apart and open or
    // close by half that. All three frames go out at once; the phone sorts them by arrival, and a
    // timer here would be a fixed delay the source rules forbid.
    constexpr double base = 0.10;
    constexpr double step = 0.05;
    const auto clamp01 = [](double value) { return std::clamp(value, 0.0, 1.0); };
    // The fingers need room either side of the pointer, so a pointer near an edge turns the spread
    // through the axis that has the room.
    const bool vertical = at.y >= base + step && at.y <= 1.0 - base - step;
    const auto fingers = [&](double half) {
        if (vertical) {
            return std::pair<input::Vec2, input::Vec2>{input::Vec2{at.x, clamp01(at.y - half)},
                                                       input::Vec2{at.x, clamp01(at.y + half)}};
        }
        return std::pair<input::Vec2, input::Vec2>{input::Vec2{clamp01(at.x - half), at.y},
                                                   input::Vec2{clamp01(at.x + half), at.y}};
    };
    const auto [startFirst, startSecond] = fingers(open ? base : base + step);
    const auto [endFirst, endSecond] = fingers(open ? base + step : base);
    emit pinched(input::CursorPhase::Down, startFirst, startSecond);
    emit pinched(input::CursorPhase::Move, endFirst, endSecond);
    emit pinched(input::CursorPhase::Up, endFirst, endSecond);
}

void MirrorInputItem::setPinchChord(Qt::MouseButton button, Qt::KeyboardModifiers modifiers)
{
    m_pinchButton = button;
    m_pinchModifiers = button == Qt::NoButton ? Qt::NoModifier : modifiers;
    if (m_pinching) {
        cancel();
    }
}

bool MirrorInputItem::tryToggleScreen(QPointF position, Qt::KeyboardModifiers modifiers, Qt::MouseButton button)
{
    if (m_capturing || m_relative) {
        return false;
    }
    // The chord that starts a pinch owns its button: a second press is the zoom again, never a way
    // to switch the phone's display off under the user's hands.
    if (pinchChord(button, modifiers)) {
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
        static_cast<void>(tryToggleScreen(event->position(), event->modifiers(), event->button()));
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
    if (m_pinching) {
        applyPinchMove(event->position());
        event->accept();
        return;
    }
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
    // The wheel with the pinch chord held is a zoom step at the pointer, not a scroll; it also skips
    // the claim test, because a keymap that owns the wheel should not take this away.
    if (m_pinchModifiers != Qt::NoModifier && m_pinchButton != Qt::NoButton &&
        (event->modifiers() & kPinchModifiers) == m_pinchModifiers && event->angleDelta().y() != 0) {
        if (!m_pinching) {
            stepPinch(*at, event->angleDelta().y() > 0);
        }
        event->accept();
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

void MirrorInputItem::cancel()
{
    if (std::exchange(m_touching, false)) {
        emit touched(input::CursorPhase::Cancel, input::Vec2{});
    }
    if (std::exchange(m_pinching, false)) {
        emit pinched(input::CursorPhase::Cancel, m_pinchLast.first, m_pinchLast.second);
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

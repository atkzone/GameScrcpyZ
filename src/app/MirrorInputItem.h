#pragma once

#include "KeyForwarding.h"
#include "Settings.h"

#include <gs/input/Geometry.h>
#include <gs/input/MappingEngine.h>

#include <QElapsedTimer>
#include <QList>
#include <QPointF>
#include <QQuickItem>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVariant>

#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace gs::app {

class MirrorInputItem final : public QQuickItem
{
    Q_OBJECT

public:
    explicit MirrorInputItem(QQuickItem* parent = nullptr);

    void setContentRect(const QRectF& rect) { m_content = rect; }
    void setCapturing(bool on);
    [[nodiscard]] bool capturing() const noexcept { return m_capturing; }
    void setDoubleTapToggle(settings::ScreenToggle mode) noexcept { m_doubleTap = mode; }
    void setTyping(bool on);
    [[nodiscard]] bool typing() const noexcept { return m_typing; }
    void setRelativeMouse(bool on, QSizeF target = {}, int turn = 0);
    [[nodiscard]] bool relativeMouse() const noexcept { return m_relative; }

    [[nodiscard]] static std::optional<input::Vec2> normalized(const QRectF& content, QPointF position, bool clamped);
    [[nodiscard]] static std::int16_t scrollUnits(int angleDelta) noexcept;
    [[nodiscard]] static int mouseButtonBit(Qt::MouseButton button) noexcept;
    // Switches the phone's display if the mode, the place and the cooldown allow it, and says
    // whether it did. Hosts that take the double-click before this item sees it call this themselves.
    [[nodiscard]] bool tryToggleScreen(QPointF position, Qt::KeyboardModifiers modifiers);
    void setButtonKeys(std::map<Qt::MouseButton, std::uint32_t> keys);
    [[nodiscard]] std::optional<std::uint32_t> keycodeOf(Qt::MouseButton button) const;
    void setClaimedInputs(std::vector<input::Chord> chords) { m_claimed = std::move(chords); }
    [[nodiscard]] bool claimed(input::InputSource source, std::uint8_t modifiers = 0) const;
    [[nodiscard]] static std::vector<input::Chord> liveClaims(const input::Profile& profile,
                                                              const std::vector<input::CursorClaim>& claims,
                                                              const QList<bool>& live);

    [[nodiscard]] QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

    // The chord whose held button turns a drag into a two-finger pinch, and Qt::NoButton to turn the
    // gesture off. Ctrl with the left button is what the window sets until the user picks another.
    void setPinchChord(Qt::MouseButton button, Qt::KeyboardModifiers modifiers);

signals:
    void touched(gs::input::CursorPhase phase, gs::input::Vec2 position);
    // Two fingers moving apart or together: the pinch that the phone sees as a zoom. The chord above
    // stands in for the second finger on a mouse.
    void pinched(gs::input::CursorPhase phase, gs::input::Vec2 first, gs::input::Vec2 second);
    void scrolled(gs::input::Vec2 position, int horizontal, int vertical);
    void androidKey(int keycode, int metaState, bool down, int repeat);
    void typed(const QString& text);
    void mouseMoved(int dx, int dy);
    void mouseRecenter(int x, int y);
    void mouseParked();
    void mouseButtonsChanged(int buttons);
    void screenToggleWanted();

protected:
    bool event(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void hoverEnterEvent(QHoverEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    struct HeldKey {
        ForwardedKey key;
        int repeat = 0;
    };

    void cancel();
    void releaseKeys();
    void follow(QPointF position);
    [[nodiscard]] bool pressRelative(QMouseEvent* event, bool down);
    // The two fingers of the pinch, around the point the gesture started at. Half the distance
    // between them comes from the height the mouse has travelled since the press.
    [[nodiscard]] std::pair<input::Vec2, input::Vec2> pinchFingers(double slide) const;

    QRectF m_content;
    QPointF m_lastPress;
    bool m_capturing = false;
    bool m_typing = false;
    bool m_touching = false;
    bool m_pinching = false;
    // The button and modifiers that start a pinch; NoButton means the gesture is off.
    Qt::MouseButton m_pinchButton = Qt::LeftButton;
    Qt::KeyboardModifiers m_pinchModifiers = Qt::ControlModifier;
    // Where the pinch started, as a normalised point, and how far the fingers were apart.
    input::Vec2 m_pinchCentre;
    double m_pinchSlide = 0;
    bool m_relative = false;
    settings::ScreenToggle m_doubleTap = settings::ScreenToggle::Frame;
    QElapsedTimer m_lastToggle;
    int m_turn = 0;
    QSizeF m_target;
    std::optional<QPointF> m_pointerOnPhone;
    bool m_pendingRecenter = false;
    QPointF m_rest;
    int m_buttons = 0;
    Qt::MouseButtons m_keysHeld;
    std::map<Qt::MouseButton, std::uint32_t> m_buttonKeys;
    std::map<int, HeldKey> m_heldKeys;
    std::vector<input::Chord> m_claimed;
};

}

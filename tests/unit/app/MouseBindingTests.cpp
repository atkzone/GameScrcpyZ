#include "KeyBinding.h"

#include <doctest/doctest.h>

#include <QKeyCombination>
#include <QString>
#include <QStringList>

#include <array>

using namespace gs::app;

namespace {

Binding mouse(Qt::MouseButton button, Qt::KeyboardModifiers modifiers = Qt::NoModifier, bool hold = false)
{
    return Binding{.kind = BindingKind::Mouse, .button = button, .modifiers = modifiers, .hold = hold};
}

}

TEST_CASE("a mouse binding survives the round trip through its portable text")
{
    constexpr std::array buttons = {Qt::LeftButton, Qt::MiddleButton, Qt::RightButton, Qt::BackButton,
                                    Qt::ForwardButton};
    for (const Qt::MouseButton button : buttons) {
        for (const bool hold : {false, true}) {
            // Spelled out as std::array rather than a braced list: the list mixes plain
            // Qt::KeyboardModifier enumerators with QFlags results, so a deduced element type would
            // not compile under MSVC (C3535). The explicit type converts both forms.
            constexpr std::array<Qt::KeyboardModifiers, 3> modifierSets = {
                Qt::KeyboardModifiers(Qt::NoModifier),
                Qt::KeyboardModifiers(Qt::ControlModifier | Qt::ShiftModifier),
                Qt::KeyboardModifiers(Qt::AltModifier | Qt::MetaModifier)};
            for (const Qt::KeyboardModifiers modifiers : modifierSets) {
                const Binding original = mouse(button, modifiers, hold);
                const QString portable = portableBinding(original);
                CHECK_FALSE(portable.isEmpty());
                CHECK(portable.startsWith(QStringLiteral("Mouse:")));
                const std::optional<Binding> parsed = parseBinding(portable);
                REQUIRE(parsed.has_value());
                CHECK(*parsed == original);
            }
        }
    }
}

TEST_CASE("the portable text is stable, so stored settings keep meaning what they meant")
{
    CHECK(portableBinding(mouse(Qt::BackButton)) == QStringLiteral("Mouse:Back::click"));
    CHECK(portableBinding(mouse(Qt::ForwardButton, Qt::NoModifier, true)) == QStringLiteral("Mouse:Forward::hold"));
    CHECK(portableBinding(mouse(Qt::MiddleButton, Qt::ControlModifier)) == QStringLiteral("Mouse:Middle:Ctrl:click"));
    CHECK(portableBinding(mouse(Qt::RightButton, Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier)) ==
          QStringLiteral("Mouse:Right:Alt+Shift+Win:click"));
}

TEST_CASE("key bindings keep their old portable text and parse as keys")
{
    const std::optional<Binding> parsed = parseBinding(QStringLiteral("Ctrl+Shift+K"));
    REQUIRE(parsed.has_value());
    CHECK(parsed->kind == BindingKind::Key);
    CHECK(parsed->keys == QKeyCombination(Qt::ShiftModifier | Qt::ControlModifier, Qt::Key_K));
    CHECK_FALSE(boundChord(mouse(Qt::NoButton)));
    const std::optional<Binding> plain = parseBinding(QStringLiteral("F5"));
    REQUIRE(plain.has_value());
    CHECK(plain->kind == BindingKind::Key);
    CHECK(boundChord(*plain));
    CHECK(portableBinding(*plain) == QStringLiteral("F5"));
}

TEST_CASE("malformed mouse text is rejected instead of silently becoming nothing")
{
    const std::array malformed = {QStringLiteral("Mouse:"), QStringLiteral("Mouse:Back:Ctrl"),
                                  QStringLiteral("Mouse:Back:Ctrl:click:extra"), QStringLiteral("Mouse:Back::tap"),
                                  QStringLiteral("Mouse:Nope::click"), QStringLiteral("Mouse:Back:Ctrl+Hyper:click"),
                                  QStringLiteral("Ctrl+NotAKey"), QString()};
    for (const QString& text : malformed) {
        CHECK_MESSAGE(!parseBinding(text).has_value(), text.toStdString());
    }
}

TEST_CASE("button names and numbers follow the keycaps printed on the mouse")
{
    CHECK(mouseNumber(Qt::LeftButton) == 1);
    CHECK(mouseNumber(Qt::MiddleButton) == 2);
    CHECK(mouseNumber(Qt::RightButton) == 3);
    CHECK(mouseNumber(Qt::BackButton) == 4);
    CHECK(mouseNumber(Qt::ForwardButton) == 5);
    CHECK(mouseNumber(Qt::NoButton) == 0);
    CHECK(mouseButtonFromToken(QStringLiteral("x1")) == Qt::BackButton);
    CHECK(mouseButtonFromToken(QStringLiteral("x2")) == Qt::ForwardButton);
    CHECK(mouseButtonFromToken(QStringLiteral("thumb")) == Qt::NoButton);
}

TEST_CASE("a bare left click is not bindable, but a bare right click is")
{
    CHECK_FALSE(bindingAllowed(mouse(Qt::LeftButton)));
    CHECK_FALSE(bindingAllowed(mouse(Qt::LeftButton, Qt::NoModifier, true)));
    CHECK_FALSE(bindingAllowed(mouse(Qt::LeftButton, Qt::ShiftModifier)));
    CHECK(bindingAllowed(mouse(Qt::LeftButton, Qt::ControlModifier)));
    CHECK(bindingAllowed(mouse(Qt::LeftButton, Qt::MetaModifier)));

    // The right button only opens the extension menu, and that menu steps aside once the button is
    // bound, so it may stand alone.
    CHECK(bindingAllowed(mouse(Qt::RightButton)));
    CHECK(bindingAllowed(mouse(Qt::RightButton, Qt::NoModifier, true)));
    CHECK(bindingAllowed(mouse(Qt::RightButton, Qt::AltModifier, true)));

    CHECK(bindingAllowed(mouse(Qt::MiddleButton)));
    CHECK(bindingAllowed(mouse(Qt::BackButton)));
    CHECK(bindingAllowed(mouse(Qt::ForwardButton)));
    CHECK(bindingAllowed(mouse(Qt::ForwardButton, Qt::NoModifier, true)));
    CHECK_FALSE(bindingAllowed(Binding{}));
    CHECK_FALSE(bindingAllowed(mouse(Qt::NoButton)));
    CHECK(bindingAllowed(parseBinding(QStringLiteral("Ctrl+Shift+K")).value_or(Binding{})));
}

TEST_CASE("two chords collide only when they would match the same event")
{
    CHECK(sameChord(mouse(Qt::BackButton), mouse(Qt::BackButton)));
    CHECK_FALSE(sameChord(mouse(Qt::BackButton), mouse(Qt::BackButton, Qt::NoModifier, true)));
    CHECK_FALSE(sameChord(mouse(Qt::BackButton), mouse(Qt::ForwardButton)));
    CHECK_FALSE(sameChord(mouse(Qt::BackButton), mouse(Qt::BackButton, Qt::ControlModifier)));
    CHECK_FALSE(sameChord(mouse(Qt::LeftButton), Binding{}));
    CHECK(sameChord(parseBinding(QStringLiteral("Ctrl+K")).value_or(Binding{}),
                    parseBinding(QStringLiteral("Ctrl+K")).value_or(Binding{})));
    CHECK_FALSE(sameChord(parseBinding(QStringLiteral("Ctrl+K")).value_or(Binding{}),
                          parseBinding(QStringLiteral("Ctrl+J")).value_or(Binding{})));
}

TEST_CASE("the hold threshold stays inside a usable range")
{
    CHECK(clampHoldMs(0) == kHoldMinMs);
    CHECK(clampHoldMs(199) == kHoldMinMs);
    CHECK(clampHoldMs(350) == 350);
    CHECK(clampHoldMs(1001) == kHoldMaxMs);
    CHECK(clampHoldMs(-40) == kHoldMinMs);
}

TEST_CASE("a press is a click until the threshold, and nothing once it wanders")
{
    CHECK(classifyMouse(0, 0, kHoldDefaultMs) == MouseGesture::Click);
    CHECK(classifyMouse(349, 0, kHoldDefaultMs) == MouseGesture::Click);
    CHECK(classifyMouse(350, 0, kHoldDefaultMs) == MouseGesture::Hold);
    CHECK(classifyMouse(351, 0, kHoldDefaultMs) == MouseGesture::Hold);
    CHECK(classifyMouse(900, kHoldMoveTolerancePx, kHoldDefaultMs) == MouseGesture::Hold);
    CHECK(classifyMouse(50, kHoldMoveTolerancePx, kHoldDefaultMs) == MouseGesture::Click);
    CHECK(classifyMouse(900, kHoldMoveTolerancePx + 1, kHoldDefaultMs) == MouseGesture::None);
    CHECK(classifyMouse(-1, 0, kHoldDefaultMs) == MouseGesture::None);
    CHECK(classifyMouse(120, 0, 1000) == MouseGesture::Click);
    CHECK(classifyMouse(1000, 0, 1000) == MouseGesture::Hold);
    CHECK(classifyMouse(300, 0, 100) == MouseGesture::Hold);
}

TEST_CASE("the keycaps name the button and say when it is a hold")
{
    CHECK(bindingCaps(mouse(Qt::BackButton)) == QStringList{QStringLiteral("Mouse 4")});
    CHECK(bindingCaps(mouse(Qt::ForwardButton, Qt::NoModifier, true)) ==
          QStringList{QStringLiteral("Mouse 5"), QStringLiteral("Hold")});
    CHECK(bindingCaps(mouse(Qt::MiddleButton, Qt::ControlModifier)) ==
          QStringList{QStringLiteral("Ctrl"), QStringLiteral("Mouse 2")});
    CHECK(bindingCaps(Binding{}).isEmpty());
    CHECK(bindingText(mouse(Qt::BackButton)).startsWith(QStringLiteral("Mouse 4")));
    CHECK(bindingText(mouse(Qt::BackButton, Qt::NoModifier, true)).contains(QStringLiteral("Hold")));
    CHECK(bindingText(parseBinding(QStringLiteral("Ctrl+K")).value_or(Binding{})).contains(QStringLiteral("K")));
}

TEST_CASE("the left button needs a modifier, and the refusal says why")
{
    // The left button is the finger on the picture, so a bare one would swallow every tap.
    CHECK_FALSE(bindingAllowed(mouse(Qt::LeftButton)));
    CHECK_FALSE(bindingAllowed(mouse(Qt::LeftButton, Qt::ShiftModifier)));

    CHECK(bindingAllowed(mouse(Qt::LeftButton, Qt::ControlModifier)));
    CHECK(bindingAllowed(mouse(Qt::LeftButton, Qt::AltModifier)));
    CHECK(bindingAllowed(mouse(Qt::LeftButton, Qt::MetaModifier)));
    CHECK(bindingAllowed(mouse(Qt::LeftButton, Qt::ControlModifier | Qt::ShiftModifier, true)));

    // Every other button is free: nothing else on the picture uses them.
    CHECK(bindingAllowed(mouse(Qt::RightButton)));
    CHECK(bindingAllowed(mouse(Qt::MiddleButton)));
    CHECK(bindingAllowed(mouse(Qt::BackButton)));
    CHECK(bindingAllowed(mouse(Qt::ForwardButton, Qt::NoModifier, true)));

    CHECK(bindingProblem(mouse(Qt::LeftButton)) ==
          QStringLiteral("The left button clicks the picture, so it needs Ctrl, Alt or Win."));
    CHECK(bindingProblem(mouse(Qt::RightButton)).isEmpty());
    CHECK(bindingProblem(mouse(Qt::RightButton, Qt::AltModifier)).isEmpty());
    CHECK(bindingProblem(mouse(Qt::BackButton)).isEmpty());
}

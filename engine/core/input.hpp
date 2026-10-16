#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace fps::core {

enum class InputAction {
    MoveForward,
    MoveBack,
    MoveLeft,
    MoveRight,
    Jump,
    Sprint,
    Fire,
    Reload,
    Reset,
    Pause,
    ReturnToMenu,
    // ADR 0064 weapon switching: cycle and number-row bucket selection (appended; indices stable).
    WeaponNext,
    WeaponPrevious,
    WeaponSlot1,
    WeaponSlot2,
    WeaponSlot3,
    WeaponSlot4,
    WeaponSlot5,
    WeaponSlot6,
    WeaponSlot7,
    WeaponSlot8,
    WeaponSlot9,
    // ADR 0064: drop the equipped weapon at the feet (appended; indices stable).
    Drop,
    // ADR 0067: ask for a respawn from the death screen when the game mode wants a manual respawn.
    Respawn,
    Count
};
enum class InputButton {
    A,
    B,
    C,
    D,
    E,
    F,
    G,
    H,
    I,
    J,
    K,
    L,
    M,
    N,
    O,
    P,
    Q,
    R,
    S,
    T,
    U,
    V,
    W,
    X,
    Y,
    Z,
    Space,
    LeftShift,
    LeftControl,
    MouseLeft,
    MouseRight,
    MouseMiddle,
    // Placeholder for actions with no legacy default binding (ActionMap files bind them).
    Unbound,
    Count
};

inline constexpr auto inputActionCount = static_cast<std::size_t>(InputAction::Count);
inline constexpr auto inputButtonCount = static_cast<std::size_t>(InputButton::Count);
using InputBindings = std::array<InputButton, inputActionCount>;

InputBindings defaultInputBindings();
std::optional<InputAction> parseInputAction(std::string_view name);
std::optional<InputButton> parseInputButton(std::string_view name);

struct ActionState {
    bool held = false;
    bool pressed = false;
    bool released = false;
};

// Main-thread input intent only; no native event types, player state, or simulation ownership.
// beginFrame clears transitions/motion, not held buttons. Focus loss releases every action.
// Multiple actions may deliberately share a binding. Mouse deltas are relative counts, not
// dt-scaled.
class InputState {
  public:
    explicit InputState(InputBindings bindings = defaultInputBindings());
    void beginFrame();
    void setFocused(bool focused);
    void setButton(InputButton button, bool down);
    void addMouseMotion(float x, float y);
    const ActionState &action(InputAction action) const;
    // Directly sets an action's resolved state. Used by the input-manager bridge so
    // data-driven action maps can populate InputState without going through setButton.
    void setAction(InputAction action, const ActionState &state);
    bool focused() const;
    float mouseX() const;
    float mouseY() const;
    int moveX() const;
    int moveY() const;

  private:
    InputBindings bindings;
    std::array<ActionState, inputActionCount> actions{};
    bool hasFocus = false;
    float lookX = 0;
    float lookY = 0;
};

} // namespace fps::core

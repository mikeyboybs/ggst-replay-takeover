#include "takeover/controller_assignment.hpp"

#include <cstddef>

namespace takeover {

std::optional<Player> resolve_assigned_side(
    std::uint8_t main_pad,
    const std::array<std::optional<ControllerBinding>, 2>& bindings) noexcept {
    if (main_pad >= 4) return std::nullopt;
    std::optional<Player> side;
    for (std::size_t index = 0; index < bindings.size(); ++index) {
        const auto& binding = bindings[index];
        if (!binding || (binding->assigned && binding->pad >= 4)) return std::nullopt;
        if (!binding->assigned || binding->pad != main_pad) continue;
        if (side) return std::nullopt;
        side = index == 0 ? Player::P1 : Player::P2;
    }
    return side;
}

}  // namespace takeover

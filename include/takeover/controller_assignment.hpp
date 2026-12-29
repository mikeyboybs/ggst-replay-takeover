#pragma once

#include "takeover/session.hpp"

#include <array>
#include <cstdint>
#include <optional>

namespace takeover {

struct ControllerBinding {
    std::uint8_t pad{};
    bool assigned{};
};

// bindings[0] is the explicit P1 assignment; bindings[1] is explicit P2.
// Both records must be readable and their native flags validated by the caller.
// An unreadable or invalid native record is represented by nullopt. An
// unassigned record's pad has no meaning and is ignored, including sentinel pads.
// Returns a side only when exactly one assigned record names main_pad (0..3).
// Controller number alone never determines a player side.
[[nodiscard]] std::optional<Player> resolve_assigned_side(
    std::uint8_t main_pad,
    const std::array<std::optional<ControllerBinding>, 2>& bindings) noexcept;

}  // namespace takeover

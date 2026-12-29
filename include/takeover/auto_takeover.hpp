#pragma once

#include "takeover/session.hpp"

#include <cstdint>
#include <optional>

namespace takeover {

struct AssignedController {
    std::uintptr_t device_identity{};
    std::uint8_t pad{};
    Player side{Player::None};
    bool operator==(const AssignedController&) const = default;
    [[nodiscard]] bool valid() const noexcept;
};

struct AutoSample {
    bool b_down{};
    bool focused{};
    bool replay_allowed{};
    std::uint64_t replay_revision{};
    std::optional<AssignedController> controller;
    // Native code removes menu Start/Select before mapping; bit 15 is ignored.
    std::optional<std::uint16_t> battle_flags;
};

enum class AutoPhase { Off, Armed, Starting, Active, Stopping };
enum class AutoActionKind { None, Start, Stop };
struct AutoAction {
    AutoActionKind kind{AutoActionKind::None};
    std::optional<AssignedController> controller;
};

// Input policy only, confined to the owner thread. Native integration owns all
// capture/restore/input operations and independently rechecks replay authority.
class AutoTakeover {
public:
    // Sample every frame, including denied/unfocused frames, to synchronize B.
    // The first sample initializes the latch and never treats held B as a press.
    [[nodiscard]] AutoAction sample(const AutoSample& sample) noexcept;
    [[nodiscard]] AutoAction request_stop() noexcept;
    void complete_start(bool succeeded) noexcept;
    void complete_stop() noexcept;
    // Clears automation while preserving the synchronized B key latch.
    void cancel() noexcept;

    [[nodiscard]] AutoPhase phase() const noexcept { return phase_; }
    [[nodiscard]] bool enabled() const noexcept;
    [[nodiscard]] const std::optional<AssignedController>& controller() const noexcept { return assignment_; }
    [[nodiscard]] const std::optional<AssignedController>& assignment() const noexcept { return assignment_; }

private:
    AutoPhase phase_{AutoPhase::Off};
    std::optional<AssignedController> assignment_;
    std::uint64_t revision_{};
    bool neutral_seen_{};
    bool have_b_sample_{};
    bool previous_b_down_{};
};

} // namespace takeover

#pragma once

#include "takeover/session.hpp"

#include <array>
#include <cstdint>
#include <optional>

namespace takeover {

// Collect two fresh observations immediately before each native operation.
// Missing fields mean unknown/unreadable, never a permissive default.
struct ReplayEvidence {
    std::optional<std::uint8_t> mode;
    std::optional<std::uint8_t> network;
    std::uintptr_t world{};
    std::uintptr_t common{};
    std::uintptr_t world_battle{};
    std::optional<SessionContext> context;
    std::uint64_t epoch{};
    // Positive playback proof, independent of the common object's mode byte.
    std::uintptr_t replay_controller{};
    std::array<std::optional<std::uint32_t>, 2> peer_operations;

    bool operator==(const ReplayEvidence&) const = default;
};

// This checks fresh replay-only authorization, not checkpoint ownership. A
// backend must also bind its bookmark to the admitted world/epoch or guard
// revision; matching pointers alone do not identify a replay lifecycle.
[[nodiscard]] bool allows(
    const SessionContext& expected_context,
    const ReplayEvidence& before,
    const ReplayEvidence& after) noexcept;

// Thread-confined wrapper around Session. Every public operation revalidates
// evidence and purges the Session on denial. Callers must not bypass this
// wrapper for commands, input selection, or simulation suppression.
class ReplayGuard {
public:
    explicit ReplayGuard(Session& session) noexcept : session_(session) {}

    [[nodiscard]] bool refresh(const ReplayEvidence& before, const ReplayEvidence& after) noexcept;
    [[nodiscard]] Result command(Command command, const ReplayEvidence& before, const ReplayEvidence& after);

    // Denial must let the original game simulation run, even if replay was
    // previously paused. This is deliberately different from Session's method.
    [[nodiscard]] bool should_tick(const ReplayEvidence& before, const ReplayEvidence& after) noexcept;
    [[nodiscard]] Player selected(const ReplayEvidence& before, const ReplayEvidence& after) noexcept;

    void reset() noexcept;
    [[nodiscard]] const std::optional<ReplayEvidence>& evidence() const noexcept { return admitted_; }

    // Bind deferred native restores to this revision and discard them whenever
    // it changes. Session contains no native pending-restore queue of its own.
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }

private:
    Session& session_;
    std::optional<ReplayEvidence> admitted_;
    std::uint64_t revision_{};
};

} // namespace takeover

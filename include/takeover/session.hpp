#pragma once

#include <cstdint>
#include <optional>

namespace takeover {

// Pointer identities and round number bind a checkpoint to one live replay.
// All calls to Session and Backend must run on the game's battle thread.
struct SessionContext {
    std::uintptr_t battle{};
    std::uintptr_t engine{};
    std::uintptr_t replay{};
    std::uintptr_t rollback{};
    std::uint32_t round{};

    bool operator==(const SessionContext&) const = default;
    [[nodiscard]] bool valid() const noexcept;
};

class Backend {
public:
    virtual ~Backend() = default;
    // Capture must preserve both the simulation and all replay-reader positions.
    // A false result means that the checkpoint must not be used again.
    virtual bool capture(const SessionContext&) = 0;
    virtual bool restore(const SessionContext&) = 0;
};

enum class Player { None, P1, P2 };
enum class Command { Save, P1, P2, Retry, Release, Pause, Step };
enum class Result {
    None,
    ContextChanged,
    Applied,
    NoReplay,
    NoCheckpoint,
    NotPaused,
    CaptureFailed,
    RestoreFailed,
};

class Session {
public:
    explicit Session(Backend& backend) noexcept;

    // An absent, incomplete, or different context clears all transient state.
    void update_context(std::optional<SessionContext> context) noexcept;
    [[nodiscard]] Result command(Command command);

    [[nodiscard]] Player selected() const noexcept { return selected_; }
    [[nodiscard]] bool has_checkpoint() const noexcept { return checkpoint_; }
    [[nodiscard]] bool paused() const noexcept { return paused_; }
    [[nodiscard]] Result last_result() const noexcept { return last_result_; }
    [[nodiscard]] const std::optional<SessionContext>& context() const noexcept { return context_; }

    // Consumes one pending step. Repeated Step presses before a tick coalesce.
    [[nodiscard]] bool should_tick() noexcept;

private:
    void clear() noexcept;
    [[nodiscard]] Result restore(bool release);

    Backend& backend_;
    std::optional<SessionContext> context_;
    Player selected_{Player::None};
    bool checkpoint_{};
    bool paused_{};
    bool step_pending_{};
    Result last_result_{Result::None};
    std::uint64_t context_revision_{};
};

[[nodiscard]] const char* to_string(Result result) noexcept;
[[nodiscard]] const char* to_string(Player player) noexcept;

} // namespace takeover

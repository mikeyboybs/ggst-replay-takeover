#include "takeover/replay_guard.hpp"

namespace takeover {

bool allows(const SessionContext& expected_context,
            const ReplayEvidence& before,
            const ReplayEvidence& after) noexcept {
    constexpr std::uint8_t replay_mode = 0x17;
    const auto reading = [](const std::optional<std::uint32_t>& operation) {
        return operation && (*operation == 2 || *operation == 3);
    };
    return before == after && before.mode && *before.mode == replay_mode &&
           before.network && *before.network == 0 && before.world != 0 &&
           before.common != 0 && before.context && before.context->valid() &&
           expected_context.valid() && *before.context == expected_context &&
           before.world_battle == expected_context.battle &&
           before.replay_controller != 0 && reading(before.peer_operations[0]) &&
           reading(before.peer_operations[1]);
}

void ReplayGuard::reset() noexcept {
    session_.update_context(std::nullopt);
    admitted_.reset();
    ++revision_;
}

bool ReplayGuard::refresh(const ReplayEvidence& before, const ReplayEvidence& after) noexcept {
    if (!before.context || !allows(*before.context, before, after)) {
        reset();
        return false;
    }
    // World/common/epoch changes invalidate state even if allocator reuse left
    // every SessionContext pointer and round value unchanged.
    if (!admitted_ || *admitted_ != before || session_.context() != before.context) {
        reset();
        admitted_ = before;
        session_.update_context(before.context);
    }
    return true;
}

Result ReplayGuard::command(Command command,
                            const ReplayEvidence& before,
                            const ReplayEvidence& after) {
    if (!refresh(before, after)) return Result::NoReplay;
    return session_.command(command);
}

bool ReplayGuard::should_tick(const ReplayEvidence& before, const ReplayEvidence& after) noexcept {
    return !refresh(before, after) || session_.should_tick();
}

Player ReplayGuard::selected(const ReplayEvidence& before, const ReplayEvidence& after) noexcept {
    return refresh(before, after) ? session_.selected() : Player::None;
}

} // namespace takeover

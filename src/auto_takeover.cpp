#include "takeover/auto_takeover.hpp"

namespace takeover {

bool AssignedController::valid() const noexcept {
    return device_identity != 0 && pad < 4 && (side == Player::P1 || side == Player::P2);
}

bool AutoTakeover::enabled() const noexcept {
    return phase_ == AutoPhase::Armed || phase_ == AutoPhase::Starting || phase_ == AutoPhase::Active;
}

void AutoTakeover::cancel() noexcept {
    phase_ = AutoPhase::Off;
    assignment_.reset();
    revision_ = 0;
    neutral_seen_ = false;
}

AutoAction AutoTakeover::request_stop() noexcept {
    if (phase_ == AutoPhase::Armed) cancel();
    else if (phase_ == AutoPhase::Starting || phase_ == AutoPhase::Active) {
        phase_ = AutoPhase::Stopping;
        neutral_seen_ = false;
        return {AutoActionKind::Stop, assignment_};
    }
    return {};
}

void AutoTakeover::complete_start(bool succeeded) noexcept {
    if (phase_ != AutoPhase::Starting) return;
    if (succeeded) phase_ = AutoPhase::Active;
    else cancel();
}

void AutoTakeover::complete_stop() noexcept {
    if (phase_ == AutoPhase::Stopping) cancel();
}

AutoAction AutoTakeover::sample(const AutoSample& observation) noexcept {
    const bool b_pressed = have_b_sample_ && observation.b_down && !previous_b_down_;
    previous_b_down_ = observation.b_down;
    have_b_sample_ = true;

    if (!observation.replay_allowed ||
        (phase_ != AutoPhase::Off && revision_ != observation.replay_revision)) {
        cancel();
        return {};
    }
    if (!observation.focused) {
        if (phase_ == AutoPhase::Starting || phase_ == AutoPhase::Active) return request_stop();
        neutral_seen_ = false;
        return {};
    }
    if (b_pressed) {
        if (phase_ == AutoPhase::Off) {
            phase_ = AutoPhase::Armed;
            revision_ = observation.replay_revision;
            assignment_ = observation.controller && observation.controller->valid()
                              ? observation.controller : std::nullopt;
            neutral_seen_ = false;
            return {};
        }
        return request_stop();
    }

    const auto controller = observation.controller && observation.controller->valid()
                                ? observation.controller : std::nullopt;
    if (phase_ == AutoPhase::Starting || phase_ == AutoPhase::Active) {
        if (controller != assignment_ || !observation.battle_flags) return request_stop();
        return {};
    }
    if (phase_ != AutoPhase::Armed) return {};
    if (controller != assignment_) {
        assignment_ = controller;
        neutral_seen_ = false;
    }
    if (!controller || !observation.battle_flags || observation.b_down) {
        neutral_seen_ = false;
        return {};
    }
    constexpr std::uint16_t battle_mask = 0x7FFF;
    const auto flags = static_cast<std::uint16_t>(*observation.battle_flags & battle_mask);
    if (flags == 0) {
        neutral_seen_ = true;
        return {};
    }
    if (!neutral_seen_) return {};
    phase_ = AutoPhase::Starting;
    neutral_seen_ = false;
    return {AutoActionKind::Start, assignment_};
}

} // namespace takeover

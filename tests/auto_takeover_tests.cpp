#include "takeover/auto_takeover.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <optional>

using namespace takeover;

namespace {
std::size_t checks{};
void check(bool condition, const char* expression, int line) {
    ++checks;
    if (!condition) {
        std::cerr << "line " << line << ": " << expression << '\n';
        std::exit(1);
    }
}
#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr AssignedController p1{0x100, 0, Player::P1};
constexpr AssignedController p2{0x200, 1, Player::P2};

struct Fixture {
    AutoTakeover automatic;
    AutoSample input{false, true, true, 9, p1, std::uint16_t{0}};
    int starts{}, stops{};

    AutoAction observe() {
        const auto action = automatic.sample(input);
        if (action.kind == AutoActionKind::Start) ++starts;
        if (action.kind == AutoActionKind::Stop) ++stops;
        return action;
    }
    void arm() {
        CHECK(observe().kind == AutoActionKind::None);
        input.b_down = true;
        CHECK(observe().kind == AutoActionKind::None);
        CHECK(automatic.phase() == AutoPhase::Armed);
        CHECK(automatic.enabled());
    }
    void start() {
        arm();
        input.b_down = false;
        input.battle_flags = std::uint16_t{0};
        CHECK(observe().kind == AutoActionKind::None);
        input.battle_flags = std::uint16_t{0x10};
        const auto action = observe();
        CHECK(action.kind == AutoActionKind::Start);
        CHECK(action.controller == input.controller);
        CHECK(automatic.phase() == AutoPhase::Starting);
    }
    void activate() {
        start();
        automatic.complete_start(true);
        CHECK(automatic.phase() == AutoPhase::Active);
    }
};

void default_off_and_b_hold_are_inert() {
    Fixture f;
    CHECK(f.automatic.phase() == AutoPhase::Off && !f.automatic.enabled());
    f.input.b_down = true;
    f.input.battle_flags = std::uint16_t{0x7FFF};
    for (int i = 0; i != 5; ++i) CHECK(f.observe().kind == AutoActionKind::None);
    CHECK(f.automatic.phase() == AutoPhase::Off);
    f.input.b_down = false;
    CHECK(f.observe().kind == AutoActionKind::None);
    f.input.b_down = true;
    CHECK(f.observe().kind == AutoActionKind::None);
    CHECK(f.automatic.phase() == AutoPhase::Armed);
    for (int i = 0; i != 5; ++i) CHECK(f.observe().kind == AutoActionKind::None);
    CHECK(f.automatic.phase() == AutoPhase::Armed);
    CHECK(f.starts == 0 && f.stops == 0);
}

void b_bound_to_attack_never_starts_itself() {
    Fixture f;
    f.input.battle_flags = std::uint16_t{0x10};
    f.arm();
    for (int i = 0; i != 3; ++i) CHECK(f.observe().kind == AutoActionKind::None);
    f.input.b_down = false;
    CHECK(f.observe().kind == AutoActionKind::None); // Attack still held.
    CHECK(f.starts == 0);
    f.input.battle_flags = std::uint16_t{0};
    CHECK(f.observe().kind == AutoActionKind::None);
    f.input.b_down = true;
    f.input.battle_flags = std::uint16_t{0x10};
    CHECK(f.observe().kind == AutoActionKind::None); // Disable takes priority.
    CHECK(f.automatic.phase() == AutoPhase::Off);
    CHECK(f.starts == 0 && f.stops == 0);
}

void battle_actions_start_once_on_the_assigned_side() {
    for (const auto side : {Player::P1, Player::P2}) {
        for (unsigned pad = 0; pad != 4; ++pad) {
            for (unsigned bit = 0; bit != 15; ++bit) {
                Fixture f;
                f.input.controller = AssignedController{0x100U + pad, static_cast<std::uint8_t>(pad), side};
                f.arm();
                f.input.b_down = false;
                f.input.battle_flags = static_cast<std::uint16_t>(1U << bit);
                CHECK(f.observe().kind == AutoActionKind::None); // Held before neutral.
                f.input.battle_flags = std::uint16_t{0};
                CHECK(f.observe().kind == AutoActionKind::None);
                f.input.battle_flags = static_cast<std::uint16_t>(1U << bit);
                const auto action = f.observe();
                CHECK(action.kind == AutoActionKind::Start);
                CHECK(action.controller == f.input.controller && action.controller->side == side);
                for (int i = 0; i != 3; ++i) CHECK(f.observe().kind == AutoActionKind::None);
                CHECK(f.starts == 1 && f.stops == 0);
                CHECK(f.automatic.phase() == AutoPhase::Starting);
                f.automatic.complete_start(true);
                CHECK(f.automatic.phase() == AutoPhase::Active);
                CHECK(f.observe().kind == AutoActionKind::None);
            }
        }
    }
    Fixture f;
    f.arm();
    f.input.b_down = false;
    f.input.battle_flags = std::uint16_t{0x8000};
    CHECK(f.observe().kind == AutoActionKind::None);
    CHECK(f.observe().kind == AutoActionKind::None);
    CHECK(f.starts == 0); // High bit and filtered menu-only input are not actions.
    f.input.battle_flags = std::uint16_t{0x8001};
    CHECK(f.observe().kind == AutoActionKind::Start);
}

void missing_or_ambiguous_assignment_cannot_default_to_p1() {
    const std::array<std::optional<AssignedController>, 6> invalid{
        std::nullopt, AssignedController{0, 0, Player::P1},
        AssignedController{0x100, 4, Player::P1}, AssignedController{0x100, 255, Player::P2},
        AssignedController{0x100, 0, Player::None},
        AssignedController{0x100, 0, static_cast<Player>(255)}};
    for (const auto controller : invalid) {
        Fixture f;
        f.input.controller = controller;
        f.arm();
        f.input.b_down = false;
        CHECK(f.observe().kind == AutoActionKind::None);
        f.input.battle_flags = std::uint16_t{0x10};
        CHECK(f.observe().kind == AutoActionKind::None);
        CHECK(f.starts == 0 && !f.automatic.controller());
        f.input.controller = p2;
        CHECK(f.observe().kind == AutoActionKind::None);
        f.input.battle_flags = std::uint16_t{0};
        CHECK(f.observe().kind == AutoActionKind::None);
        f.input.battle_flags = std::uint16_t{0x20};
        const auto action = f.observe();
        CHECK(action.kind == AutoActionKind::Start && action.controller == p2);
    }
}

void changed_armed_assignment_needs_fresh_neutral() {
    const std::array replacements{
        AssignedController{0x101, 0, Player::P1}, AssignedController{0x100, 1, Player::P1},
        AssignedController{0x100, 0, Player::P2}};
    for (const auto controller : replacements) {
        Fixture f;
        f.arm();
        f.input.b_down = false;
        CHECK(f.observe().kind == AutoActionKind::None);
        f.input.controller = controller;
        f.input.battle_flags = std::uint16_t{0x10};
        CHECK(f.observe().kind == AutoActionKind::None);
        CHECK(f.automatic.phase() == AutoPhase::Armed);
        f.input.battle_flags = std::uint16_t{0};
        CHECK(f.observe().kind == AutoActionKind::None);
        f.input.battle_flags = std::uint16_t{0x10};
        const auto action = f.observe();
        CHECK(action.kind == AutoActionKind::Start && action.controller == controller);
    }
}

void changed_active_assignment_stops_original_control_once() {
    const std::array<std::optional<AssignedController>, 5> replacements{
        p2, AssignedController{0x101, 0, Player::P1}, AssignedController{0x100, 1, Player::P1},
        std::nullopt, AssignedController{0x100, 0, Player::None}};
    for (const bool starting : {false, true}) {
        for (const auto controller : replacements) {
            Fixture f;
            if (starting) f.start(); else f.activate();
            f.input.controller = controller;
            const auto action = f.observe();
            CHECK(action.kind == AutoActionKind::Stop && action.controller == p1);
            CHECK(f.automatic.phase() == AutoPhase::Stopping && !f.automatic.enabled());
            CHECK(f.automatic.controller() == p1);
            for (int i = 0; i != 3; ++i) CHECK(f.observe().kind == AutoActionKind::None);
            f.automatic.complete_start(true);
            CHECK(f.automatic.phase() == AutoPhase::Stopping);
            f.automatic.complete_stop();
            CHECK(f.automatic.phase() == AutoPhase::Off && !f.automatic.controller());
            CHECK(f.starts == 1 && f.stops == 1);
        }
    }
}

void b_off_armed_needs_no_restore_but_active_needs_completion() {
    Fixture armed;
    armed.arm();
    armed.input.b_down = false;
    CHECK(armed.observe().kind == AutoActionKind::None);
    armed.input.b_down = true;
    CHECK(armed.observe().kind == AutoActionKind::None);
    CHECK(armed.automatic.phase() == AutoPhase::Off && armed.stops == 0);
    for (const bool starting : {false, true}) {
        Fixture f;
        if (starting) f.start(); else f.activate();
        f.input.b_down = true;
        const auto action = f.observe();
        CHECK(action.kind == AutoActionKind::Stop && action.controller == p1);
        CHECK(f.automatic.phase() == AutoPhase::Stopping);
        CHECK(f.observe().kind == AutoActionKind::None);
        f.automatic.complete_start(true);
        CHECK(f.automatic.phase() == AutoPhase::Stopping);
        f.automatic.complete_stop();
        CHECK(f.automatic.phase() == AutoPhase::Off);
        CHECK(f.observe().kind == AutoActionKind::None); // Held B cannot rearm.
        CHECK(f.automatic.phase() == AutoPhase::Off);
        f.input.b_down = false;
        CHECK(f.observe().kind == AutoActionKind::None);
        f.input.b_down = true;
        CHECK(f.observe().kind == AutoActionKind::None);
        CHECK(f.automatic.phase() == AutoPhase::Armed);
    }
}

void explicit_stop_matches_b_off_for_each_phase() {
    for (const auto phase : {AutoPhase::Off, AutoPhase::Armed, AutoPhase::Starting,
                             AutoPhase::Active, AutoPhase::Stopping}) {
        Fixture f;
        if (phase == AutoPhase::Armed) f.arm();
        if (phase == AutoPhase::Starting) f.start();
        if (phase == AutoPhase::Active || phase == AutoPhase::Stopping) f.activate();
        if (phase == AutoPhase::Stopping) CHECK(f.automatic.request_stop().kind == AutoActionKind::Stop);
        const auto action = f.automatic.request_stop();
        const bool must_restore = phase == AutoPhase::Starting || phase == AutoPhase::Active;
        CHECK(action.kind == (must_restore ? AutoActionKind::Stop : AutoActionKind::None));
        if (must_restore) CHECK(action.controller == p1);
        CHECK(f.automatic.phase() == (must_restore || phase == AutoPhase::Stopping ? AutoPhase::Stopping : AutoPhase::Off));
        CHECK(f.automatic.request_stop().kind == AutoActionKind::None);
    }
}

void capture_failure_and_late_completion_cannot_reenable() {
    Fixture f;
    f.start();
    f.automatic.complete_start(false);
    CHECK(f.automatic.phase() == AutoPhase::Off && !f.automatic.enabled());
    CHECK(f.observe().kind == AutoActionKind::None); // A held battle action is not enable.
    f.automatic.complete_start(true);
    CHECK(f.automatic.phase() == AutoPhase::Off);
    f.input.b_down = true;
    CHECK(f.observe().kind == AutoActionKind::None);
    CHECK(f.automatic.phase() == AutoPhase::Armed);
    f.automatic.cancel();
    for (int i = 0; i != 3; ++i) CHECK(f.observe().kind == AutoActionKind::None);
    CHECK(f.automatic.phase() == AutoPhase::Off);
}

void guard_revocation_cancels_without_restoring_stale_checkpoint() {
    for (const bool revision_change : {false, true}) {
        for (const auto phase : {AutoPhase::Armed, AutoPhase::Starting, AutoPhase::Active, AutoPhase::Stopping}) {
            Fixture f;
            if (phase == AutoPhase::Armed) f.arm();
            else if (phase == AutoPhase::Starting) f.start();
            else {
                f.activate();
                if (phase == AutoPhase::Stopping) {
                    f.input.b_down = true;
                    CHECK(f.observe().kind == AutoActionKind::Stop);
                }
            }
            f.input.b_down = true;
            const int previous_stops = f.stops;
            if (revision_change) ++f.input.replay_revision; else f.input.replay_allowed = false;
            CHECK(f.observe().kind == AutoActionKind::None);
            CHECK(f.automatic.phase() == AutoPhase::Off && !f.automatic.controller());
            CHECK(f.stops == previous_stops);
            f.automatic.complete_start(true);
            f.automatic.complete_stop();
            f.input.replay_allowed = true;
            CHECK(f.observe().kind == AutoActionKind::None);
            CHECK(f.automatic.phase() == AutoPhase::Off); // B held across mode change.
        }
    }
}

void focus_and_guard_boundaries_do_not_manufacture_b_presses() {
    for (const bool focus_loss : {false, true}) {
        Fixture f;
        CHECK(f.observe().kind == AutoActionKind::None);
        f.input.b_down = true;
        if (focus_loss) f.input.focused = false; else f.input.replay_allowed = false;
        CHECK(f.observe().kind == AutoActionKind::None);
        f.input.focused = true;
        f.input.replay_allowed = true;
        CHECK(f.observe().kind == AutoActionKind::None);
        CHECK(f.automatic.phase() == AutoPhase::Off);
        f.input.b_down = false;
        CHECK(f.observe().kind == AutoActionKind::None);
        f.input.b_down = true;
        CHECK(f.observe().kind == AutoActionKind::None);
        CHECK(f.automatic.phase() == AutoPhase::Armed);
    }
    Fixture armed;
    armed.arm();
    armed.input.b_down = false;
    CHECK(armed.observe().kind == AutoActionKind::None);
    armed.input.focused = false;
    CHECK(armed.observe().kind == AutoActionKind::None);
    armed.input.focused = true;
    armed.input.battle_flags = std::uint16_t{0x10};
    CHECK(armed.observe().kind == AutoActionKind::None);
    armed.input.battle_flags = std::uint16_t{0};
    CHECK(armed.observe().kind == AutoActionKind::None);
    armed.input.battle_flags = std::uint16_t{0x10};
    CHECK(armed.observe().kind == AutoActionKind::Start);
    for (const bool starting : {false, true}) {
        Fixture f;
        if (starting) f.start(); else f.activate();
        f.input.focused = false;
        const auto action = f.observe();
        CHECK(action.kind == AutoActionKind::Stop && action.controller == p1);
    }
}

void missing_flags_require_neutral_or_stop_active_control() {
    Fixture armed;
    armed.arm();
    armed.input.b_down = false;
    CHECK(armed.observe().kind == AutoActionKind::None);
    armed.input.battle_flags.reset();
    CHECK(armed.observe().kind == AutoActionKind::None);
    armed.input.battle_flags = std::uint16_t{0x10};
    CHECK(armed.observe().kind == AutoActionKind::None);
    armed.input.battle_flags = std::uint16_t{0};
    CHECK(armed.observe().kind == AutoActionKind::None);
    armed.input.battle_flags = std::uint16_t{0x10};
    CHECK(armed.observe().kind == AutoActionKind::Start);
    for (const bool starting : {false, true}) {
        Fixture f;
        if (starting) f.start(); else f.activate();
        f.input.battle_flags.reset();
        CHECK(f.observe().kind == AutoActionKind::Stop);
        CHECK(f.automatic.phase() == AutoPhase::Stopping);
    }
}

void unrelated_completions_are_inert() {
    Fixture f;
    f.automatic.complete_start(true);
    f.automatic.complete_stop();
    CHECK(f.automatic.phase() == AutoPhase::Off);
    f.arm();
    f.automatic.complete_start(true);
    f.automatic.complete_stop();
    CHECK(f.automatic.phase() == AutoPhase::Armed && f.starts == 0 && f.stops == 0);
}
} // namespace

int main() {
    default_off_and_b_hold_are_inert();
    b_bound_to_attack_never_starts_itself();
    battle_actions_start_once_on_the_assigned_side();
    missing_or_ambiguous_assignment_cannot_default_to_p1();
    changed_armed_assignment_needs_fresh_neutral();
    changed_active_assignment_stops_original_control_once();
    b_off_armed_needs_no_restore_but_active_needs_completion();
    explicit_stop_matches_b_off_for_each_phase();
    capture_failure_and_late_completion_cannot_reenable();
    guard_revocation_cancels_without_restoring_stale_checkpoint();
    focus_and_guard_boundaries_do_not_manufacture_b_presses();
    missing_flags_require_neutral_or_stop_active_control();
    unrelated_completions_are_inert();
    std::cout << "automatic takeover tests passed (" << checks << " checks)\n";
}

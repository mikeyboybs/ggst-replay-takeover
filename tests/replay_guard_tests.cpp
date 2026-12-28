#include "takeover/replay_guard.hpp"

#include <array>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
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

constexpr SessionContext replay_context{0x100, 0x200, 0x300, 0x400, 2};
constexpr std::array all_commands{
    Command::Save, Command::P1, Command::P2, Command::Retry,
    Command::Release, Command::Pause, Command::Step};

ReplayEvidence replay() {
    return ReplayEvidence{std::uint8_t{0x17}, std::uint8_t{0},
                          0x500, 0x600, replay_context.battle, replay_context, 7,
                          0x700, {std::uint32_t{2}, std::uint32_t{2}}};
}

struct BackendSpy final : Backend {
    int captures{};
    int restores{};
    std::function<void()> during_capture;
    std::function<void()> during_restore;
    bool capture(const SessionContext& context) override {
        CHECK(context.valid());
        ++captures;
        if (during_capture) during_capture();
        return true;
    }
    bool restore(const SessionContext& context) override {
        CHECK(context.valid());
        ++restores;
        if (during_restore) during_restore();
        return true;
    }
};

struct Fixture {
    BackendSpy backend;
    Session session{backend};
    ReplayGuard guard{session};

    void arm(const ReplayEvidence& evidence = replay()) {
        CHECK(guard.refresh(evidence, evidence));
        CHECK(guard.command(Command::Save, evidence, evidence) == Result::Applied);
        CHECK(guard.command(Command::P1, evidence, evidence) == Result::Applied);
        CHECK(guard.command(Command::Pause, evidence, evidence) == Result::Applied);
        CHECK(guard.command(Command::Step, evidence, evidence) == Result::Applied);
        CHECK(session.has_checkpoint() && session.paused());
        CHECK(guard.selected(evidence, evidence) == Player::P1);
    }

    void cleared() {
        CHECK(!session.context());
        CHECK(!session.has_checkpoint());
        CHECK(!session.paused());
        CHECK(session.selected() == Player::None);
        CHECK(!guard.evidence());
    }
};

void every_mode_and_network_value_is_closed_by_default() {
    const std::array<std::optional<std::uint8_t>, 5> networks{
        std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}, std::uint8_t{255}, std::nullopt};
    for (unsigned mode = 0; mode != 256; ++mode) {
        for (const auto network : networks) {
            auto observed = replay();
            observed.mode = static_cast<std::uint8_t>(mode);
            observed.network = network;
            const bool allowed = mode == 0x17 && network && *network == 0;
            CHECK(allows(replay_context, observed, observed) == allowed);
            for (const auto command : all_commands) {
                Fixture fixture;
                fixture.arm();
                const auto revision = fixture.guard.revision();
                const auto result = fixture.guard.command(command, observed, observed);
                if (allowed) {
                    CHECK(result == Result::Applied);
                    CHECK(fixture.guard.revision() == revision);
                    CHECK(fixture.session.context() == replay_context);
                    continue;
                }
                CHECK(result == Result::NoReplay);
                fixture.cleared();
                CHECK(fixture.guard.revision() != revision);
                CHECK(fixture.backend.captures == 1 && fixture.backend.restores == 0);
                CHECK(fixture.guard.selected(observed, observed) == Player::None);
                CHECK(fixture.guard.should_tick(observed, observed));
                CHECK(fixture.backend.captures == 1 && fixture.backend.restores == 0);
                const auto valid = replay();
                CHECK(fixture.guard.refresh(valid, valid));
                CHECK(!fixture.session.has_checkpoint());
                CHECK(!fixture.session.paused());
                CHECK(fixture.guard.should_tick(valid, valid));
                CHECK(fixture.guard.command(Command::Pause, valid, valid) == Result::Applied);
                CHECK(!fixture.guard.should_tick(valid, valid)); // No stale queued step.
            }
        }
    }
}

void missing_or_invalid_evidence_never_reaches_a_backend() {
    for (int field = 0; field != 13; ++field) {
        auto invalid = replay();
        switch (field) {
        case 0: invalid.mode.reset(); break;
        case 1: invalid.network.reset(); break;
        case 2: invalid.world = 0; break;
        case 3: invalid.common = 0; break;
        case 4: invalid.world_battle = 0; break;
        case 5: invalid.world_battle = replay_context.battle + 1; break;
        case 6: invalid.context.reset(); break;
        case 7: invalid.context->battle = 0; break;
        case 8: invalid.context->engine = 0; break;
        case 9: invalid.context->rollback = 0; break;
        case 10: invalid.replay_controller = 0; break;
        case 11: invalid.peer_operations[0].reset(); break;
        case 12: invalid.peer_operations[1].reset(); break;
        }
        CHECK(!allows(replay_context, invalid, invalid));
        for (const auto command : all_commands) {
            Fixture fixture;
            fixture.arm();
            CHECK(fixture.guard.command(command, invalid, invalid) == Result::NoReplay);
            fixture.cleared();
            CHECK(fixture.backend.captures == 1 && fixture.backend.restores == 0);
        }
    }
    auto invalid = replay();
    invalid.context->replay = 0;
    CHECK(!allows(replay_context, invalid, invalid));
}

void observations_must_match_every_field() {
    for (int field = 0; field != 15; ++field) {
        const auto before = replay();
        auto after = before;
        switch (field) {
        case 0: after.mode = std::uint8_t{6}; break; // Local versus is not replay.
        case 1: after.network = std::uint8_t{1}; break;
        case 2: ++after.world; break;
        case 3: ++after.common; break;
        case 4: ++after.world_battle; break;
        case 5: ++after.context->battle; after.world_battle = after.context->battle; break;
        case 6: ++after.context->engine; break;
        case 7: ++after.context->replay; break;
        case 8: ++after.context->rollback; break;
        case 9: ++after.context->round; break;
        case 10: ++after.epoch; break;
        case 11: after.context.reset(); break;
        case 12: ++after.replay_controller; break;
        case 13: after.peer_operations[0] = 3; break;
        case 14: after.peer_operations[1] = 3; break;
        }
        CHECK(!allows(replay_context, before, after));
        CHECK(!allows(replay_context, after, before));
        for (const auto command : all_commands) {
            Fixture fixture;
            fixture.arm();
            CHECK(fixture.guard.command(command, before, after) == Result::NoReplay);
            fixture.cleared();
            CHECK(fixture.backend.captures == 1 && fixture.backend.restores == 0);
        }
    }
}

void stable_new_identity_invalidates_old_state_and_pending_revision() {
    for (int field = 0; field != 11; ++field) {
        Fixture fixture;
        fixture.arm();
        const auto deferred_restore_revision = fixture.guard.revision();
        auto next = replay();
        switch (field) {
        case 0: ++next.world; break;
        case 1: ++next.common; break;
        case 2: ++next.epoch; break;
        case 3: ++next.context->battle; next.world_battle = next.context->battle; break;
        case 4: ++next.context->engine; break;
        case 5: ++next.context->replay; break;
        case 6: ++next.context->rollback; break;
        case 7: ++next.context->round; break;
        case 8: ++next.replay_controller; break;
        case 9: next.peer_operations[0] = 3; break;
        case 10: next.peer_operations[1] = 3; break;
        }
        CHECK(fixture.guard.refresh(next, next));
        CHECK(fixture.guard.revision() != deferred_restore_revision);
        CHECK(fixture.guard.evidence() == next);
        CHECK(fixture.session.context() == next.context);
        CHECK(!fixture.session.has_checkpoint());
        CHECK(!fixture.session.paused());
        CHECK(fixture.guard.selected(next, next) == Player::None);
        CHECK(fixture.guard.should_tick(next, next));
        CHECK(fixture.guard.command(Command::Retry, next, next) == Result::NoCheckpoint);
        CHECK(fixture.backend.restores == 0);
        CHECK(fixture.guard.command(Command::Pause, next, next) == Result::Applied);
        CHECK(!fixture.guard.should_tick(next, next));
    }
}

void selection_and_tick_queries_also_purge_stale_state() {
    for (bool query_selection : {false, true}) {
        Fixture fixture;
        fixture.arm();
        auto live_match = replay();
        live_match.mode = std::uint8_t{6};
        live_match.network = std::uint8_t{0};
        if (query_selection) CHECK(fixture.guard.selected(live_match, live_match) == Player::None);
        else CHECK(fixture.guard.should_tick(live_match, live_match));
        fixture.cleared();
        CHECK(fixture.backend.captures == 1 && fixture.backend.restores == 0);
    }
}

void direct_backend_predicate_rejects_wrong_expected_context() {
    const auto evidence = replay();
    CHECK(allows(replay_context, evidence, evidence));
    for (int field = 0; field != 6; ++field) {
        auto expected = replay_context;
        switch (field) {
        case 0: ++expected.battle; break;
        case 1: ++expected.engine; break;
        case 2: ++expected.replay; break;
        case 3: ++expected.rollback; break;
        case 4: ++expected.round; break;
        case 5: expected.engine = 0; break;
        }
        CHECK(!allows(expected, evidence, evidence));
    }
}

void unchanged_evidence_keeps_the_checkpoint_and_step_once() {
    Fixture fixture;
    fixture.arm();
    const auto evidence = replay();
    const auto revision = fixture.guard.revision();
    CHECK(fixture.guard.refresh(evidence, evidence));
    CHECK(fixture.guard.selected(evidence, evidence) == Player::P1);
    CHECK(fixture.guard.should_tick(evidence, evidence));
    CHECK(!fixture.guard.should_tick(evidence, evidence));
    CHECK(fixture.guard.revision() == revision);
    CHECK(fixture.session.has_checkpoint());
    CHECK(fixture.guard.command(Command::Retry, evidence, evidence) == Result::Applied);
    CHECK(fixture.backend.restores == 1);
    CHECK(fixture.session.paused());
    CHECK(fixture.guard.command(Command::Release, evidence, evidence) == Result::Applied);
    CHECK(fixture.guard.selected(evidence, evidence) == Player::None);
    CHECK(fixture.backend.restores == 2);
    fixture.guard.reset();
    fixture.cleared();
    CHECK(fixture.guard.revision() != revision);
}

void bypassed_session_context_is_never_trusted() {
    Fixture fixture;
    fixture.arm();
    const auto before_revision = fixture.guard.revision();
    auto other = replay_context;
    ++other.engine;
    fixture.session.update_context(other);
    CHECK(fixture.session.command(Command::Save) == Result::Applied);
    CHECK(fixture.session.command(Command::Pause) == Result::Applied);
    const auto evidence = replay();
    CHECK(fixture.guard.refresh(evidence, evidence));
    CHECK(fixture.guard.revision() != before_revision);
    CHECK(!fixture.session.has_checkpoint());
    CHECK(!fixture.session.paused());
    CHECK(fixture.session.context() == replay_context);
}

void playback_operations_require_positive_read_evidence() {
    const std::array<std::optional<std::uint32_t>, 9> operations{
        0, 1, 2, 3, 4, 5, 255, std::numeric_limits<std::uint32_t>::max(), std::nullopt};
    const auto reading = [](const std::optional<std::uint32_t>& operation) {
        return operation && (*operation == 2 || *operation == 3);
    };
    for (const auto first : operations) {
        for (const auto second : operations) {
            auto observed = replay();
            observed.peer_operations = {first, second};
            const bool allowed = reading(first) && reading(second);
            CHECK(allows(replay_context, observed, observed) == allowed);
            if (allowed) {
                Fixture fixture;
                CHECK(fixture.guard.command(Command::Save, observed, observed) == Result::Applied);
                CHECK(fixture.guard.command(Command::P2, observed, observed) == Result::Applied);
                CHECK(fixture.guard.selected(observed, observed) == Player::P2);
                CHECK(fixture.backend.captures == 1);
                continue;
            }
            for (const auto command : all_commands) {
                Fixture fixture;
                fixture.arm();
                CHECK(fixture.guard.command(command, observed, observed) == Result::NoReplay);
                fixture.cleared();
                CHECK(fixture.guard.should_tick(observed, observed));
                CHECK(fixture.guard.selected(observed, observed) == Player::None);
                CHECK(fixture.backend.captures == 1 && fixture.backend.restores == 0);
            }
        }
    }
}

void backend_cannot_rearm_after_a_reentrant_revocation() {
    for (const auto command : {Command::Save, Command::Retry, Command::Release}) {
        for (int revoke = 0; revoke != 3; ++revoke) {
            Fixture fixture;
            fixture.arm();
            const auto before_revision = fixture.guard.revision();
            const auto revoke_authority = [&fixture, revoke] {
                if (revoke == 0) fixture.guard.reset();
                else {
                    auto next = replay();
                    if (revoke == 1) next.mode = std::uint8_t{6};
                    else ++next.world;
                    const bool allowed = fixture.guard.refresh(next, next);
                    CHECK(allowed == (revoke == 2));
                }
            };
            if (command == Command::Save) fixture.backend.during_capture = revoke_authority;
            else fixture.backend.during_restore = revoke_authority;
            const auto evidence = replay();
            CHECK(fixture.guard.command(command, evidence, evidence) == Result::NoReplay);
            CHECK(fixture.guard.revision() != before_revision);
            CHECK(!fixture.session.has_checkpoint());
            CHECK(!fixture.session.paused());
            CHECK(fixture.session.selected() == Player::None);
            if (revoke != 2) fixture.cleared();
            fixture.backend.during_capture = {};
            fixture.backend.during_restore = {};
            CHECK(fixture.guard.refresh(evidence, evidence));
            CHECK(!fixture.session.has_checkpoint());
            CHECK(fixture.guard.command(Command::Pause, evidence, evidence) == Result::Applied);
            CHECK(!fixture.guard.should_tick(evidence, evidence));
        }
    }
}
} // namespace

int main() {
    every_mode_and_network_value_is_closed_by_default();
    missing_or_invalid_evidence_never_reaches_a_backend();
    observations_must_match_every_field();
    stable_new_identity_invalidates_old_state_and_pending_revision();
    selection_and_tick_queries_also_purge_stale_state();
    direct_backend_predicate_rejects_wrong_expected_context();
    unchanged_evidence_keeps_the_checkpoint_and_step_once();
    bypassed_session_context_is_never_trusted();
    playback_operations_require_positive_read_evidence();
    backend_cannot_rearm_after_a_reentrant_revocation();
    std::cout << "replay guard tests passed (" << checks << " checks)\n";
}

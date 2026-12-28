#include "takeover/session.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

using namespace takeover;

namespace {
int checks = 0;

void check(bool condition, const char* expression, int line) {
    ++checks;
    if (!condition) {
        std::cerr << "line " << line << ": " << expression << '\n';
        std::exit(1);
    }
}
#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr SessionContext replay_a{0x100, 0x200, 0x300, 0x400, 1};

struct FakeBackend final : Backend {
    int capture_calls{};
    int restore_calls{};
    bool capture_ok{true};
    bool restore_ok{true};
    bool throw_capture{};
    bool throw_restore{};
    SessionContext last_context{};
    int simulation_frame{};
    std::array<int, 6> readers{};
    int saved_frame{};
    std::array<int, 6> saved_readers{};

    bool capture(const SessionContext& context) override {
        ++capture_calls;
        last_context = context;
        if (throw_capture) throw std::runtime_error("capture unavailable");
        if (!capture_ok) return false;
        saved_frame = simulation_frame;
        saved_readers = readers;
        return true;
    }

    bool restore(const SessionContext& context) override {
        ++restore_calls;
        last_context = context;
        if (throw_restore) throw std::runtime_error("restore unavailable");
        if (!restore_ok) return false;
        simulation_frame = saved_frame;
        readers = saved_readers;
        return true;
    }
};

void commands_require_replay_and_checkpoint() {
    FakeBackend backend;
    Session session(backend);
    for (Command command : {Command::Save, Command::P1, Command::P2,
                            Command::Retry, Command::Release, Command::Pause, Command::Step}) {
        CHECK(session.command(command) == Result::NoReplay);
    }
    CHECK(!session.should_tick());
    CHECK(backend.capture_calls == 0 && backend.restore_calls == 0);
    session.update_context(replay_a);
    CHECK(session.should_tick());
    for (Command command : {Command::P1, Command::P2, Command::Retry, Command::Release}) {
        CHECK(session.command(command) == Result::NoCheckpoint);
    }
    CHECK(session.selected() == Player::None);
    CHECK(backend.capture_calls == 0 && backend.restore_calls == 0);
}

void repeat_and_return_restore_the_entire_checkpoint() {
    FakeBackend backend;
    Session session(backend);
    session.update_context(replay_a);
    backend.simulation_frame = 120;
    backend.readers = {11, 12, 13, 14, 15, 16};
    CHECK(session.command(Command::Save) == Result::Applied);
    CHECK(session.has_checkpoint());
    CHECK(backend.last_context == replay_a);
    CHECK(session.command(Command::P1) == Result::Applied);
    CHECK(session.selected() == Player::P1);
    backend.simulation_frame = 500;
    backend.readers = {41, 42, 43, 44, 45, 46};
    CHECK(session.command(Command::Retry) == Result::Applied);
    CHECK(session.selected() == Player::P1);
    CHECK(backend.simulation_frame == 120);
    CHECK((backend.readers == std::array<int, 6>{11, 12, 13, 14, 15, 16}));
    CHECK(session.command(Command::P2) == Result::Applied);
    CHECK(session.selected() == Player::P2);
    backend.simulation_frame = 300;
    CHECK(session.command(Command::Release) == Result::Applied);
    CHECK(backend.simulation_frame == 120);
    CHECK(session.selected() == Player::None);
    CHECK(session.has_checkpoint());
    CHECK(backend.capture_calls == 1 && backend.restore_calls == 2);
    CHECK(session.command(Command::P1) == Result::Applied);
    CHECK(session.command(Command::Retry) == Result::Applied);
    CHECK(session.selected() == Player::P1);
}

void identity_changes_invalidate_every_transient_state() {
    for (int field = 0; field != 6; ++field) {
        FakeBackend backend;
        Session session(backend);
        session.update_context(replay_a);
        CHECK(session.command(Command::Save) == Result::Applied);
        CHECK(session.command(Command::P2) == Result::Applied);
        CHECK(session.command(Command::Pause) == Result::Applied);
        CHECK(session.command(Command::Step) == Result::Applied);
        auto changed = replay_a;
        switch (field) {
        case 0: ++changed.battle; break;
        case 1: ++changed.engine; break;
        case 2: ++changed.replay; break;
        case 3: ++changed.rollback; break;
        case 4: ++changed.round; break;
        case 5: changed.engine = 0; break;
        }
        session.update_context(changed);
        CHECK(!session.has_checkpoint());
        CHECK(session.selected() == Player::None);
        CHECK(!session.paused());
        CHECK(session.last_result() == Result::ContextChanged);
        CHECK(session.command(Command::Retry) ==
              (field == 5 ? Result::NoReplay : Result::NoCheckpoint));
        CHECK(backend.restore_calls == 0);
    }
}

void unchanged_identity_preserves_a_checkpoint() {
    FakeBackend backend;
    Session session(backend);
    session.update_context(replay_a);
    CHECK(session.command(Command::Save) == Result::Applied);
    CHECK(session.command(Command::P1) == Result::Applied);
    session.update_context(replay_a);
    CHECK(session.has_checkpoint());
    CHECK(session.selected() == Player::P1);
    session.update_context(std::nullopt);
    CHECK(!session.has_checkpoint());
    CHECK(!session.context());
    CHECK(session.selected() == Player::None);
}

void failed_capture_cannot_reuse_a_previous_checkpoint() {
    for (bool throws : {false, true}) {
        FakeBackend backend;
        Session session(backend);
        session.update_context(replay_a);
        CHECK(session.command(Command::Save) == Result::Applied);
        CHECK(session.command(Command::P1) == Result::Applied);
        backend.capture_ok = false;
        backend.throw_capture = throws;
        CHECK(session.command(Command::Save) == Result::CaptureFailed);
        CHECK(!session.has_checkpoint());
        CHECK(session.selected() == Player::None);
        CHECK(session.command(Command::Retry) == Result::NoCheckpoint);
        CHECK(backend.restore_calls == 0);
    }
}

void failed_restore_disarms_and_unpauses() {
    for (bool throws : {false, true}) {
        for (Command command : {Command::Retry, Command::Release}) {
            FakeBackend backend;
            Session session(backend);
            session.update_context(replay_a);
            CHECK(session.command(Command::Save) == Result::Applied);
            CHECK(session.command(Command::P2) == Result::Applied);
            CHECK(session.command(Command::Pause) == Result::Applied);
            CHECK(session.command(Command::Step) == Result::Applied);
            backend.restore_ok = false;
            backend.throw_restore = throws;
            CHECK(session.command(command) == Result::RestoreFailed);
            CHECK(!session.has_checkpoint());
            CHECK(session.selected() == Player::None);
            CHECK(!session.paused());
            CHECK(session.command(Command::P1) == Result::NoCheckpoint);
            CHECK(session.command(Command::Retry) == Result::NoCheckpoint);
            CHECK(backend.restore_calls == 1);
        }
    }
}

void pause_and_step_have_bounded_tick_consumption() {
    FakeBackend backend;
    Session session(backend);
    session.update_context(replay_a);
    CHECK(session.command(Command::Step) == Result::NotPaused);
    CHECK(session.should_tick());
    CHECK(session.command(Command::Pause) == Result::Applied);
    CHECK(!session.should_tick());
    CHECK(session.command(Command::Step) == Result::Applied);
    CHECK(session.command(Command::Step) == Result::Applied);
    CHECK(session.should_tick());
    CHECK(!session.should_tick());
    CHECK(session.paused());
    CHECK(session.command(Command::Step) == Result::Applied);
    CHECK(session.command(Command::Pause) == Result::Applied);
    CHECK(session.should_tick());
    CHECK(session.command(Command::Pause) == Result::Applied);
    CHECK(!session.should_tick());
    CHECK(backend.capture_calls == 0 && backend.restore_calls == 0);
}
} // namespace

int main() {
    commands_require_replay_and_checkpoint();
    repeat_and_return_restore_the_entire_checkpoint();
    identity_changes_invalidate_every_transient_state();
    unchanged_identity_preserves_a_checkpoint();
    failed_capture_cannot_reuse_a_previous_checkpoint();
    failed_restore_disarms_and_unpauses();
    pause_and_step_have_bounded_tick_consumption();
    std::cout << "session tests passed (" << checks << " checks)\n";
}

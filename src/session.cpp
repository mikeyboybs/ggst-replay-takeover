#include "takeover/session.hpp"

namespace takeover {

bool SessionContext::valid() const noexcept {
    return battle != 0 && engine != 0 && replay != 0 && rollback != 0;
}

Session::Session(Backend& backend) noexcept : backend_(backend) {}

void Session::clear() noexcept {
    selected_ = Player::None;
    checkpoint_ = false;
    paused_ = false;
    step_pending_ = false;
}

void Session::update_context(std::optional<SessionContext> context) noexcept {
    if (context && !context->valid()) context.reset();
    if (context_ == context) return;
    ++context_revision_;
    clear();
    context_ = context;
    last_result_ = Result::ContextChanged;
}

Result Session::restore(bool release) {
    if (!checkpoint_) return Result::NoCheckpoint;
    const auto expected = *context_;
    const auto revision = context_revision_;
    bool restored = false;
    try {
        restored = backend_.restore(expected);
    } catch (...) {
        // Backend exceptions cannot leave input override armed.
    }
    if (context_revision_ != revision || context_ != expected) {
        clear();
        return Result::NoReplay;
    }
    step_pending_ = false;
    if (!restored) {
        clear();
        return Result::RestoreFailed;
    }
    if (release) selected_ = Player::None;
    return Result::Applied;
}

Result Session::command(Command command) {
    if (!context_) return last_result_ = Result::NoReplay;

    Result result = Result::Applied;
    switch (command) {
    case Command::Save: {
        // Never keep an old checkpoint after a failed attempt to replace it.
        selected_ = Player::None;
        checkpoint_ = false;
        step_pending_ = false;
        const auto expected = *context_;
        const auto revision = context_revision_;
        bool captured = false;
        try {
            captured = backend_.capture(expected);
        } catch (...) {
        }
        if (context_revision_ != revision || context_ != expected) {
            clear();
            return last_result_ = Result::NoReplay;
        }
        checkpoint_ = captured;
        result = checkpoint_ ? Result::Applied : Result::CaptureFailed;
        break;
    }
    case Command::P1:
    case Command::P2:
        if (!checkpoint_) result = Result::NoCheckpoint;
        else selected_ = command == Command::P1 ? Player::P1 : Player::P2;
        break;
    case Command::Retry:
        result = restore(false);
        break;
    case Command::Release:
        // Return to the saved replay, rather than attaching a stale reader to
        // a simulation that has already diverged under player control.
        result = restore(true);
        break;
    case Command::Pause:
        paused_ = !paused_;
        step_pending_ = false;
        break;
    case Command::Step:
        if (!paused_) result = Result::NotPaused;
        else step_pending_ = true;
        break;
    }
    return last_result_ = result;
}

bool Session::should_tick() noexcept {
    if (!context_) return false;
    if (!paused_) return true;
    if (!step_pending_) return false;
    step_pending_ = false;
    return true;
}

const char* to_string(Result result) noexcept {
    switch (result) {
    case Result::None: return "ready";
    case Result::ContextChanged: return "replay context changed; checkpoint cleared";
    case Result::Applied: return "applied";
    case Result::NoReplay: return "open a replay first";
    case Result::NoCheckpoint: return "save a checkpoint first";
    case Result::NotPaused: return "pause before stepping";
    case Result::CaptureFailed: return "checkpoint capture failed";
    case Result::RestoreFailed: return "checkpoint restore failed; takeover cleared";
    }
    return "unknown result";
}

const char* to_string(Player player) noexcept {
    switch (player) {
    case Player::None: return "replay";
    case Player::P1: return "P1";
    case Player::P2: return "P2";
    }
    return "unknown player";
}

} // namespace takeover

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
    clear();
    context_ = context;
    last_result_ = Result::ContextChanged;
}

Result Session::restore(bool release) {
    if (!checkpoint_) return Result::NoCheckpoint;
    bool restored = false;
    try {
        restored = backend_.restore(*context_);
    } catch (...) {
        // Backend exceptions cannot leave input override armed.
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
        try {
            checkpoint_ = backend_.capture(*context_);
        } catch (...) {
            checkpoint_ = false;
        }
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

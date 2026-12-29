#include <windows.h>
#include <MinHook.h>

#include "takeover/pattern.hpp"
#include "takeover/session.hpp"
#include "takeover/replay_guard.hpp"
#include "takeover/verified_build.hpp"
#include "takeover/auto_takeover.hpp"
#include "takeover/controller_assignment.hpp"
#include "executable_hash.hpp"
#include "profile.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using Address = std::uintptr_t;
using Context = takeover::SessionContext;
using BattleFn = void (*)(void*, float);
using ObjectFn = void (*)(void*);
using InputFn = void (*)(void*, std::uint16_t);
using MappingFn = std::uint16_t (*)(std::uint8_t, std::uint32_t, bool);
using RestoreFn = bool (*)(void*);

HMODULE module_handle{};
std::filesystem::path log_path;
std::mutex log_mutex;
std::once_flag initialized;
std::atomic<Address> system_object{};
std::atomic<std::uint64_t> match_epoch{};
std::atomic<DWORD> owner_thread{};
bool tick_allowed = true;
unsigned mutation_depth{}; // owner thread only
struct PendingRestore { takeover::Command command; std::uint64_t revision; bool disable_after{}; };
std::optional<PendingRestore> pending_restore;
takeover::AutoTakeover automatic;
struct CachedInput { takeover::AssignedController controller; std::uint16_t flags; std::uint64_t revision; };
std::optional<CachedInput> cached_input;
std::optional<takeover::ControllerAssignmentLayout> assignment_layout;
BattleFn original_battle{};
ObjectFn original_match{}, original_system{}, original_replay{};
InputFn original_input{};
MappingFn map_keys{};
ObjectFn save_backup{};
RestoreFn restore_backup{};
Address replay_peers{};
Address battle_mapping_flag{};
Address world_global{};

void log(const std::string& message) {
    std::lock_guard lock(log_mutex);
    SYSTEMTIME time{};
    GetLocalTime(&time);
    std::ofstream file(log_path, std::ios::app);
    file << time.wHour << ':' << time.wMinute << ':' << time.wSecond << ' ' << message << '\n';
    const std::string line = "[GGSTReplayTakeover] " + message + "\n";
    OutputDebugStringA(line.c_str());
}

// Walk every covered region, including a range crossing a page boundary.
bool accessible(Address address, std::size_t length, bool write = false) {
    if (address < 0x10000 || length == 0 || address > std::numeric_limits<Address>::max() - length)
        return false;
    const Address end = address + length;
    while (address < end) {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region)) ||
            region.State != MEM_COMMIT || (region.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
            return false;
        const DWORD permissions = region.Protect & 0xFF;
        const bool writable = permissions == PAGE_READWRITE || permissions == PAGE_WRITECOPY ||
                              permissions == PAGE_EXECUTE_READWRITE || permissions == PAGE_EXECUTE_WRITECOPY;
        const bool readable = writable || permissions == PAGE_READONLY || permissions == PAGE_EXECUTE_READ;
        if (!readable || (write && !writable)) return false;
        const Address next = reinterpret_cast<Address>(region.BaseAddress) + region.RegionSize;
        if (next <= address) return false;
        address = next;
    }
    return true;
}

template<class T> std::optional<T> read(Address address) {
    if (!accessible(address, sizeof(T))) return std::nullopt;
    T value{};
    std::memcpy(&value, reinterpret_cast<void*>(address), sizeof(T));
    return value;
}

template<class T> bool write(Address address, const T& value) {
    if (!accessible(address, sizeof(T), true)) return false;
    std::memcpy(reinterpret_cast<void*>(address), &value, sizeof(T));
    return true;
}

struct Section { std::size_t offset, size; DWORD flags; };
struct Image {
    Address base{};
    std::span<const std::byte> bytes;
    std::vector<Section> sections;

    Image() {
        base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
        auto dos = read<IMAGE_DOS_HEADER>(base);
        if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0)
            throw std::runtime_error("Invalid executable DOS header");
        auto nt = read<IMAGE_NT_HEADERS64>(base + dos->e_lfanew);
        if (!nt || nt->Signature != IMAGE_NT_SIGNATURE ||
            nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
            nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
            throw std::runtime_error("Expected a Windows x64 executable");
        bytes = {reinterpret_cast<const std::byte*>(base), nt->OptionalHeader.SizeOfImage};
        const Address table = base + dos->e_lfanew + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) +
                              nt->FileHeader.SizeOfOptionalHeader;
        for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            auto entry = read<IMAGE_SECTION_HEADER>(table + i * sizeof(IMAGE_SECTION_HEADER));
            if (!entry || entry->VirtualAddress >= bytes.size() ||
                entry->Misc.VirtualSize > bytes.size() - entry->VirtualAddress)
                throw std::runtime_error("Invalid PE section bounds");
            sections.push_back({entry->VirtualAddress, entry->Misc.VirtualSize, entry->Characteristics});
        }
        log("Executable image size=" + std::to_string(bytes.size()) +
            " PE timestamp=" + std::to_string(nt->FileHeader.TimeDateStamp));
    }

    bool contains(Address address, DWORD required) const {
        if (address < base) return false;
        const auto offset = address - base;
        for (const auto& section : sections)
            if (offset >= section.offset && offset - section.offset < section.size &&
                (section.flags & required) == required) return true;
        return false;
    }

    Address find(const char* label, std::string_view text) const {
        const auto pattern = takeover::parse_pattern(text);
        std::optional<Address> result;
        for (const auto& section : sections) {
            if (!(section.flags & IMAGE_SCN_MEM_EXECUTE) || section.size < pattern.size()) continue;
            if (!accessible(base + section.offset, section.size))
                throw std::runtime_error("Unreadable executable section");
            const auto range = bytes.subspan(section.offset, section.size);
            // unique_match alone deliberately conflates no match and ambiguous.
            // Count explicitly across sections so ambiguities cannot hide.
            for (std::size_t offset = 0; offset <= range.size() - pattern.size(); ++offset) {
                bool matches = true;
                for (std::size_t j = 0; j < pattern.size(); ++j)
                    if (pattern[j] != -1 && std::to_integer<int>(range[offset + j]) != pattern[j]) {
                        matches = false;
                        break;
                    }
                if (!matches) continue;
                if (result) throw std::runtime_error(std::string("Ambiguous signature: ") + label);
                result = base + section.offset + offset;
            }
        }
        if (!result) throw std::runtime_error(std::string("Missing signature: ") + label);
        log(std::string("Resolved ") + label + " RVA=" + std::to_string(*result - base));
        return *result;
    }

    Address relative(Address instruction, std::size_t displacement, std::size_t end) const {
        if (instruction < base || instruction - base >= bytes.size())
            throw std::runtime_error("Relative instruction outside executable");
        auto target = takeover::resolve_relative32(bytes, instruction - base + displacement,
                                                  instruction - base + end);
        if (!target) throw std::runtime_error("Invalid signed RIP-relative address");
        return base + *target;
    }
};

// Each observation follows one world pointer. A second identical observation
// is required before admitting it; partial or contradictory reads deny access.
takeover::ReplayEvidence observe_replay(Address battle) {
    takeover::ReplayEvidence evidence;
    evidence.epoch = match_epoch.load();
    evidence.world = read<Address>(world_global).value_or(0);
    evidence.common = read<Address>(evidence.world + profile::world_common).value_or(0);
    evidence.world_battle = read<Address>(evidence.world + profile::world_battle).value_or(0);
    evidence.mode = read<std::uint8_t>(evidence.common + profile::common_mode);
    evidence.network = read<std::uint8_t>(battle + profile::battle_network);
    evidence.replay_controller = read<Address>(battle + profile::battle_replay_controller).value_or(0);
    for (std::size_t i = 0; i < 2; ++i) {
        const std::size_t peer = i == 0 ? 0 : 3;
        evidence.peer_operations[i] = read<std::uint32_t>(replay_peers + peer * profile::peer_stride + profile::peer_operation);
    }
    const auto engine = read<Address>(battle + profile::battle_engine);
    const auto rollback = read<Address>(battle + profile::battle_rollback);
    const auto state = read<Address>(battle + profile::battle_state);
    const auto round = state ? read<std::uint32_t>(*state + profile::round) : std::nullopt;
    if (engine && rollback && round && accessible(*engine + profile::engine_inputs, profile::input_stride * 6) &&
        accessible(replay_peers, profile::peer_stride * 6))
        evidence.context = Context{battle, *engine, replay_peers, *rollback, *round};
    return evidence;
}

struct Observations { takeover::ReplayEvidence before, after; };
Observations observe_twice(Address battle) {
    const auto before = observe_replay(battle);
    const auto after = observe_replay(battle);
    return {before, after};
}

// Engine calls may reenter any hook. Nested hooks always pass through, never
// executing takeover, pause, commands, or another engine mutation.
class EngineMutation {
public:
    EngineMutation() { ++mutation_depth; }
    ~EngineMutation() { --mutation_depth; }
    EngineMutation(const EngineMutation&) = delete;
    EngineMutation& operator=(const EngineMutation&) = delete;
};

bool operation_allowed(const Context& expected);
void invalidate_replay();

struct ReaderHead { std::uint32_t cursor{}, count{}, position{}; };
static_assert(sizeof(ReaderHead) == 12);

class NativeBackend final : public takeover::Backend {
    std::array<std::byte, profile::backup_stride> snapshot{};
    std::array<ReaderHead, 6> heads{};
    std::array<Address, 6> peer_buffers{};
    Address backup_buffer{};
    std::int32_t backup_slots{};
    std::optional<Context> saved;

    std::optional<Address> buffer(const Context& context) const {
        auto count = read<std::int32_t>(context.rollback + profile::backup_capacity);
        auto data = read<Address>(context.rollback + profile::backup_data);
        if (!count || *count < 2 || *count > 256 || !data ||
            !accessible(*data, profile::backup_stride * static_cast<std::size_t>(*count), true) ||
            !accessible(context.rollback + profile::backup_index, sizeof(std::int32_t), true) ||
            !accessible(context.rollback + profile::rollback_frame, sizeof(std::int32_t), true) ||
            !accessible(context.rollback + profile::rollback_total, sizeof(std::int32_t), true))
            return std::nullopt;
        return *data;
    }

    bool readers(const Context& context, bool verify) {
        for (std::size_t i = 0; i < heads.size(); ++i) {
            const Address peer = context.replay + profile::replay_peers + i * profile::peer_stride;
            auto buffer_pointer = read<Address>(peer);
            // Unused peer buffers may be null. We never dereference them;
            // their identities, including null, still bind the bookmark.
            if (!buffer_pointer ||
                !accessible(peer + profile::read_head, sizeof(ReaderHead), true)) return false;
            if (verify && *buffer_pointer != peer_buffers[i]) return false;
        }
        return true;
    }

public:
    bool capture(const Context& context) override {
        saved.reset();
        if (!operation_allowed(context)) return false;
        const EngineMutation mutation;
        auto data = buffer(context);
        if (!data || !readers(context, false)) return false;
        const auto slots = *read<std::int32_t>(context.rollback + profile::backup_capacity);
        auto old_index = read<std::int32_t>(context.rollback + profile::backup_index);
        // An unused rollback ring may start at -1 before its first save.
        if (!old_index || *old_index < -1 || *old_index >= slots) return false;
        const Address slot = *data + static_cast<std::size_t>(slots - 1) * profile::backup_stride;
        std::array<std::byte, profile::backup_stride> live_slot{};
        std::memcpy(live_slot.data(), reinterpret_cast<void*>(slot), live_slot.size());
        constexpr std::array<std::size_t, 3> save_fields{
            profile::save_same_frames, profile::save_half_frames, profile::save_count};
        std::array<std::int32_t, 3> old_fields{};
        const auto old_limit = read<std::uint8_t>(context.rollback + profile::save_limit);
        if (!old_limit || !accessible(context.rollback + profile::save_limit, 1, true)) return false;
        for (std::size_t i = 0; i < save_fields.size(); ++i) {
            const auto field = read<std::int32_t>(context.rollback + save_fields[i]);
            if (!field || !accessible(context.rollback + save_fields[i], sizeof(std::int32_t), true)) return false;
            old_fields[i] = *field;
        }
        if (!operation_allowed(context) || !write(context.rollback + profile::backup_index, slots - 2)) return false;
        bool bookkeeping = write(context.rollback + profile::save_limit, std::uint8_t{0});
        for (const auto offset : save_fields)
            bookkeeping = write(context.rollback + offset, std::int32_t{0}) && bookkeeping;
        if (bookkeeping && operation_allowed(context)) save_backup(reinterpret_cast<void*>(context.rollback));
        else bookkeeping = false;
        const bool still_allowed = operation_allowed(context);
        // A callback may have replaced the rollback owner. Never write even
        // cleanup bytes into an object whose replay ownership was revoked.
        if (!still_allowed) return false;
        const auto saved_index = read<std::int32_t>(context.rollback + profile::backup_index);
        bookkeeping = write(context.rollback + profile::save_limit, *old_limit) && bookkeeping;
        for (std::size_t i = 0; i < save_fields.size(); ++i)
            bookkeeping = write(context.rollback + save_fields[i], old_fields[i]) && bookkeeping;
        // Keep the game's normal ring position intact. Own a process-local copy.
        const bool index_restored = write(context.rollback + profile::backup_index, *old_index);
        auto set = read<std::uint8_t>(slot);
        if (!still_allowed || !index_restored || !bookkeeping || saved_index != slots - 1 || !set || !*set ||
            buffer(context) != data || !readers(context, false)) {
            if (accessible(slot, live_slot.size(), true))
                std::memcpy(reinterpret_cast<void*>(slot), live_slot.data(), live_slot.size());
            return false;
        }
        std::memcpy(snapshot.data(), reinterpret_cast<void*>(slot), snapshot.size());
        std::memcpy(reinterpret_cast<void*>(slot), live_slot.data(), live_slot.size());
        for (std::size_t i = 0; i < heads.size(); ++i) {
            const Address peer = context.replay + profile::replay_peers + i * profile::peer_stride;
            heads[i] = *read<ReaderHead>(peer + profile::read_head);
            peer_buffers[i] = *read<Address>(peer);
        }
        backup_buffer = *data;
        backup_slots = slots;
        saved = context;
        return true;
    }

    bool restore(const Context& context) override {
        if (!operation_allowed(context)) return false;
        const EngineMutation mutation;
        const auto data = buffer(context);
        if (!saved || *saved != context || !data || *data != backup_buffer ||
            read<std::int32_t>(context.rollback + profile::backup_capacity) != backup_slots ||
            !readers(context, true)) return false;
        const auto old_index = read<std::int32_t>(context.rollback + profile::backup_index);
        const auto old_frame = read<std::int32_t>(context.rollback + profile::rollback_frame);
        const auto old_total = read<std::int32_t>(context.rollback + profile::rollback_total);
        if (!old_index || !old_frame || !old_total) return false;
        const Address slot = *data + static_cast<std::size_t>(backup_slots - 1) * profile::backup_stride;
        std::array<std::byte, profile::backup_stride> live_slot{};
        std::memcpy(live_slot.data(), reinterpret_cast<void*>(slot), live_slot.size());
        if (!operation_allowed(context)) return false;
        std::memcpy(reinterpret_cast<void*>(slot), snapshot.data(), snapshot.size());
        const bool prepared = write(context.rollback + profile::backup_index, std::int32_t{0}) &&
                              write(context.rollback + profile::rollback_frame, std::int32_t{1}) &&
                              write(context.rollback + profile::rollback_total, std::int32_t{0});
        if (!operation_allowed(context)) return false;
        if (!prepared) {
            std::memcpy(reinterpret_cast<void*>(slot), live_slot.data(), live_slot.size());
            write(context.rollback + profile::backup_index, *old_index);
            write(context.rollback + profile::rollback_frame, *old_frame);
            write(context.rollback + profile::rollback_total, *old_total);
            return false;
        }
        const bool rollback_applied = restore_backup(reinterpret_cast<void*>(context.rollback));
        const bool still_allowed = operation_allowed(context);
        if (!still_allowed) return false;
        const bool index_matches = read<std::int32_t>(context.rollback + profile::backup_index) == backup_slots - 1;
        // Rollback rewrites its ring. Preserve the live special record, while the
        // independent bookmark remains available for the next retry.
        bool restored = write(context.rollback + profile::rollback_frame, std::int32_t{0});
        restored = write(context.rollback + profile::rollback_total, std::int32_t{0}) && restored;
        if (buffer(context) != data) return false;
        std::memcpy(reinterpret_cast<void*>(slot), live_slot.data(), live_slot.size());
        if (!still_allowed || !rollback_applied || !index_matches) {
            if (!rollback_applied) write(context.rollback + profile::backup_index, *old_index);
            return false;
        }
        if (!readers(context, true)) return false;
        for (std::size_t i = 0; i < heads.size(); ++i) {
            if (!operation_allowed(context)) return false;
            restored = write(context.replay + profile::replay_peers + i * profile::peer_stride + profile::read_head, heads[i]) && restored;
        }
        return restored;
    }
} backend;
takeover::Session session{backend};
takeover::ReplayGuard replay_guard{session};

void invalidate_replay() {
    automatic.cancel();
    cached_input.reset();
    replay_guard.reset();
    pending_restore.reset();
    tick_allowed = true;
}

bool operation_allowed(const Context& expected) {
    if (GetCurrentThreadId() != owner_thread.load()) return false;
    const auto observations = observe_twice(expected.battle);
    if (!replay_guard.evidence() || *replay_guard.evidence() != observations.before ||
        !takeover::allows(expected, observations.before, observations.after)) {
        invalidate_replay();
        return false;
    }
    return true;
}

bool eligible() {
    if (GetCurrentThreadId() != owner_thread.load() || mutation_depth != 0 || !session.context()) return false;
    const auto expected = *session.context();
    return operation_allowed(expected);
}

void report(takeover::Command command) {
    if (!eligible()) return;
    const auto observations = observe_twice(session.context()->battle);
    const auto revision = replay_guard.revision();
    const auto result = replay_guard.command(command, observations.before, observations.after);
    if (revision != replay_guard.revision()) pending_restore.reset();
    log("Command=" + std::to_string(static_cast<int>(command)) + " result=" + takeover::to_string(result) +
        " player=" + takeover::to_string(session.selected()) +
        " checkpoint=" + (session.has_checkpoint() ? "yes" : "no") +
        " paused=" + (session.paused() ? "yes" : "no"));
}

bool game_focused() {
    DWORD process{};
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

std::optional<takeover::AssignedController> controller_assignment_once() {
    if (!assignment_layout || !replay_guard.evidence()) return std::nullopt;
    const auto common = replay_guard.evidence()->common;
    const auto pad = read<std::uint8_t>(common + profile::common_pad);
    if (!pad || *pad >= 4) return std::nullopt;
    std::array<std::optional<takeover::ControllerBinding>, 2> bindings;
    for (std::size_t side = 0; side < bindings.size(); ++side) {
        const auto assigned = read<std::uint8_t>(common + assignment_layout->assigned_offsets[side]);
        std::optional<std::uint32_t> assigned_pad;
        if (assignment_layout->pad_width == takeover::AssignmentPadWidth::Byte)
            assigned_pad = read<std::uint8_t>(common + assignment_layout->pad_offsets[side]);
        else if (assignment_layout->pad_width == takeover::AssignmentPadWidth::Dword)
            assigned_pad = read<std::uint32_t>(common + assignment_layout->pad_offsets[side]);
        if (!assigned || *assigned > 1 || !assigned_pad || (*assigned && *assigned_pad >= 4))
            return std::nullopt;
        bindings[side] = takeover::ControllerBinding{static_cast<std::uint8_t>(*assigned_pad), *assigned != 0};
    }
    const auto side = takeover::resolve_assigned_side(*pad, bindings);
    const auto device = read<Address>(system_object.load() + profile::system_pads + *pad * sizeof(Address));
    if (!side || !device || !accessible(*device + profile::pad_keys, sizeof(std::uint32_t))) return std::nullopt;
    return takeover::AssignedController{*device, *pad, *side};
}

std::optional<takeover::AssignedController> assigned_controller() {
    if (!eligible()) return std::nullopt;
    const auto before = controller_assignment_once();
    const auto after = controller_assignment_once();
    if (before != after || !eligible()) return std::nullopt;
    return before;
}

std::optional<std::uint16_t> live_battle_flags(const takeover::AssignedController& controller) {
    if (!eligible() || assigned_controller() != controller) return std::nullopt;
    const auto keys = read<std::uint32_t>(controller.device_identity + profile::pad_keys);
    const auto old_mapping = read<std::uint8_t>(battle_mapping_flag);
    // Start/Select and menu navigation must not start a takeover. Let the user
    // return to neutral rather than treating a menu-only sample as gameplay.
    if (!keys || !old_mapping || *old_mapping > 1 || (*keys & 0x00C00000U) != 0) return std::nullopt;
    std::uint16_t mapped{};
    bool restored = false;
    {
        const EngineMutation mutation;
        if (!write(battle_mapping_flag, std::uint8_t{1})) return std::nullopt;
        mapped = map_keys(controller.pad, *keys & 0x003FFFFFU, false);
        restored = write(battle_mapping_flag, *old_mapping);
    }
    if (!restored || !eligible()) { invalidate_replay(); return std::nullopt; }
    if (assigned_controller() != controller) return std::nullopt;
    return static_cast<std::uint16_t>(mapped & 0x7FFFU);
}

void apply_auto_action(const takeover::AutoAction& action) {
    if (action.kind == takeover::AutoActionKind::Stop) {
        cached_input.reset();
        // Keep the checkpoint only long enough to restore original playback.
        // Stop never changes the selected side or accepts further live input.
        if (eligible() && session.has_checkpoint()) {
            pending_restore = PendingRestore{takeover::Command::Release, replay_guard.revision(), true};
        } else invalidate_replay();
        return;
    }
    if (action.kind != takeover::AutoActionKind::Start || !action.controller) return;
    const auto controller = *action.controller;
    if (!eligible() || assigned_controller() != controller) { invalidate_replay(); return; }
    const auto revision = replay_guard.revision();
    // Capture at the first input, rather than when B was pressed, so retries
    // restart at the exact takeover boundary.
    report(takeover::Command::Save);
    if (!eligible() || replay_guard.revision() != revision || !session.has_checkpoint() ||
        assigned_controller() != controller) {
        invalidate_replay();
        return;
    }
    report(controller.side == takeover::Player::P1 ? takeover::Command::P1 : takeover::Command::P2);
    if (session.paused()) report(takeover::Command::Pause);
    const bool started = eligible() && replay_guard.revision() == revision && session.selected() == controller.side &&
                         assigned_controller() == controller;
    automatic.complete_start(started);
    if (!started) invalidate_replay();
}

void poll_automatic() {
    cached_input.reset();
    const auto before_phase = automatic.phase();
    takeover::AutoSample sample;
    sample.b_down = (GetAsyncKeyState('B') & 0x8000) != 0;
    sample.focused = game_focused();
    sample.replay_allowed = eligible();
    sample.replay_revision = replay_guard.revision();
    if (sample.replay_allowed && sample.focused) {
        sample.controller = assigned_controller();
        // B edges only change the switch. Never call the game's mapper while
        // Off/Stopping or while B itself could be mapped as an attack.
        if (sample.controller && automatic.enabled() && !sample.b_down)
            sample.battle_flags = live_battle_flags(*sample.controller);
    }
    sample.replay_allowed = eligible();
    sample.replay_revision = replay_guard.revision();
    const auto action = automatic.sample(sample);
    apply_auto_action(action);
    if (automatic.phase() == takeover::AutoPhase::Off && before_phase != takeover::AutoPhase::Off &&
        action.kind == takeover::AutoActionKind::None) invalidate_replay();
    if (automatic.phase() == takeover::AutoPhase::Active && sample.controller && sample.battle_flags &&
        eligible() && assigned_controller() == sample.controller)
        cached_input = CachedInput{*sample.controller, *sample.battle_flags, replay_guard.revision()};
}

void poll_hotkeys() {
    static constexpr std::array<int, 5> keys{VK_F10, VK_F9, VK_F6, VK_F3, VK_F4};
    static constexpr std::array<takeover::Command, 5> commands{
        takeover::Command::Release, takeover::Command::Retry, takeover::Command::Save,
        takeover::Command::Pause, takeover::Command::Step};
    static std::array<bool, 5> previous{};
    const bool focused = game_focused();
    bool handled = false;
    for (std::size_t i = 0; i < previous.size(); ++i) {
        const bool down = (GetAsyncKeyState(keys[i]) & 0x8000) != 0;
        const bool pressed = down && !previous[i];
        previous[i] = down;
        if (!pressed || !focused || handled || !eligible() || !automatic.enabled() ||
            automatic.phase() == takeover::AutoPhase::Stopping) continue;
        handled = true;
        if (commands[i] == takeover::Command::Release) {
            const auto action = automatic.request_stop();
            apply_auto_action(action);
            if (automatic.phase() == takeover::AutoPhase::Off) invalidate_replay();
            continue;
        }
        if (commands[i] == takeover::Command::Save && session.selected() != takeover::Player::None) {
            log("F6 rejected during takeover; F10 restores and releases before replacing a bookmark");
            continue;
        }
        if ((commands[i] == takeover::Command::Retry || commands[i] == takeover::Command::Release) &&
            session.has_checkpoint()) pending_restore = PendingRestore{commands[i], replay_guard.revision(), false};
        else report(commands[i]);
    }
}

void battle_hook(void* object, float delta) {
    DWORD unclaimed = 0;
    owner_thread.compare_exchange_strong(unclaimed, GetCurrentThreadId());
    if (GetCurrentThreadId() != owner_thread.load() || mutation_depth != 0) { original_battle(object, delta); return; }
    const auto observations = observe_twice(reinterpret_cast<Address>(object));
    const auto revision = replay_guard.revision();
    const bool was_admitted = replay_guard.evidence().has_value();
    const bool admitted = replay_guard.refresh(observations.before, observations.after);
    if (revision != replay_guard.revision()) {
        automatic.cancel();
        cached_input.reset();
        pending_restore.reset();
        tick_allowed = true;
        if (admitted || was_admitted)
            log(admitted ? "Replay permit ready; B arms automatic takeover" : "Replay permit lost; all takeover state discarded");
    }
    poll_automatic();
    poll_hotkeys();
    if (!eligible()) { original_battle(object, delta); return; }
    const auto decision = observe_twice(reinterpret_cast<Address>(object));
    const auto decision_revision = replay_guard.revision();
    tick_allowed = replay_guard.should_tick(decision.before, decision.after);
    if (decision_revision != replay_guard.revision()) pending_restore.reset();
    // A retry while paused gets one battle call so restoration happens at the
    // replay-update boundary, then remains paused.
    if (pending_restore && pending_restore->revision == replay_guard.revision()) tick_allowed = true;
    if (!eligible()) { original_battle(object, delta); return; }
    if (tick_allowed) original_battle(object, delta);
}

void match_hook(void* object) {
    match_epoch.fetch_add(1);
    original_match(object);
}

void system_hook(void* object) {
    original_system(object);
    system_object.store(reinterpret_cast<Address>(object), std::memory_order_relaxed);
}

void input_hook(void* analyzer, std::uint16_t replay_input) {
    if (!eligible() || automatic.phase() != takeover::AutoPhase::Active || session.selected() == takeover::Player::None) {
        original_input(analyzer, replay_input);
        return;
    }
    const auto context = *session.context();
    const std::size_t slot = session.selected() == takeover::Player::P1 ? 0 : 3;
    if (reinterpret_cast<Address>(analyzer) != context.engine + profile::engine_inputs + slot * profile::input_stride) {
        original_input(analyzer, replay_input);
        return;
    }
    if (!cached_input) {
        apply_auto_action(automatic.request_stop());
        original_input(analyzer, replay_input);
        return;
    }
    // Assignment validation may revoke the permit and clear the global cache.
    // Own a value copy before making any such call.
    const auto input = *cached_input;
    if (input.revision != replay_guard.revision() || input.controller.side != session.selected() ||
        !game_focused() || assigned_controller() != input.controller) {
        apply_auto_action(automatic.request_stop());
        original_input(analyzer, replay_input);
        return;
    }
    const auto live_input = input.flags;
    if (!eligible()) { original_input(analyzer, replay_input); return; }
    original_input(analyzer, live_input);
}

void replay_hook(void* object) {
    if (!eligible()) { original_replay(object); return; }
    if (reinterpret_cast<Address>(object) != replay_guard.evidence()->replay_controller) {
        invalidate_replay();
        original_replay(object);
        return;
    }
    if (!tick_allowed) return;
    if (session.selected() == takeover::Player::None) original_replay(object);
    if (!eligible()) return;
    if (pending_restore) {
        const auto command = *pending_restore;
        pending_restore.reset();
        if (command.revision == replay_guard.revision()) {
            report(command.command);
            if (command.disable_after) {
                automatic.complete_stop();
                invalidate_replay();
            }
        }
    }
}

void install() {
    std::array<wchar_t, 32768> path{};
    const auto length = GetModuleFileNameW(module_handle, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) return;
    const std::filesystem::path plugin_path{path.data()};
    log_path = plugin_path.parent_path() / L"GGSTReplayTakeover.log";
    const auto ini = plugin_path.parent_path() / L"GGSTReplayTakeover.ini";
    if (!GetPrivateProfileIntW(L"General", L"Enable", 1, ini.c_str())) {
        log("Disabled in INI; no hooks installed");
        return;
    }
    GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (_wcsicmp(std::filesystem::path(path.data()).filename().c_str(), L"GGST-Win64-Shipping.exe") != 0) {
        log("Wrong executable; no hooks installed");
        return;
    }
    try {
        log("Starting 0.3.0 replay-only plugin; profile=" + std::string(profile::name));
        const auto digest = takeover::hash_running_executable();
        const auto verified = digest ? takeover::verified_build_for(*digest) : std::nullopt;
        if (!verified) {
            log("Native runtime locked: executable has no verified replay-to-live exclusion evidence. SHA256=" + digest.value_or("unavailable"));
            return;
        }
        assignment_layout = verified->controller_assignment;
        if (!assignment_layout) {
            log("Native runtime locked: verified controller-side assignment layout is unavailable");
            return;
        }
        const auto width = static_cast<std::size_t>(assignment_layout->pad_width);
        if ((width != 1 && width != 4) || assignment_layout->pad_offsets[0] == assignment_layout->pad_offsets[1] ||
            assignment_layout->assigned_offsets[0] == assignment_layout->assigned_offsets[1]) {
            log("Native runtime locked: invalid controller assignment layout");
            return;
        }
        for (std::size_t side = 0; side < 2; ++side)
            if (assignment_layout->pad_offsets[side] == 0 || assignment_layout->pad_offsets[side] > 0x100000 ||
                assignment_layout->assigned_offsets[side] == 0 || assignment_layout->assigned_offsets[side] > 0x100000) {
                log("Native runtime locked: invalid controller assignment field offset");
                return;
            }
        const std::array<std::pair<std::size_t, std::size_t>, 4> fields{{
            {assignment_layout->pad_offsets[0], width}, {assignment_layout->pad_offsets[1], width},
            {assignment_layout->assigned_offsets[0], 1}, {assignment_layout->assigned_offsets[1], 1}}};
        for (std::size_t i = 0; i < fields.size(); ++i)
            for (std::size_t j = i + 1; j < fields.size(); ++j)
                if (fields[i].first < fields[j].first + fields[j].second &&
                    fields[j].first < fields[i].first + fields[i].second) {
                    log("Native runtime locked: overlapping controller assignment fields");
                    return;
                }
        const Image image;
        const Address battle = image.find("battle", profile::battle);
        const Address match = image.find("match", profile::match);
        const Address input = image.find("input", profile::input);
        const Address system = image.find("system", profile::system);
        const Address replay = image.find("replay", profile::replay);
        map_keys = reinterpret_cast<MappingFn>(image.find("mapping", profile::mapping));
        save_backup = reinterpret_cast<ObjectFn>(image.find("save", profile::save));
        restore_backup = reinterpret_cast<RestoreFn>(image.find("restore", profile::restore));
        const Address readers_reference = image.find("replay readers", profile::readers);
        const Address reader_head = image.relative(readers_reference, 0x2F, 0x33);
        if (reader_head < 8) throw std::runtime_error("Invalid replay-reader global");
        replay_peers = reader_head - 8;
        if (!image.contains(replay_peers, IMAGE_SCN_MEM_WRITE) || !accessible(replay_peers, profile::peer_stride * 6, true))
            throw std::runtime_error("Invalid replay-peer global");
        const Address world_reference = image.find("world", profile::world);
        world_global = image.relative(world_reference, 8, 12);
        if (!image.contains(world_global, IMAGE_SCN_MEM_READ) || !accessible(world_global, sizeof(Address)))
            throw std::runtime_error("Invalid GWorld global");
        const Address mapping_call = image.find("mapping call", profile::mapping_call);
        const Address mapping_getter = image.relative(mapping_call, 1, 5);
        if (!image.contains(mapping_getter, IMAGE_SCN_MEM_EXECUTE) ||
            !accessible(mapping_getter, 7) || *read<std::uint8_t>(mapping_getter) != 0x0F ||
            *read<std::uint8_t>(mapping_getter + 1) != 0xB6 ||
            *read<std::uint8_t>(mapping_getter + 2) != 0x05)
            throw std::runtime_error("Unexpected key-mapping getter instruction");
        battle_mapping_flag = image.relative(mapping_getter, 3, 7);
        if (!image.contains(battle_mapping_flag, IMAGE_SCN_MEM_WRITE) || !accessible(battle_mapping_flag, 1, true))
            throw std::runtime_error("Key-mapping global is not writable executable data");
        const auto init = MH_Initialize();
        if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED)
            throw std::runtime_error("MinHook initialization failed");
        struct Hook { Address target; void* replacement; void** original; };
        const std::array<Hook, 5> hooks{{
            {battle, reinterpret_cast<void*>(&battle_hook), reinterpret_cast<void**>(&original_battle)},
            {match, reinterpret_cast<void*>(&match_hook), reinterpret_cast<void**>(&original_match)},
            {input, reinterpret_cast<void*>(&input_hook), reinterpret_cast<void**>(&original_input)},
            {system, reinterpret_cast<void*>(&system_hook), reinterpret_cast<void**>(&original_system)},
            {replay, reinterpret_cast<void*>(&replay_hook), reinterpret_cast<void**>(&original_replay)}}};
        std::vector<void*> created;
        try {
            for (const auto& hook : hooks) {
                auto target = reinterpret_cast<void*>(hook.target);
                if (MH_CreateHook(target, hook.replacement, hook.original) != MH_OK)
                    throw std::runtime_error("Hook creation failed; another mod may already own this function");
                created.push_back(target);
                if (MH_QueueEnableHook(target) != MH_OK) throw std::runtime_error("Cannot queue hook");
            }
            if (MH_ApplyQueued() != MH_OK) throw std::runtime_error("Cannot enable hook set");
        } catch (...) {
            for (void* target : created) MH_DisableHook(target);
            for (void* target : created) MH_RemoveHook(target);
            throw;
        }
        log("Hooks installed. Waiting for an offline replay in the active game world.");
    } catch (const std::exception& error) {
        log(std::string("Plugin inactive: ") + error.what());
    }
}
} // namespace

// Ultimate ASI Loader calls this outside the Windows loader lock.
extern "C" __declspec(dllexport) void InitializeASI() {
    std::call_once(initialized, install);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        module_handle = instance;
        // Keep CRT thread notifications: Windows builds link the static CRT.
    }
    // Hooks live until process exit. Hot unloading is deliberately unsupported.
    return TRUE;
}

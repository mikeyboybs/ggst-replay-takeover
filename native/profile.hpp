#pragma once

#include <cstddef>
#include <string_view>

// Ragna / Steam build 27060441 rollback/world facts, combined with candidate
// replay-specific bindings. Full integration still requires in-game validation.
namespace profile {
inline constexpr std::string_view name = "Ragna / Steam 27060441 candidate";
inline constexpr char battle[] = "40 53 57 41 54 41 55 48 81 EC 88 00 00 00";
inline constexpr char match[] = "48 89 5C 24 10 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 F0 48 81 EC 10 01 00 00 0F 29 B4 24";
inline constexpr char input[] = "0F B7 41 02 44 0F B7 D2";
inline constexpr char system[] = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 33 DB 48 8B F1 8B FB";
inline constexpr char replay[] = "40 53 41 56 48 83 EC 68 45 32 F6";
inline constexpr char mapping[] = "89 54 24 ? 89 4C 24 ? 53 55 56 57 41 54 41 55 41 56 41 57 48 83 EC ? 8B FA";
// The exact save signature includes IMUL's 0x8760 slot stride, preventing
// activation against the older 0x8740 layout even if its prologue is identical.
inline constexpr char save[] = "48 89 74 24 10 57 48 83 EC 20 8B 41 20 48 8B F9 FF C0 99 F7 79 08 89 51 20 48 63 C2 48 69 F0 60 87 00 00 48 03 71 10 C6 06 00";
inline constexpr char restore[] = "48 89 5C 24 18 48 89 6C 24 20 41 56 48 83 EC 20 8B 81 A8 04 00 00 48 8B D9 85 C0 0F 8E ? ? ? ? 01 41 38 8D 50 01 FF 41 3C 44 8B 41 08 41 3B C0";
inline constexpr char world[] = "0F 2E ? 74 ? 48 8B 1D ? ? ? ? 48 85 DB 74";
inline constexpr char readers[] = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 20 48 8B 01 48 63 DA FF 50 70 48 8B CB 33 ED 48 C1 E1 08 48 8D 1D";
inline constexpr char mapping_call[] = "E8 ? ? ? ? 84 C0 75 ? E8 ? ? ? ? 84 C0 75 ? 48 8B CF 48 8D 14 5B 48 03 0D ? ? ? ? 0F B6 8C D1";

inline constexpr std::size_t battle_rollback = 0xC20;
inline constexpr std::size_t battle_engine = 0xC38;
inline constexpr std::size_t battle_state = 0xC50;
inline constexpr std::size_t battle_replay_controller = 0xC70;
inline constexpr std::size_t battle_network = 0xF24;
inline constexpr std::size_t world_battle = 0x130;
inline constexpr std::size_t world_common = 0x188;
inline constexpr std::size_t round = 0x118;
inline constexpr std::size_t engine_inputs = 0x3868;
inline constexpr std::size_t input_stride = 0x7E;
inline constexpr std::size_t replay_peers = 0;
inline constexpr std::size_t peer_stride = 0x28;
inline constexpr std::size_t read_head = 8;
inline constexpr std::size_t peer_operation = 0x20;
inline constexpr std::size_t backup_stride = 0x8760;
inline constexpr std::size_t backup_capacity = 0x8;
inline constexpr std::size_t backup_data = 0x10;
inline constexpr std::size_t backup_index = 0x20;
inline constexpr std::size_t rollback_total = 0x38;
inline constexpr std::size_t rollback_frame = 0x4A8;
inline constexpr std::size_t save_same_frames = 0x4AC;
inline constexpr std::size_t save_half_frames = 0x4B8;
inline constexpr std::size_t save_limit = 0x4C7;
inline constexpr std::size_t save_count = 0x4C8;
inline constexpr std::size_t common_mode = 0x2F0;
inline constexpr std::size_t common_pad = 0x2F3;
inline constexpr std::size_t system_pads = 0x1F8;
inline constexpr std::size_t pad_keys = 0x78;
inline constexpr unsigned char replay_mode = 0x17;
} // namespace profile

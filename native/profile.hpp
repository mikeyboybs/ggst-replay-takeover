#pragma once

#include <cstddef>
#include <string_view>

// Interoperability facts for the upstream GGST 2.00 profile. These are
// candidates until validated against a real executable and replay session.
namespace profile {
inline constexpr std::string_view name = "GGST 2.00 candidate / replay-0.2.5";
inline constexpr char battle[] = "40 53 57 41 54 41 55 48 81 EC 88 00 00 00";
inline constexpr char match[] = "48 89 5C 24 10 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 F0 48 81 EC 10 01 00 00 0F 29 B4 24";
inline constexpr char input[] = "0F B7 41 02 44 0F B7 D2";
inline constexpr char system[] = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 33 DB 48 8B F1 8B FB";
inline constexpr char replay[] = "40 53 41 56 48 83 EC 68 45 32 F6";
inline constexpr char mode[] = "0F B6 81 F0 02 00 00 C3";
inline constexpr char mapping[] = "89 54 24 ? 89 4C 24 ? 53 55 56 57 41 54 41 55 41 56 41 57 48 83 EC ? 8B FA";
inline constexpr char save[] = "48 89 74 24 ? 57 48 83 EC ? 8B 41 ? 48 8B F9 FF C0";
inline constexpr char restore[] = "48 89 5C 24 ? 48 89 6C 24 ? 41 56 48 83 EC ? 8B 81";
inline constexpr char manager[] = "48 8D 05 ? ? ? ? C3 CC CC CC CC CC CC CC CC 48 63 C1";
inline constexpr char mapping_call[] = "E8 ? ? ? ? 84 C0 75 ? E8 ? ? ? ? 84 C0 75 ? 48 8B CF 48 8D 14 5B 48 03 0D ? ? ? ? 0F B6 8C D1";

inline constexpr std::size_t battle_rollback = 0xC20;
inline constexpr std::size_t battle_engine = 0xC38;
inline constexpr std::size_t battle_state = 0xC50;
inline constexpr std::size_t round = 0x118;
inline constexpr std::size_t engine_inputs = 0x3868;
inline constexpr std::size_t input_stride = 0x7E;
inline constexpr std::size_t replay_peers = 0xD5438;
inline constexpr std::size_t peer_stride = 0x28;
inline constexpr std::size_t read_head = 8;
inline constexpr std::size_t backup_stride = 0x8740;
inline constexpr std::size_t saved_slot = 19;
inline constexpr std::size_t backup_data = 0x10;
inline constexpr std::size_t backup_count = 0x18;
inline constexpr std::size_t backup_index = 0x20;
inline constexpr std::size_t rollback_total = 0x38;
inline constexpr std::size_t rollback_frame = 0x4A8;
inline constexpr std::size_t common_mode = 0x2F0;
inline constexpr std::size_t common_pad = 0x2F3;
inline constexpr std::size_t system_pads = 0x1F8;
inline constexpr std::size_t pad_keys = 0x78;
inline constexpr unsigned char replay_mode = 0x17;
} // namespace profile

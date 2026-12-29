#pragma once

#include <span>
#include <string_view>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace takeover {

enum class AssignmentPadWidth : std::uint8_t { Byte = 1, Dword = 4 };

// Offsets are relative to GameCommon, recorded separately for P1 and P2.
// They must be established on the exact approved executable; no guessed
// assignment offset or controller-number-to-player fallback is provided.
struct ControllerAssignmentLayout {
    std::array<std::size_t, 2> pad_offsets;
    std::array<std::size_t, 2> assigned_offsets;
    AssignmentPadWidth pad_width;
};

struct VerifiedBuild {
    std::string_view sha256;
    std::string_view profile;
    std::optional<ControllerAssignmentLayout> controller_assignment{};
};

// Only an exact, canonical SHA-256 digest can identify an approved executable.
// Profile labels, executable names, and Steam build numbers grant no authority.
[[nodiscard]] bool matches_verified_build(
    std::string_view digest, std::span<const VerifiedBuild> builds) noexcept;

// Deliberately empty until actual game safety evidence approves an executable.
// There is no configuration, environment, or signature-only override.
[[nodiscard]] std::span<const VerifiedBuild> approved_builds() noexcept;
[[nodiscard]] bool is_verified_build(std::string_view digest) noexcept;
[[nodiscard]] std::optional<VerifiedBuild> verified_build_for(std::string_view digest) noexcept;

}  // namespace takeover

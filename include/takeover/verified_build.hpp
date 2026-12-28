#pragma once

#include <span>
#include <string_view>

namespace takeover {

struct VerifiedBuild {
    std::string_view sha256;
    std::string_view profile;
};

// Only an exact, canonical SHA-256 digest can identify an approved executable.
// Profile labels, executable names, and Steam build numbers grant no authority.
[[nodiscard]] bool matches_verified_build(
    std::string_view digest, std::span<const VerifiedBuild> builds) noexcept;

// Deliberately empty until actual game safety evidence approves an executable.
// There is no configuration, environment, or signature-only override.
[[nodiscard]] std::span<const VerifiedBuild> approved_builds() noexcept;
[[nodiscard]] bool is_verified_build(std::string_view digest) noexcept;

}  // namespace takeover

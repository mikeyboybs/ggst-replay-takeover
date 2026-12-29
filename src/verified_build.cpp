#include "takeover/verified_build.hpp"

namespace takeover {
namespace {

bool canonical_digest(std::string_view digest) noexcept {
    if (digest.size() != 64) return false;
    for (const char character : digest) {
        if (!((character >= '0' && character <= '9') ||
              (character >= 'a' && character <= 'f'))) return false;
    }
    return true;
}

}  // namespace

bool matches_verified_build(
    std::string_view digest, std::span<const VerifiedBuild> builds) noexcept {
    if (!canonical_digest(digest)) return false;
    for (const auto& build : builds) {
        if (canonical_digest(build.sha256) && digest == build.sha256) return true;
    }
    return false;
}

std::span<const VerifiedBuild> approved_builds() noexcept {
    // No executable has been validated against the required live-match exclusion.
    return {};
}

bool is_verified_build(std::string_view digest) noexcept {
    return matches_verified_build(digest, approved_builds());
}

std::optional<VerifiedBuild> verified_build_for(std::string_view digest) noexcept {
    if (!canonical_digest(digest)) return std::nullopt;
    for (const auto& build : approved_builds())
        if (canonical_digest(build.sha256) && digest == build.sha256) return build;
    return std::nullopt;
}

}  // namespace takeover

#include "takeover/verified_build.hpp"

#include <array>
#include <iostream>
#include <string>
#include <string_view>

namespace {

int failures{};

void check(bool condition, std::string_view label) {
    if (!condition) {
        std::cerr << "FAIL: " << label << '\n';
        ++failures;
    }
}

constexpr std::string_view fixture_digest =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
constexpr std::string_view other_digest =
    "1123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

void exact_match_cases() {
    using takeover::matches_verified_build;
    constexpr std::array catalog{takeover::VerifiedBuild{fixture_digest, "synthetic fixture"}};
    check(matches_verified_build(fixture_digest, catalog), "accept exact canonical fixture digest");
    check(!matches_verified_build(other_digest, catalog), "reject a different canonical executable digest");
    check(!matches_verified_build(fixture_digest, {}), "empty catalog grants no authority");
    constexpr std::array multiple{
        takeover::VerifiedBuild{other_digest, "first fixture"},
        takeover::VerifiedBuild{fixture_digest, "second fixture"}};
    check(matches_verified_build(fixture_digest, multiple), "find an exact digest beyond the first entry");
    constexpr std::array label_only{
        takeover::VerifiedBuild{other_digest, fixture_digest}};
    check(!matches_verified_build(fixture_digest, label_only), "profile text cannot substitute for executable identity");
}

void malformed_cases() {
    using takeover::matches_verified_build;
    constexpr std::array catalog{takeover::VerifiedBuild{fixture_digest, "synthetic fixture"}};
    std::array invalid{
        std::string{},
        std::string(fixture_digest.substr(1)),
        std::string(fixture_digest) + "0",
        std::string(" ") + std::string(fixture_digest),
        std::string(fixture_digest) + "\n",
        std::string("sha256:") + std::string(fixture_digest),
        std::string("GGST-Win64-Shipping.exe"),
        std::string("27060441")};
    for (const auto& value : invalid)
        check(!matches_verified_build(value, catalog), "reject malformed identity or non-hash identifier");

    auto uppercase = std::string(fixture_digest);
    uppercase[10] = 'A';
    check(!matches_verified_build(uppercase, catalog), "reject uppercase digest rather than normalizing it");
    constexpr std::string_view uppercase_literal =
        "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF";
    constexpr std::array malformed_catalog{
        takeover::VerifiedBuild{uppercase_literal, "invalid uppercase fixture"}};
    check(!matches_verified_build(uppercase_literal, malformed_catalog), "exact equality does not admit malformed catalog hashes");
    check(!matches_verified_build(fixture_digest, malformed_catalog), "malformed catalog digest cannot match canonical input");

    for (const char replacement : {'g', '/', ' ', '\n', '\0', static_cast<char>(0xFF)}) {
        auto value = std::string(fixture_digest);
        value[30] = replacement;
        const std::array invalid_catalog{takeover::VerifiedBuild{value, "invalid fixture"}};
        check(!matches_verified_build(value, invalid_catalog), "reject invalid characters even on an exact catalog match");
        check(!matches_verified_build(value, catalog), "reject invalid character in input");
    }
}

void production_lock_cases() {
    check(takeover::approved_builds().empty(), "production catalog remains empty pending actual safety evidence");
    check(!takeover::is_verified_build(fixture_digest), "production gate rejects synthetic fixture");
    check(!takeover::is_verified_build(other_digest), "production gate rejects another well-formed digest");
    check(!takeover::is_verified_build(""), "production gate rejects missing executable hash");
    check(!takeover::is_verified_build("27060441"), "Steam build number cannot unlock the production gate");
    check(!takeover::verified_build_for(fixture_digest), "native profile lookup cannot authorize a synthetic executable");
    check(!takeover::verified_build_for(other_digest), "native profile lookup remains closed for any unknown hash");
    check(!takeover::verified_build_for(""), "missing digest cannot supply controller assignment metadata");
    check(!takeover::verified_build_for("27060441"), "build label cannot supply controller assignment metadata");
}

}  // namespace

int main() {
    exact_match_cases();
    malformed_cases();
    production_lock_cases();
    if (failures != 0) return 1;
    std::cout << "Verified executable identity and empty production catalog cases passed\n";
    return 0;
}

#include "takeover/pattern.hpp"
#include "../native/profile.hpp"

#include <cstdlib>
#include <iostream>
#include <span>
#include <vector>

int main() {
    // Historical SaveBackup prologues collide with the newer build. Activation
    // must depend on the actual slot stride, not just the shared prologue.
    const auto signature = takeover::parse_pattern(profile::save);
    std::vector<std::byte> current;
    for (const int byte : signature) {
        if (byte < 0) return EXIT_FAILURE;
        current.push_back(static_cast<std::byte>(byte));
    }
    const auto expect = [](bool value, const char* message) {
        if (!value) { std::cerr << message << '\n'; std::exit(EXIT_FAILURE); }
    };
    expect(takeover::unique_match(current, signature) == 0, "Current save fixture must match");
    const auto stride_offset = std::size_t{0x1F};
    const auto decoded = std::to_integer<unsigned>(current[stride_offset]) |
                         std::to_integer<unsigned>(current[stride_offset + 1]) << 8;
    expect(decoded == profile::backup_stride, "Snapshot storage must match the IMUL stride");
    auto legacy = current;
    legacy[stride_offset] = std::byte{0x40}; // GGST 2.00 used 0x8740.
    expect(!takeover::unique_match(legacy, signature), "Legacy rollback layout must be rejected");
    auto future = current;
    future[stride_offset] = std::byte{0x80};
    expect(!takeover::unique_match(future, signature), "Changed slot layout must be rejected");
    const auto old_prologue = takeover::parse_pattern("48 89 74 24 ? 57 48 83 EC ? 8B 41 ? 48 8B F9 FF C0");
    expect(takeover::unique_match(legacy, old_prologue) == 0, "Fixture must reproduce historical signature collision");
    std::cout << "Profile compatibility regression checks passed\n";
}

#include "takeover/pattern.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, std::string_view label) {
    if (!condition) {
        std::cerr << "FAIL: " << label << '\n';
        ++failures;
    }
}

template <typename Function>
void rejects(Function function, std::string_view label) {
    try {
        function();
        check(false, label);
    } catch (const std::invalid_argument&) {
        // Expected rejection.
    }
}

std::vector<std::byte> bytes(std::initializer_list<unsigned int> values) {
    std::vector<std::byte> result;
    for (const auto value : values) result.push_back(static_cast<std::byte>(value));
    return result;
}

void parser_cases() {
    using takeover::parse_pattern;
    check(parse_pattern("48 8b ?? ? 00 fF") == takeover::Pattern({0x48, 0x8B, -1, -1, 0, 255}),
          "parse mixed case bytes and both wildcard spellings");
    check(parse_pattern("\tAA\nBB\r\nCC \v\f") == takeover::Pattern({0xAA, 0xBB, 0xCC}),
          "parse whitespace delimiters");
    for (const auto text : {"", " \t\r\n", "4", "488B", "0x48", "GG", "?F", "F?", "???", "48,8B", "-1", "100"}) {
        rejects([text] { static_cast<void>(parse_pattern(text)); }, "reject malformed pattern");
    }
    const std::string_view embedded_null("AA\0BB", 5);
    rejects([embedded_null] { static_cast<void>(parse_pattern(embedded_null)); }, "reject embedded null");
}

void matching_cases() {
    using takeover::parse_pattern;
    using takeover::unique_match;
    const auto image = bytes({0x00, 0x48, 0x8B, 0xFE, 0x90, 0x00});
    check(unique_match(image, parse_pattern("48 8B ? 90")) == 1, "find unique wildcard match");
    check(unique_match(image, parse_pattern("00 48")) == 0, "find match at zero offset");
    check(unique_match(image, parse_pattern("90 00")) == 4, "find match at last possible offset");
    check(unique_match(image, parse_pattern("00 48 8B FE 90 00")) == 0, "whole image match");
    check(!unique_match(image, parse_pattern("00")), "reject multiple matches");
    check(!unique_match(image, parse_pattern("CC")), "report no match");
    check(!unique_match(image, parse_pattern("00 00 00 00 00 00 00")), "pattern longer than image");
    check(!unique_match({}, parse_pattern("00")), "empty image has no match");
    check(!unique_match(bytes({0xAA, 0xAA, 0xAA}), parse_pattern("AA AA")), "overlapping matches are ambiguous");
    check(!unique_match(bytes({0x01, 0x02}), parse_pattern("?")), "wildcard alone can be ambiguous");
    check(unique_match(bytes({0xFF}), parse_pattern("?")) == 0, "wildcard alone can be unique");
    rejects([&image] { static_cast<void>(unique_match(image, {})); }, "reject empty scan pattern");
    rejects([&image] { static_cast<void>(unique_match(image, takeover::Pattern{-2})); }, "reject invalid negative element");
    rejects([&image] { static_cast<void>(unique_match(image, takeover::Pattern{256})); }, "reject out of range element");
}

void relative_cases() {
    using takeover::resolve_relative32;
    std::array<std::byte, 16> image{};
    const auto set_displacement = [&image](std::uint32_t encoded) {
        for (std::size_t i = 0; i < 4; ++i) image[1 + i] = static_cast<std::byte>((encoded >> (8U * i)) & 255U);
    };

    set_displacement(4);
    check(resolve_relative32(image, 1, 5) == 9, "positive call displacement");
    set_displacement(0xFFFFFFFBU);  // -5
    check(resolve_relative32(image, 1, 5) == 0, "negative call displacement reaching zero");
    set_displacement(0xFFFFFFFFU);  // -1
    check(resolve_relative32(image, 1, 16) == 15, "negative reference from end of image");
    set_displacement(10);
    check(resolve_relative32(image, 1, 5) == 15, "positive reference to last byte");
    set_displacement(0);
    check(resolve_relative32(image, 1, 5) == 5, "zero displacement within image");
    check(!resolve_relative32(image, 1, 16), "reject one past image even for zero displacement");
    set_displacement(11);
    check(!resolve_relative32(image, 1, 5), "reject positive target one past image");
    set_displacement(0xFFFFFFFAU);  // -6
    check(!resolve_relative32(image, 1, 5), "reject negative target before image");
    set_displacement(0x80000000U);
    check(!resolve_relative32(image, 1, 5), "INT32_MIN does not wrap into image");
    set_displacement(0x7FFFFFFFU);
    check(!resolve_relative32(image, 1, 5), "INT32_MAX does not wrap into image");
    set_displacement(0x00000100U);
    check(!resolve_relative32(image, 1, 5), "decode displacement as little endian");

    check(!resolve_relative32(image, 13, 5), "reject truncated rel32");
    check(!resolve_relative32(image, 16, 5), "reject rel32 at end");
    check(!resolve_relative32(image, 17, 5), "reject rel32 after end");
    check(!resolve_relative32(image, 1, 17), "reject instruction end after image");
    check(!resolve_relative32(image, std::numeric_limits<std::size_t>::max(), 5), "reject huge displacement offset without overflow");
    check(!resolve_relative32(image, 1, std::numeric_limits<std::size_t>::max()), "reject huge base without overflow");
    check(!resolve_relative32({}, 0, 0), "reject empty image");
}

}  // namespace

int main() {
    parser_cases();
    matching_cases();
    relative_cases();
    if (failures != 0) return 1;
    std::cout << "Pattern parser, unique scanner, and signed rel32 cases passed\n";
    return 0;
}

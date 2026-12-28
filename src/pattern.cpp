#include "takeover/pattern.hpp"

#include <cctype>
#include <cstdint>
#include <stdexcept>

namespace takeover {
namespace {

bool is_space(char value) noexcept {
    return std::isspace(static_cast<unsigned char>(value)) != 0;
}

int hex_digit(char value) noexcept {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

}  // namespace

Pattern parse_pattern(std::string_view text) {
    Pattern result;
    std::size_t cursor = 0;
    while (cursor < text.size()) {
        while (cursor < text.size() && is_space(text[cursor])) ++cursor;
        if (cursor == text.size()) break;

        const auto start = cursor;
        while (cursor < text.size() && !is_space(text[cursor])) ++cursor;
        const auto token = text.substr(start, cursor - start);
        if (token == "?" || token == "??") {
            result.push_back(-1);
            continue;
        }
        if (token.size() != 2) {
            throw std::invalid_argument("Pattern tokens must be hex bytes or wildcards");
        }
        const int high = hex_digit(token[0]);
        const int low = hex_digit(token[1]);
        if (high < 0 || low < 0) {
            throw std::invalid_argument("Pattern contains an invalid hexadecimal byte");
        }
        result.push_back(high * 16 + low);
    }
    if (result.empty()) throw std::invalid_argument("Pattern must not be empty");
    return result;
}

std::optional<std::size_t> unique_match(
    std::span<const std::byte> image, std::span<const int> pattern) {
    if (pattern.empty()) throw std::invalid_argument("Pattern must not be empty");
    for (const auto value : pattern) {
        if (value < -1 || value > 255) {
            throw std::invalid_argument("Pattern element must be a byte or -1");
        }
    }
    if (pattern.size() > image.size()) return std::nullopt;

    std::optional<std::size_t> result;
    const auto last = image.size() - pattern.size();
    for (std::size_t start = 0; start <= last; ++start) {
        bool matches = true;
        for (std::size_t i = 0; i < pattern.size(); ++i) {
            if (pattern[i] != -1 && pattern[i] != std::to_integer<int>(image[start + i])) {
                matches = false;
                break;
            }
        }
        if (!matches) continue;
        if (result.has_value()) return std::nullopt;
        result = start;
    }
    return result;
}

std::optional<std::size_t> resolve_relative32(
    std::span<const std::byte> image,
    std::size_t displacement_offset,
    std::size_t instruction_end) noexcept {
    if (instruction_end > image.size() || displacement_offset > image.size() ||
        image.size() - displacement_offset < sizeof(std::uint32_t)) {
        return std::nullopt;
    }

    std::uint32_t encoded = 0;
    for (std::size_t i = 0; i < sizeof(encoded); ++i) {
        encoded |= std::to_integer<std::uint32_t>(image[displacement_offset + i]) << (8U * i);
    }
    if ((encoded & 0x80000000U) == 0) {
        // Use subtraction so even an image near SIZE_MAX cannot overflow.
        const auto distance = static_cast<std::size_t>(encoded);
        if (distance >= image.size() - instruction_end) return std::nullopt;
        return instruction_end + distance;
    }

    // Decode the magnitude without an implementation-defined unsigned-to-signed
    // conversion or negating INT32_MIN.
    const auto distance = static_cast<std::size_t>(0x100000000ULL - encoded);
    if (distance > instruction_end) return std::nullopt;
    return instruction_end - distance;
}

}  // namespace takeover

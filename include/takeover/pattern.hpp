#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace takeover {

// Each element is a byte (0..255), or -1 for a wildcard.
using Pattern = std::vector<int>;

// Accepts whitespace-separated two-digit hexadecimal bytes and ? or ??.
// Throws std::invalid_argument for an empty or malformed pattern.
[[nodiscard]] Pattern parse_pattern(std::string_view text);

// Returns a byte offset only when exactly one match exists, including overlaps.
// Throws std::invalid_argument for an empty pattern or invalid element.
[[nodiscard]] std::optional<std::size_t> unique_match(
    std::span<const std::byte> image, std::span<const int> pattern);

// Reads a little-endian signed rel32 at displacement_offset and adds it to
// instruction_end. Both offsets are relative to image, not process addresses.
// Returns nullopt for a truncated displacement, invalid base, or target outside
// the image. instruction_end may equal image.size() for a backwards reference.
[[nodiscard]] std::optional<std::size_t> resolve_relative32(
    std::span<const std::byte> image,
    std::size_t displacement_offset,
    std::size_t instruction_end) noexcept;

}  // namespace takeover

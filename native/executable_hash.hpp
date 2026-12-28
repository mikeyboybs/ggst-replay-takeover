#pragma once

#include <optional>
#include <string>

namespace takeover {

// Hashes the on-disk executable identified by the running main module. Failure
// to resolve, open, read, hash, or close a resource returns no identity.
[[nodiscard]] std::optional<std::string> hash_running_executable() noexcept;

}  // namespace takeover

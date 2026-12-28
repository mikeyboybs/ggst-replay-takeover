#include <windows.h>
#include <bcrypt.h>

#include "executable_hash.hpp"

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace takeover {
namespace {

struct File {
    HANDLE value{INVALID_HANDLE_VALUE};
    File() = default;
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File() { static_cast<void>(close()); }
    bool close() noexcept {
        const auto previous = std::exchange(value, INVALID_HANDLE_VALUE);
        return previous == INVALID_HANDLE_VALUE || CloseHandle(previous) != FALSE;
    }
};

struct Algorithm {
    BCRYPT_ALG_HANDLE value{};
    Algorithm() = default;
    Algorithm(const Algorithm&) = delete;
    Algorithm& operator=(const Algorithm&) = delete;
    ~Algorithm() { static_cast<void>(close()); }
    bool close() noexcept {
        const auto previous = std::exchange(value, nullptr);
        return previous == nullptr || BCryptCloseAlgorithmProvider(previous, 0) >= 0;
    }
};

struct Hash {
    BCRYPT_HASH_HANDLE value{};
    Hash() = default;
    Hash(const Hash&) = delete;
    Hash& operator=(const Hash&) = delete;
    ~Hash() { static_cast<void>(close()); }
    bool close() noexcept {
        const auto previous = std::exchange(value, nullptr);
        return previous == nullptr || BCryptDestroyHash(previous) >= 0;
    }
};

std::optional<std::wstring> executable_path() {
    constexpr std::size_t maximum_path = 32768;
    std::vector<wchar_t> path(512);
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0) return std::nullopt;
        if (length < path.size()) return std::wstring(path.data(), length);
        if (path.size() >= maximum_path) return std::nullopt;
        path.resize(path.size() * 2);
    }
}

bool property(BCRYPT_ALG_HANDLE algorithm, LPCWSTR name, ULONG& result) noexcept {
    ULONG actual{};
    return BCryptGetProperty(algorithm, name, reinterpret_cast<PUCHAR>(&result),
                             sizeof(result), &actual, 0) >= 0 && actual == sizeof(result);
}

}  // namespace

std::optional<std::string> hash_running_executable() noexcept {
    try {
        const auto path = executable_path();
        if (!path) return std::nullopt;
        File file;
        file.value = CreateFileW(path->c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file.value == INVALID_HANDLE_VALUE) return std::nullopt;

        Algorithm algorithm;
        if (BCryptOpenAlgorithmProvider(&algorithm.value, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
            return std::nullopt;
        ULONG object_length{}, digest_length{};
        if (!property(algorithm.value, BCRYPT_OBJECT_LENGTH, object_length) || object_length == 0 ||
            !property(algorithm.value, BCRYPT_HASH_LENGTH, digest_length) || digest_length != 32)
            return std::nullopt;
        std::vector<unsigned char> object(object_length);
        Hash hash;
        if (BCryptCreateHash(algorithm.value, &hash.value, object.data(), object_length, nullptr, 0, 0) < 0)
            return std::nullopt;

        std::array<unsigned char, 64 * 1024> chunk{};
        for (;;) {
            DWORD received{};
            if (!ReadFile(file.value, chunk.data(), static_cast<DWORD>(chunk.size()), &received, nullptr))
                return std::nullopt;
            if (received == 0) break;
            if (received > chunk.size() || BCryptHashData(hash.value, chunk.data(), received, 0) < 0)
                return std::nullopt;
        }
        std::array<unsigned char, 32> digest{};
        if (BCryptFinishHash(hash.value, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0)
            return std::nullopt;

        // Resource operation failures cannot return an approved identity either.
        if (!hash.close() || !algorithm.close() || !file.close()) return std::nullopt;
        constexpr char hexadecimal[] = "0123456789abcdef";
        std::string result;
        result.reserve(64);
        for (const auto value : digest) {
            result.push_back(hexadecimal[value >> 4]);
            result.push_back(hexadecimal[value & 15]);
        }
        return result;
    } catch (...) {
        return std::nullopt;
    }
}

}  // namespace takeover

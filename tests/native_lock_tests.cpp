#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

// An actual Windows process with the expected GGST filename loads the actual
// ASI. It has no approved digest and must return before scanning or hooking.
// Enable=1 and unknown override-like INI keys must not bypass that lock.
int main(int argc, char** argv) {
    if (argc != 2) return 1;
    std::filesystem::path directory;
    HMODULE plugin{};
    try {
        directory = std::filesystem::temp_directory_path() /
            (L"GGSTReplayTakeover-lock-test-" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::create_directory(directory);
        const auto dll = directory / L"GGSTReplayTakeover.asi";
        std::filesystem::copy_file(argv[1], dll);
        {
            std::ofstream ini(directory / L"GGSTReplayTakeover.ini");
            ini << "[General]\nEnable=1\nAllowLiveMatches=1\n[Compatibility]\nBypassVerification=1\n";
            if (!ini) throw std::runtime_error("Cannot write test INI");
        }
        plugin = LoadLibraryW(dll.c_str());
        if (!plugin) throw std::runtime_error("Actual ASI failed to load");
        const auto initialize = reinterpret_cast<void (*)()>(GetProcAddress(plugin, "InitializeASI"));
        if (!initialize) throw std::runtime_error("InitializeASI export missing");
        initialize();
        initialize(); // Repeated loader callback must not activate anything.
        std::ifstream log(directory / L"GGSTReplayTakeover.log");
        const std::string text{std::istreambuf_iterator<char>(log), std::istreambuf_iterator<char>()};
        log.close();
        if (text.find("Native runtime locked:") == std::string::npos ||
            text.find("SHA256=unavailable") != std::string::npos ||
            text.find("Resolved ") != std::string::npos ||
            text.find("Hooks installed") != std::string::npos)
            throw std::runtime_error("Unapproved executable did not stay locked before discovery");
        if (!FreeLibrary(plugin)) throw std::runtime_error("Cannot unload inactive ASI");
        plugin = nullptr;
        std::filesystem::remove_all(directory);
        std::cout << "Actual ASI rejected unapproved executable despite Enable=1; no discovery/hooks\n";
        return 0;
    } catch (const std::exception& error) {
        if (plugin) FreeLibrary(plugin);
        if (!directory.empty()) std::filesystem::remove_all(directory);
        std::cerr << error.what() << '\n';
        return 1;
    }
}

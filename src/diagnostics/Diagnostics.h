#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace nc {
struct ModDiagnostic;
struct ModManifest;
namespace diagnostics {
enum class Level { trace, debug, info, warn, error, fatal };
struct Options {
    std::filesystem::path root, helper;
    std::string backend, role;
    bool debug=false, trace=false, quiet=false, dump=false;
};
void start(Options options) noexcept;
void stop() noexcept;
bool enabled(Level level) noexcept;
bool tracing() noexcept;
bool debugging() noexcept;
bool dumping() noexcept;
struct CodeLocation {
    std::string_view file, function, excerpt;
    int line=0;
};
void log(Level level, std::string_view subsystem, std::string_view event,
         std::string_view message = {}, std::string_view mod = {}, std::string_view object = {},
         std::string_view code = {}, CodeLocation location = {}) noexcept;
void environment(std::string_view key,std::string_view value) noexcept;
void ready() noexcept;
void manifest(const ModManifest& mod, unsigned order) noexcept;
void modFailure(const ModDiagnostic& diagnostic,bool retired,bool notify) noexcept;
void conflict(std::string_view first,std::string_view second) noexcept;
void rejected(std::string_view subsystem,std::string_view operation,std::string_view owner,
              std::string_view reason,std::string_view detail={}, CodeLocation location={}) noexcept;
void engineFailure(std::string_view message,bool initialized,std::string_view code={}) noexcept;
std::string scrub(std::string_view s);
std::string excerpt(std::string_view source,int line);
}
}

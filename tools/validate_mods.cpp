#include "mods/ModRegistry.h"
#include "lua.hpp"
#include <iostream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace {
int validate(const std::filesystem::path& root) {
    const auto registry = nc::ModRegistry::load(root);
    std::size_t errors = registry.diagnostics.size();
    for (const auto& diagnostic : registry.diagnostics)
        std::cerr << "ERROR [" << diagnostic.modId << "] " << diagnostic.file << ": " << diagnostic.message << '\n';

    std::unique_ptr<lua_State, decltype(&lua_close)> lua(luaL_newstate(), lua_close);
    if (!lua) throw std::runtime_error("Could not initialize the Lua parser.");
    std::size_t scripts = 0;
    for (const auto& mod : registry.ordered) {
        std::cout << "INFO [" << mod.id << "] " << mod.name << " — " << mod.source << '\n';
        for (const auto& path : mod.files->files()) {
            if (nc::canonicalId(std::filesystem::u8path(path).extension().u8string()) != ".lua") continue;
            const auto name = mod.source + "/" + path;
            try {
                const auto data = mod.files->readBytes(path);
                if (data.size() > 64 * 1024) throw std::runtime_error("Lua script exceeds 64 KiB");
                const auto* code = data.empty() ? "" : reinterpret_cast<const char*>(data.data());
                if (luaL_loadbufferx(lua.get(), code, data.size(), ("@" + name).c_str(), "t") != LUA_OK) {
                    const std::string reason = lua_tostring(lua.get(), -1);
                    lua_pop(lua.get(), 1);
                    throw std::runtime_error(reason);
                }
                lua_pop(lua.get(), 1);
                ++scripts;
            } catch (const std::exception& e) {
                ++errors;
                std::cerr << "ERROR [" << mod.id << "] " << name << ": " << e.what() << '\n';
            }
        }
    }
    if (registry.ordered.empty() && errors == 0)
        std::cout << "WARNING: no mods discovered in " << root.u8string() << '\n';
    std::cout << "INFO: " << registry.ordered.size() << " packages, " << scripts << " Lua scripts, "
              << errors << " errors. Lua behavior requires an in-game check.\n";
    return errors ? 1 : 0;
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
#else
int main(int argc, char** argv) {
#endif
    if (argc != 2) {
        std::cerr << "Usage: NoContentValidateMods <mods-directory>\n";
        return 2;
    }
    try { return validate(argv[1]); }
    catch (const std::exception& e) {
        std::cerr << "FATAL: " << e.what() << '\n';
        return 2;
    }
}

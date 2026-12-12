#pragma once
#include "session/SessionStore.h"
#include <optional>
namespace nc {
void reportError(const char* title,const char* message);
inline const char* hudFont(bool monospace=false){
#ifdef _WIN32
    return monospace?"C:/Windows/Fonts/consolab.ttf":"C:/Windows/Fonts/arial.ttf";
#else
    const char* path=monospace?"/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf":"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
    return std::filesystem::is_regular_file(path)?path:""; // Embedded font remains a fallback.
#endif
}
// Marker makes a packaged build independent of source/build directory names.
inline std::filesystem::path packageRoot(std::filesystem::path directory) {
    for(int level=0;level<4&&!directory.empty();++level) {
        if(std::filesystem::is_regular_file(directory/"nocontent.portable"))return directory;
        const auto parent=directory.parent_path();if(parent==directory)break;directory=parent;
    }
    return {};
}
// Runs before the engine creates its graphics window. All UI stays on the main thread.
std::optional<Session> runLauncher(SessionStore& store,GameSettings& settings,
    const ModRegistry& catalog,const std::filesystem::path& modsPath,
    const std::filesystem::path& executable);
enum class PauseChoice { resume,menu,exit };
PauseChoice showPause(const GameSettings& settings,std::optional<PauseChoice> testChoice = {});
bool captureSessionPreview(const std::filesystem::path& file);
bool launchExecutable(const std::filesystem::path& executable,const std::string& sessionId = {},bool handoffTest=false);
bool focusLauncher(std::uint32_t processId);
void verifyLauncher(SessionStore& store,const ModRegistry& catalog,const std::filesystem::path& modsPath,const std::filesystem::path& executable,const std::filesystem::path& output);
std::filesystem::path backendExecutable(const std::filesystem::path& executable,const std::string& backend);
}

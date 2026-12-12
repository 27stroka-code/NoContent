#pragma once
#include "mods/ModRegistry.h"
#include "server/World.h"
#include "lighting/LightingProfile.h"
#include <filesystem>

namespace nc {
struct GraphicsPreset {
    const char* id;
    unsigned shadows;
    int gi, smoothing, lightRays;
    bool taa;
};
inline constexpr GraphicsPreset graphicsPresets[]{
    {"auto",4096,-1,0,0,true},
    {"modern",4096,-1,0,0,true},
    {"legacy",512,0,0,1,false},
    {"low",1024,1,0,4,false},
    {"medium",2048,2,1,8,true},
    {"high",4096,3,2,16,true},
    {"ultra",4096,4,3,32,true}
};
inline int graphicsPresetIndex(const std::string& id) {
    for(int i=0;i<int(sizeof(graphicsPresets)/sizeof(*graphicsPresets));++i)
        if(id==graphicsPresets[i].id)return i;
    return -1;
}
inline constexpr int frameLimits[]{0,30,45,60,75,90,120,144,165,180,240,300,360};
inline constexpr int renderScales[]{50,60,67,75,80,90,100};
inline constexpr int shadowResolutions[]{0,512,1024,2048,4096};
struct PerformanceSettings {
    int renderDistanceChunks=-1;
    int renderScale=100;
    int frameLimit=0;
    int shadowResolution=0;
    int reflections=-1;
    bool showFps=false;
};
struct GameSettings {
    PerformanceSettings performance;
    std::string graphicsPreset="auto";
    int worldGI=2; // Off / Low / Medium / High / Ultra
    bool taa=true; // Native temporal AA; disabled in Legacy.
    bool supersampling=true;
    int giSmoothing=2; // Off / Low / Medium / High
    int giLightRays=16; // Per light, per GI shading point; preview is adaptive.
    std::string giExecution="cpu"; // cpu / gpu_rt
    int volume=80, width=1920, height=1080;
    double sensitivity=1;
    bool vsync=true, fullscreen=true;
    std::string language="en", backend="gl";
    bool modAutoTranslate=true;
};
struct RoomOptions { double x=16, y=5, z=16; bool ceiling=true; int sunPreset=-1; }; // -1 unassigned, 0 dawn, 1 noon, 2 early sunset
struct PlayerSave { Position position{0,.95,2.4}; double yaw=3.14159265,pitch=0; bool crouched=false; };
struct Session {
    std::string id,name,worldType="standard",worldPreset,updated;
    RoomOptions room;
    std::vector<std::string> mods;
    int autosaveMinutes=5;
    bool hasSnapshot=false;
    PlayerSave player;
    std::vector<EntityMetadata> entities;
    SessionModOptions modOptions;
    lighting::LightingSave lighting;
    physics::Save physics;
};
struct ModProfile {bool configured=false;std::vector<std::string> enabled;SessionModOptions options;};
struct WorldPreset {
    std::string id,title,owner;
    RoomOptions room;
    std::vector<SpawnRequest> objects;
};
class SessionStore {
public:
    explicit SessionStore(std::filesystem::path root);
    const std::filesystem::path& root() const { return root_; }
    GameSettings settings() const;
    void saveSettings(const GameSettings& settings) const;
    ModProfile modProfile() const;
    void saveModProfile(const ModProfile& profile) const;
    std::vector<Session> list(std::vector<std::string>* warnings=nullptr) const;
    Session read(const std::string& id) const;
    void save(Session& session) const;
    void erase(const std::string& id) const;
    bool inUse(const std::string& id) const;
    std::filesystem::path directory(const std::string& id) const;
    static std::filesystem::path defaultRoot();
    static std::filesystem::path logPath(const char* name,const std::filesystem::path& fallback=".") {
        auto directory=defaultRoot()/"logs";
        std::error_code error;
        std::filesystem::create_directories(directory,error);
        return (error?fallback:directory)/name;
    }
    static void validate(const Session& session);
    static std::string lightingAuthority(const Session& session);
    static std::vector<std::string> resolveMods(const ModRegistry& catalog,const std::vector<std::string>& selected);
    static std::vector<WorldPreset> presets(const ModRegistry& catalog,std::vector<std::string>& warnings);
private:
    std::filesystem::path root_;
};
}

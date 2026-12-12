#pragma once
#include "LightRegistry.h"

namespace nc::lighting {
// A lighting-only legacy overlay. It never creates/removes geometry, opens a roof,
// changes the fixed time of day, changes user GI quality or claims photometric units.
struct Profile {
    float ambient=.08f;
    gi::Vec ambientColor{.8f,.86f,.94f};
    bool fog=false;
    gi::Vec fogColor{.82f,.78f,.57f};
    float fogStart=8,fogEnd=24;
    float sunIntensity=1;
    gi::Vec sunColor{1,1,1}; // Linear RGB multiplier of the map's existing sunlight.
    bool hdr=false; // Explicit experimental linear HDR display pipeline; legacy by default.
    float exposure=1; // Manual multiplier, not EV100 or automatic exposure.
};
bool validProfile(const Profile&);
struct OwnedProfile {std::string owner;Profile properties;};
struct SavedLight {std::string owner,name;LightDesc properties;};
struct LightingSave {
    // For standard/custom rooms: explicit nomination. Mod maps derive authority
    // from world_preset, so a save cannot nominate a competing object mod there.
    std::string authority;
    std::vector<SavedLight> lights;
    std::optional<OwnedProfile> profile;
};
bool validLightingSave(const LightingSave&);
struct ProfileStatus {std::string authority;std::optional<OwnedProfile> profile;bool hdrActive=false;};
}

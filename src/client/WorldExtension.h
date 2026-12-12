#pragma once
#include "server/PrefabRegistry.h"
#include <array>
#include <cstddef>
#include <vector>
#include <string>
#include <optional>
#include <cstdint>
namespace nc {
inline constexpr std::size_t worldRegionLimit = 128;
// Value-only API v1. No renderer/physics pointers cross the mod boundary.
struct RegionInstance {std::string prefab;Position position;std::array<double,4> rotation{1,0,0,0};double scale=1;Position axisScale{1,1,1};};
struct ScatterBand {double radius=0, fraction=0;};
struct ScatterFalloff {
    Position focus;
    double transition=2;
    std::vector<ScatterBand> bands;
};
// Height samples are row-major along X, in metres; grid triangles are shared
// by the renderer and collider. Scatter density is tufts per square metre.
struct RegionSurface {
    Position origin;
    unsigned columns=0, rows=0;
    double step=4, repeat=6, scatterDensity=0, groundCoverDensity=0;
    double scatterBladeDepth=0;
    std::uint32_t seed=0;
    std::string texture, scatterTexture;
    std::vector<double> heights;
    std::optional<ScatterFalloff> scatterFalloff;
    bool collision=true, castShadows=true, scatterShadows=false;
};
struct StaticRegion {std::string id;std::vector<RegionInstance> instances;std::vector<ColliderPart> boxes;std::vector<std::array<Position,3>> triangles;std::optional<RegionSurface> surface;};
struct WorldEnvironment {bool replaceRoom=true;Position fogColor{.82,.78,.57};double fogStart=8,fogEnd=24,ambient=.35;bool sky=false;int sunPreset=1;
    // Opt-in large-world presentation. Zero preserves legacy room behaviour.
    double viewDistance=0, shadowFollowRadius=0;
    bool sunFillFalloff=true, clouds=false, meshLod=false;
    std::optional<double> sunFillMinimum;
    Position coordinateOrigin;
    // Opt-in experimental diffuse GI volume; existing environments stay legacy.
    bool worldGI=false;Position giMin{-8,0,-8},giMax{8,5,8};
};
bool validRegion(const StaticRegion& region);
bool validEnvironment(const WorldEnvironment& environment);
}

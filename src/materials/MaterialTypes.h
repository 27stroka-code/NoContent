#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace nc {
class ModFileSystem;
// One visual contract shared by Materials Lib and the existing surface SDK.
struct SurfaceVariant { std::string file, baseline; };
struct SurfaceMaterial {
    std::array<float,3> color{1,1,1}, emission{0,0,0}; // linear RGB; emission is radiance after strength
    float metallic=0, roughness=.85f, opacity=1, alphaCutoff=.5f;
    std::string alphaMode="opaque";
    bool doubleSided=false;
    std::string baseColorTexture, normalTexture, emissionTexture, metallicRoughnessTexture, occlusionTexture;
    std::string package, diagnostic, resource;
    std::map<std::string,SurfaceVariant> variants;
};
namespace materials {
inline constexpr int apiVersion=0; // Experimental until the complete integration is stabilized.
struct Physical {
    double density=2400, friction=.65, restitution=.05, hardness=.8, fractureResistance=.8;
    bool breakable=false;
    std::string fractureGroup="solid";
    std::map<std::string,double> mechanics; // Optional SI values; absence is distinct from zero.
};
struct Definition {
    std::string id, owner;
    unsigned version=1;
    std::uint64_t revision=0;
    Physical physics;
    SurfaceMaterial visual;
    std::map<std::string,std::string> metadata;
    std::shared_ptr<const ModFileSystem> files;
};
// Sparse overrides: changing one property does not duplicate the definition.
struct Overrides {
    std::optional<double> density, mass, friction, restitution;
    std::optional<std::array<float,3>> color, emission;
    std::optional<float> metallic, roughness, opacity;
};
struct Instance {
    std::string id;
    Overrides overrides;
};
bool validId(const std::string&);
const char* validate(const Definition&);
const char* validate(const Overrides&);
double combineFriction(double a,double b);
double combineRestitution(double a,double b);
}
}

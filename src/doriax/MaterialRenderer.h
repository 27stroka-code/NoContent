#pragma once
#include "materials/MaterialTypes.h"
#include "texture/Material.h"
#include "object/Mesh.h"
#include <set>
#include <vector>
namespace nc {
class ShaderSDK;
class MaterialRenderer {
public:
    void apply(doriax::Mesh&,const materials::Definition&,std::uint64_t serial,const std::array<double,3>& tint,ShaderSDK&);
    void restore(doriax::Mesh&);
    void retain(const std::set<doriax::Entity>&);
private:
    struct Saved {
        std::vector<doriax::Material> materials;std::vector<bool> culling;std::vector<std::uint32_t> flags;std::string shader,appliedShader;
        std::uint64_t serial=~std::uint64_t(0);std::array<double,3> tint{};doriax::Material applied;
    };
    std::map<doriax::Entity,Saved> saved_;
    // Immutable mod resources, decoded once per session, via Doriax Texture/TexturePool.
    std::map<std::string,doriax::Texture> textures_;
    doriax::Texture texture(const std::shared_ptr<const ModFileSystem>&,const std::string&);
};
}

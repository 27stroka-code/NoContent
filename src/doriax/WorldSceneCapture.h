#pragma once
#include "MeshSceneReader.h"
#include "lighting/SceneContract.h"
#include <functional>
#include <map>
#include <set>
#include <tuple>

namespace doriax { class Texture; }
namespace nc {
// Main-thread adapter for authorized world meshes only. Camera/frustum culling
// does not enter the visual scene contract; viewmodels/particles/UI are excluded
// by the caller's root list, not by walking every entity in the renderer.
class WorldSceneCapture {
public:
    using TextureReader=std::function<std::shared_ptr<const gi::Texture>(doriax::Texture&,bool,doriax::Entity)>;
    struct Issue {doriax::Entity entity;unsigned submesh;std::string code;};
    lighting::Commit capture(doriax::Scene&,const std::vector<doriax::Entity>&,const TextureReader&,
                             const std::vector<doriax::Entity>& immutableMeshes={});
    const std::vector<Issue>& issues()const{return issues_;}
private:
    struct Cached {std::uint64_t id=0;lighting::InstanceKey key;};
    using Source=std::tuple<doriax::Entity,unsigned,std::size_t>;
    std::map<Source,Cached> cache_;
    std::map<Source,MeshReadResult> geometryCache_;
    lighting::SceneRegistry registry_;
    std::uint64_t nextId_=1;
    std::vector<Issue> issues_;
};
}

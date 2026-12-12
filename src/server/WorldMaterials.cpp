#include "World.h"
#include <cmath>

namespace nc {
namespace {
bool samePhysics(const PhysicsProperties&a,const PhysicsProperties&b){return a.mass==b.mass&&a.density==b.density&&a.friction==b.friction&&a.restitution==b.restitution;}
}
const char* World::resolveMaterial(EntityMetadata&e,const materials::Registry& registry)const{
    if(!e.material.id.empty()&&!materials::validId(e.material.id))return "invalid_material_id";
    if(auto error=materials::validate(e.material.overrides))return error;
    e.physics=prefabs_.find(e.prefabId)->physics;
    if(e.sheet){
        auto geometry=physics::sheet::extrude(*e.sheet,e.physics);
        if(!geometry)return "invalid_sheet_geometry";
        e.physics=std::move(*geometry);
        if(e.material.id.empty()){e.resolvedMaterial.reset();return nullptr;}
        e.resolvedMaterial=registry.resolve(e.material);
        e.resolvedMaterial->physics.density=e.physics.density;
        e.physics.friction=e.resolvedMaterial->physics.friction;
        e.physics.restitution=e.resolvedMaterial->physics.restitution;
        return nullptr;
    }
    if(e.material.id.empty()){e.resolvedMaterial.reset();return nullptr;}
    e.resolvedMaterial=registry.resolve(e.material);
    if(!e.physics.enabled)return nullptr;
    const auto&p=e.resolvedMaterial->physics;
    e.physics.density=p.density;e.physics.friction=p.friction;e.physics.restitution=p.restitution;
    e.physics.mass=e.material.overrides.mass.value_or(e.physics.volume*p.density);
    // Preserve shape-derived inertia by using the same effective density for all parts.
    if(!std::isfinite(e.physics.mass)||e.physics.mass<=0||e.physics.mass>1e10)return "material_mass_out_of_range";
    e.physics.density=e.physics.mass/e.physics.volume;
    e.resolvedMaterial->physics.density=e.physics.density;
    return nullptr;
}
const char* World::setMaterial(EntityId id,const materials::Instance& instance,const std::string&owner){
    auto at=entities_.find(id);if(at==entities_.end())return "unknown_entity";
    if(!owner.empty()&&at->second.owner!=owner)return "forbidden";
    auto next=at->second;next.material=instance;if(auto error=resolveMaterial(next,materials_))return error;
    if(physics_&&!samePhysics(next.physics,at->second.physics)){
        if(!physics_->supportsMaterialProperties())return "physics_materials_unavailable";
        if(!physics_->setMaterialProperties(id,next.physics))return "physics_material_update_failed";
    }
    next.materialSerial=++materialSerial_;at->second=std::move(next);return nullptr;
}
const char* World::publishMaterials(materials::Registry next){
    auto staged=entities_;
    for(auto&item:staged)if(!item.second.material.id.empty()){
        auto&entity=item.second;if(auto error=resolveMaterial(entity,next))return error;
        if(physics_&&!samePhysics(entity.physics,entities_.at(item.first).physics)&&!physics_->supportsMaterialProperties())return "physics_materials_unavailable";
    }
    for(auto&item:staged)if(!item.second.material.id.empty()){
        auto&entity=item.second;const auto&old=entities_.at(item.first);
        if(old.resolvedMaterial&&entity.resolvedMaterial&&old.resolvedMaterial->id==entity.resolvedMaterial->id&&old.resolvedMaterial->revision==entity.resolvedMaterial->revision)continue;
        if(physics_&&!samePhysics(entity.physics,old.physics)&&!physics_->setMaterialProperties(item.first,entity.physics))throw std::runtime_error("physics_material_update_failed");
        // Registry changes are rare; a serial keeps renderer invalidation independent
        // of body movement. Visual-only updates never touch the physics adapter.
        entity.materialSerial=++materialSerial_;
    }
    materials_=std::move(next);entities_=std::move(staged);return nullptr;
}
const char* World::registerMaterial(materials::Definition d,const std::string& owner,bool replace){auto next=materials_;if(auto error=next.put(std::move(d),owner,replace))return error;return publishMaterials(std::move(next));}
const char* World::removeMaterial(const std::string&id,const std::string&owner){auto next=materials_;if(auto error=next.remove(id,owner))return error;return publishMaterials(std::move(next));}
void World::removeMaterials(const std::string&owner){auto next=materials_;const auto revision=next.revision();next.removeOwner(owner);if(next.revision()!=revision)if(auto error=publishMaterials(std::move(next)))throw std::runtime_error(error);}
}

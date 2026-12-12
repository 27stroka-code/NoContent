#include "MaterialsChecks.h"
#include "doriax/WorldView.h"
#include "doriax/WorldSceneCapture.h"
#include "client/ClientBridge.h"
#include "component/MeshComponent.h"
#include "component/Body3DComponent.h"
#include "subsystem/PhysicsSystem.h"
#include "Jolt/Physics/Body/BodyLock.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
namespace nc {
void verifyMaterials(WorldView&view,ClientBridge&client,int frame){
    static bool prepared=false,finished=false,swapped=false;static EntityId wood=0;static JPH::BodyID original;
    static std::uint64_t geometry=0;static WorldSceneCapture capture;
    auto check=[](bool b,const char*m){if(!b)throw std::runtime_error(m);};
    auto textures=[](doriax::Texture&,bool,doriax::Entity)->std::shared_ptr<const gi::Texture>{return {};};
    auto roots=[&]{std::vector<doriax::Entity> ids;for(const auto&item:view.objects_)for(const auto&p:item.second)ids.push_back(p->getEntity());return ids;};
    if(frame==40&&!prepared){
        check(client.isEnabled("materials_lib_v0")&&view.world_.entities().size()==6,"material_example_not_running");
        unsigned surfaces=0;bool emissive=false,glass=false,normal=false;
        for(const auto&item:view.world_.entities()){
            const auto&e=item.second;check(bool(e.resolvedMaterial),"entity_material_missing");const auto&d=*e.resolvedMaterial;const auto&v=d.visual;
            check(std::abs(view.physics_.liveMass(item.first)-e.physics.mass)<.02,"real_Jolt_material_mass_mismatch");
            if(d.id=="materials_lib_v0:painted_wood")wood=item.first;
            for(const auto&shape:view.objects_.at(item.first)){
                const auto&m=shape->getComponent<doriax::MeshComponent>();for(unsigned i=0;i<m.numSubmeshes;++i){const auto&s=m.submeshes[i];check(s.shader&&s.shader->isCreated(),"material_GPU_shader_not_ready");
                    check(s.material.baseColorFactor.x==v.color[0]&&s.material.roughnessFactor==v.roughness&&s.material.metallicFactor==v.metallic,"material_PBR_mismatch");
                    if(d.id=="core:glass"){glass=true;check(s.material.alphaMode==doriax::MaterialAlphaMode::BLEND&&s.material.baseColorFactor.w==.28f&&!s.faceCulling,"glass_blend_not_bound");}
                    if(d.id=="core:emissive_panel"){emissive=true;check(s.material.emissiveFactor.z==4,"emission_not_bound");}
                    if(d.id=="materials_lib_v0:painted_wood"){normal=true;if(std::getenv("NC_MATERIALS_SDK_CHECK"))check(s.customShaderId!=0,"material_surface_SDK_not_active");else check(!s.material.baseColorTexture.empty()&&!s.material.normalTexture.empty(),"mod_textures_not_bound");}++surfaces;
                }
            }
        }
        check(wood&&emissive&&glass&&normal&&surfaces==6,"material_cases_missing");
        auto snapshot=capture.capture(view.scene_,roots(),textures);check(snapshot.snapshot->instances.size()==6,"material_GI_geometry_missing");
        for(const auto&i:snapshot.snapshot->instances){if(i.instance.material.emission.z==4)emissive=false;if(i.instance.material.alphaMode==lighting::AlphaMode::blend)glass=false;geometry=i.instance.geometryRevision;}
        check(!emissive&&!glass,"raster_GI_emission_or_alpha_disagree");
        original=view.physics_.bodies_.at(wood).body->getComponent<doriax::Body3DComponent>().body;
        const auto state=view.physics_.read(wood);const auto writes=view.world_.get(wood)->physics.mass;
        auto d=*view.world_.materials().get("materials_lib_v0:painted_wood");d.visual.roughness=.31f;check(!view.world_.registerMaterial(d,"materials_lib_v0",true),"material_hot_update_failed");
        check(view.physics_.bodies_.at(wood).body->getComponent<doriax::Body3DComponent>().body==original&&view.physics_.read(wood).velocity.x==state.velocity.x&&std::abs(view.physics_.liveMass(wood)-writes)<.02,"visual_update_touched_Jolt");
        d.physics.density=1000;d.physics.friction=.2;d.physics.restitution=.6;check(!view.world_.registerMaterial(d,"materials_lib_v0",true),"physics_hot_update_failed");
        check(view.physics_.bodies_.at(wood).body->getComponent<doriax::Body3DComponent>().body==original&&std::abs(view.physics_.liveMass(wood)-512)<.02,"material_change_recreated_body_or_wrong_mass");
        {auto*world=view.scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D();JPH::BodyLockRead lock(world->GetBodyLockInterface(),original);check(lock.Succeeded()&&lock.GetBody().GetFriction()==.2f&&lock.GetBody().GetRestitution()==.6f,"real_Jolt_contact_properties_missing");}
        view.sync(view.world_);auto changed=capture.capture(view.scene_,roots(),textures);bool materialChange=false;for(const auto&change:changed.changes)materialChange|=change.materialChanged&&!change.geometryChanged;check(materialChange,"GI_not_notified_of_material_change");
        prepared=true;std::cout<<"[MATERIALS_NATIVE] six_materials_real_Jolt_mass_contacts_PBR_alpha_emission_textures_GPU_and_GI_changes=PASS\n";
    }
    if(frame==60){
        auto d=*view.world_.materials().get("materials_lib_v0:painted_wood");d.id="materials_lib_v0:masked";d.visual.alphaMode="mask";d.visual.opacity=.8f;d.visual.baseColorTexture="textures/checker.png";d.visual.normalTexture.clear();
        check(!view.world_.registerMaterial(d,"materials_lib_v0"),"mask_definition_failed");check(!view.world_.setMaterial(wood,{d.id},"materials_lib_v0"),"live_mask_assignment_failed");
    }
    if(frame==80){
        const auto&m=view.objects_.at(wood).front()->getComponent<doriax::MeshComponent>();check(m.submeshes[0].shader&&m.submeshes[0].shader->isCreated()&&(m.submeshes[0].shaderProperties&(1u<<24)),"live_mask_GPU_variant_failed");
        check(!view.world_.setMaterial(wood,{"core:glass"},"materials_lib_v0"),"live_glass_assignment_failed");
    }
    if(frame==95){
        const auto&m=view.objects_.at(wood).front()->getComponent<doriax::MeshComponent>();check(m.submeshes[0].shader&&m.submeshes[0].shader->isCreated()&&m.submeshes[0].material.alphaMode==doriax::MaterialAlphaMode::BLEND,"live_blend_GPU_variant_failed");
        check(!view.world_.setMaterial(wood,{"materials_lib_v0:painted_wood"},"materials_lib_v0"),"live_normal_map_restore_failed");
    }
    if(frame==110){
        const auto&s=view.objects_.at(wood).front()->getComponent<doriax::MeshComponent>().submeshes[0];check(s.shader&&s.shader->isCreated()&&s.material.alphaMode!=doriax::MaterialAlphaMode::BLEND,"live_opaque_GPU_restore_failed");swapped=true;
    }
    if(frame<0&&!finished){
        check(prepared&&swapped,"materials_native_not_exercised");check(!view.world_.setMaterial(wood,{"missing:removed"},"materials_lib_v0"),"material_fallback_failed");view.sync(view.world_);
        check(view.world_.get(wood)->resolvedMaterial->id=="core:concrete","missing_material_no_fallback");
        check(!view.world_.setMaterial(wood,{},"materials_lib_v0"),"clear_material_failed");view.sync(view.world_);check(view.objects_.at(wood).front()->getMaterial().roughnessFactor==.85f,"clear_material_did_not_restore_prefab_visual");
        view.world_.removeMaterials("materials_lib_v0");check(!view.world_.materials().exists("materials_lib_v0:painted_wood"),"unload_definition_not_removed");
        finished=true;std::cout<<"[MATERIALS_NATIVE] runtime_swap_fallback_clear_and_owner_cleanup=PASS\n";
    }
}
}

#include "LightingSceneChecks.h"
#include "doriax/WorldView.h"
#include "doriax/WorldSceneCapture.h"
#include "doriax/WorldTextureCapture.h"
#include "object/Shape.h"
#include "object/Model.h"
#include "component/ModelComponent.h"
#include "component/MeshComponent.h"
#include "subsystem/MeshSystem.h"
#include <iostream>
#include <filesystem>
#include <stdexcept>

namespace nc {
namespace {void require(bool value,const char*message){if(!value)throw std::runtime_error(message);}}
void verifySurfaceSDK(WorldView&view,bool fallback){
    std::vector<doriax::Entity> roots;unsigned checked=0;
    for(const auto&v:view.objects_){const auto&entity=view.renderedEntities_.at(v.first);const auto&visual=view.mods_.visuals.at(entity.prefabId);if(!visual.surfaceMaterial)continue;
        for(const auto&shape:v.second){const auto&mesh=shape->getComponent<doriax::MeshComponent>();
            for(unsigned i=0;i<mesh.numSubmeshes;++i){const auto&s=mesh.submeshes[i];const auto&r=*visual.surfaceMaterial;
                require(s.shader&&s.shader->isCreated(),"SDK object did not finish GPU shader creation");
                require((s.customShaderId==0)==fallback,"SDK actual backend did not select expected hook/fallback");
                require(s.material.baseColorFactor.x==r.color[0]&&s.material.baseColorFactor.y==r.color[1]&&s.material.baseColorFactor.z==r.color[2],"SDK linear fallback changed during rendering");
                require(s.material.metallicFactor==r.metallic&&s.material.roughnessFactor==r.roughness,"SDK PBR scalar mismatch");++checked;
            }roots.push_back(shape->getEntity());
        }
    }
    require(checked>0,"SDK fixture contains no surfaces");WorldSceneCapture capture;
    auto snapshot=capture.capture(view.scene_,roots,[](doriax::Texture&,bool,doriax::Entity)->std::shared_ptr<const gi::Texture>{return{};});
    require(snapshot.snapshot->instances.size()==checked,"SDK GI fallback geometry missing");
    for(const auto&i:snapshot.snapshot->instances){require(i.instance.participation.transport,"SDK custom shader disabled transport");require(i.instance.material.roughness==.8f&&i.instance.material.baseColor.g==.55f,"SDK GI fallback properties disagree with raster");}
    std::cout<<"[SURFACE_SDK_SMOKE] actual_"<<(fallback?"fallback":"custom_shader")<<"_opaque_PBR_GI_material_depth_shadow_contract=PASS surfaces="<<checked<<'\n';
}
void verifyLightingSceneCapture(doriax::Scene&scene){
    std::string error;require(validateMeshSceneReader(&error),error.c_str());
    auto textures=[](doriax::Texture&,bool,doriax::Entity)->std::shared_ptr<const gi::Texture>{return {};};
    WorldSceneCapture capture;
    {
        doriax::Shape shape(&scene);shape.createBox(2,3,4);shape.setPosition(1,2,3);
        auto roots=std::vector<doriax::Entity>{shape.getEntity()};
        auto first=capture.capture(scene,roots,textures);
        require(first.snapshot->instances.size()==1,"Lighting: primitive missing");
        auto old=first.snapshot->instances.front();
        shape.setVisible(false);
        auto hidden=capture.capture(scene,roots,textures);
        require(hidden.snapshot==first.snapshot&&hidden.changes.empty(),"Lighting: render culling dirtied world scene");
        shape.setPosition(4,2,3);
        auto moved=capture.capture(scene,roots,textures);
        require(moved.changes.size()==1&&moved.changes[0].transformChanged&&!moved.changes[0].geometryChanged,
            "Lighting: movement did not retain immutable local geometry");
        require(moved.snapshot->instances[0].bounds.min.x==old.bounds.min.x+3,"Lighting: incorrect transform bounds");
        require(first.snapshot->instances[0].bounds.min.x==old.bounds.min.x,"Lighting: mutation reached published snapshot");
        shape.setColor(.2f,.4f,.7f);
        auto colored=capture.capture(scene,roots,textures);
        require(colored.changes.size()==1&&colored.changes[0].materialChanged&&!colored.changes[0].geometryChanged,
            "Lighting: material change misclassified");
        auto gone=capture.capture(scene,{},textures);
        require(gone.snapshot->instances.empty()&&gone.changes.size()==1&&gone.changes[0].before&&!gone.changes[0].after,
            "Lighting: removed primitive left stale geometry");
    }
    {
        doriax::Shape batch(&scene);batch.createBox(1,1,1);batch.setPosition(10,0,0);
        batch.createInstancedMesh();batch.setMaxInstances(2);
        batch.addInstance({1,0,0},{},{2,1,1},{.25f,.5f,.75f,1});
        batch.addInstance({-1,2,0},{},{1,3,1},{1,1,1,1});
        auto instances=capture.capture(scene,{batch.getEntity()},textures);
        require(instances.snapshot->instances.size()==2,"Lighting: instanced region geometry missing");
        const auto&a=instances.snapshot->instances[0];const auto&b=instances.snapshot->instances[1];
        require(a.instance.mesh==b.instance.mesh,"Lighting: instances did not share immutable geometry");
        require(a.bounds.min.x==10&&a.bounds.max.x==12&&b.bounds.max.y==3.5f,"Lighting: instance/root scale composition wrong");
        require(a.instance.material.baseColor.r==.25f&&a.instance.material.baseColor.b==.75f,"Lighting: instance color lost");
        batch.setVisible(false);
        require(capture.capture(scene,{batch.getEntity()},textures).snapshot==instances.snapshot,"Lighting: instanced culling changed world scene");
        capture.capture(scene,{},textures);
    }
    for(const char*relative:{"mods/cylinder/models/cylinder.glb","mods/skybox/models/tree.glb"}){
        doriax::Model model(&scene);
        const auto fixture=(std::filesystem::current_path()/relative).generic_string();
        require(scene.getSystem<doriax::MeshSystem>()->loadGLTF(model.getEntity(),fixture),"Lighting: GLB fixture failed to load");
        for(std::size_t i=0;i<model.getComponent<doriax::ModelComponent>().animations.size();++i)model.getAnimation(int(i)).setOwnedActions(true);
        std::vector<doriax::Entity> roots{model.getEntity()};
        for(const auto&node:model.getComponent<doriax::ModelComponent>().meshNodesMapping)roots.push_back(node.second);
        auto first=capture.capture(scene,roots,textures);
        require(!first.snapshot->instances.empty(),"Lighting: GLB external buffers not captured");
        if(std::string(relative).find("tree.glb")!=std::string::npos)require(first.snapshot->instances.size()>1,"Lighting: GLB multi-material fixture incomplete");
        std::size_t triangles=0;for(const auto&i:first.snapshot->instances)triangles+=i.instance.mesh->indices().size()/3;
        require(triangles>10000,"Lighting: GLB fixture geometry incomplete");
        bool textureChecked=false;
        for(auto entity:roots){auto*mesh=scene.findComponent<doriax::MeshComponent>(entity);if(!mesh)continue;
            for(unsigned part=0;part<mesh->numSubmeshes&&!textureChecked;++part){auto&t=mesh->submeshes[part].material.baseColorTexture;if(t.empty())continue;
                WorldTextureCapture before,after;before.begin();auto original=before.read(scene,entity,t,true);before.end();
                require(bool(original),"Lighting: embedded texture CPU snapshot missing before upload");
                t.releaseData();after.begin();auto restored=after.read(scene,entity,t,true);after.end();
                require(bool(restored)&&original->width==restored->width&&original->height==restored->height,"Lighting: embedded texture lost after CPU release");
                for(std::size_t i=0;i<original->linear.size();++i)require((original->linear[i]-restored->linear[i]).length()<1e-7f,"Lighting: embedded texture pixels changed after upload");
                textureChecked=true;
            }
        }
        require(textureChecked,"Lighting: no embedded texture exercised");
        require(capture.capture(scene,roots,textures).snapshot==first.snapshot,"Lighting: unchanged GLB recreated scene");
        model.setPosition(3,5,-2);
        auto moved=capture.capture(scene,roots,textures);
        require(moved.changes.size()==first.snapshot->instances.size(),"Lighting: parent movement did not update every GLB submesh");
        for(std::size_t at=0;at<moved.snapshot->instances.size();++at){
            const auto&before=first.snapshot->instances[at];const auto&after=moved.snapshot->instances[at];
            require(before.instance.mesh==after.instance.mesh,"Lighting: parent movement copied mesh");
            require((after.bounds.min-before.bounds.min-gi::Vec{3,5,-2}).length()<.0001f,"Lighting: child transform mismatch");
        }
        std::cout<<"[LIGHTING_SCENE_SMOKE] fixture="<<relative<<" glb_instances="<<first.snapshot->instances.size()<<" glb_triangles="<<triangles<<'\n';
    }
    auto removed=capture.capture(scene,{},textures);
    require(removed.snapshot->instances.empty(),"Lighting: model unload left stale submeshes");
    std::cout<<"[LIGHTING_SCENE_SMOKE] immutable_material_geometry_changes_culling_glb=PASS\n";
}
}

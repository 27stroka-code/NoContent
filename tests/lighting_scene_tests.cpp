#include "lighting/SceneContract.h"
#include <iostream>
#include <limits>
#include <stdexcept>
#include <type_traits>
using namespace nc::lighting;
namespace {
void check(bool value,const char* message) { if(!value)throw std::runtime_error(message); }
std::vector<Vertex> vertices() {
    return {{{-1,-2,-3},{0,1,0},{0,0},{1,0,0,.5f}},
            {{2,0,0},{0,1,0},{1,0},{0,1,0,1}},
            {{0,4,5},{0,1,0},{0,1},{0,0,1,1}}};
}
Instance instance() {
    Instance i;i.mesh=Mesh::create(vertices(),{0,1,2});i.sourceId=77;i.submeshId=3;return i;
}
void meshValidation() {
    std::string error;
    auto v=vertices();auto m=Mesh::create(v,{0,1,2},&error);
    check(m&&error.empty(),"valid mesh rejected");
    v[0].position.x=88;check(m->vertices()[0].position.x==-1,"mesh retains input alias");
    check(m->bounds().min.z==-3&&m->bounds().max.y==4,"local bounds");
    check(!Mesh::create({}, {},&error)&&!error.empty(),"empty mesh");
    check(!Mesh::create(v,{0,1}),"incomplete triangle");
    check(!Mesh::create(v,{0,1,3}),"out of range index");
    const float nan=std::numeric_limits<float>::quiet_NaN();
    for(int attr=0;attr<5;++attr) {
        auto invalid=vertices();
        if(attr==0)invalid[0].position.x=nan;
        if(attr==1)invalid[0].normal.y=nan;
        if(attr==2)invalid[0].uv.x=nan;
        if(attr==3)invalid[0].color.a=nan;
        if(attr==4)invalid[0].color.g=2;
        check(!Mesh::create(invalid,{0,1,2}),"invalid vertex attribute accepted");
    }
}
void transformsAndAtomicity() {
    SceneRegistry r;auto i=instance();
    i.transform.m={0,-2,1,10, -3,0,0,20, 0,0,.5f,30};
    auto added=r.upsert(42,i);check(bool(added),"affine rejected");
    auto batch=r.commit();auto b=batch.snapshot->instances[0].bounds;
    check(b.min.x==-1&&b.max.x==19&&b.min.y==14&&b.max.y==23&&b.min.z==28.5f&&b.max.z==32.5f,"affine corner bounds including reflection/shear");
    auto original=r.snapshot();
    auto invalid=i;invalid.transform.m[0]=std::numeric_limits<float>::infinity();
    check(!r.upsert(42,invalid),"infinite transform accepted");
    invalid=i;invalid.transform.m[3]=std::numeric_limits<float>::max();invalid.transform.m[0]=std::numeric_limits<float>::max();
    check(!r.upsert(42,invalid),"overflow bounds accepted");
    invalid=i;invalid.mesh.reset();check(!r.upsert(42,invalid),"null mesh accepted");
    check(r.commit().snapshot==original,"invalid update mutated registry");
    invalid=i;invalid.material.roughness=-1;
    check(!r.upsert(100,invalid),"bad new id accepted");
    check(r.upsert(100,i).key.generation==1,"invalid update consumed generation");
    auto flat=i;flat.transform.m.fill(0);check(bool(r.upsert(42,flat)),"singular finite affine rejected");
}
void materialValidationAndOwnership() {
    SceneRegistry r;auto i=instance();auto key=r.upsert(1,i).key;r.commit();
    const float nan=std::numeric_limits<float>::quiet_NaN();
    for(int field=0;field<13;++field) {
        auto bad=i;
        switch(field) {
        case 0:bad.material.baseColor.a=2;break;
        case 1:bad.material.baseColor.r=nan;break;
        case 2:bad.material.metallic=-.1f;break;
        case 3:bad.material.roughness=1.1f;break;
        case 4:bad.material.emission.x=-1;break;
        case 5:bad.material.emission.z=nan;break;
        case 6:bad.material.normalScale=nan;break;
        case 7:bad.material.occlusionStrength=2;break;
        case 8:bad.material.alphaCutoff=-1;break;
        case 9:bad.material.alphaMode=static_cast<AlphaMode>(99);break;
        case 10:bad.mobility=static_cast<Mobility>(99);break;
        case 11:bad.material.normalScale=-1;break;
        case 12:bad.material.baseColor.b=-1;break;
        }
        check(!r.upsert(1,bad),"invalid material accepted");
        check(r.commit().changes.empty(),"invalid material changed scene");
    }
    auto texture=std::make_shared<nc::gi::Texture>();texture->width=1;texture->height=1;texture->linear={{.2f,.3f,.4f}};
    i.material.baseColorTexture=texture;i.material.metallicRoughnessTexture=texture;
    i.material.normalTexture=texture;i.material.occlusionTexture=texture;i.material.emissionTexture=texture;
    i.material.alphaMode=AlphaMode::blend;i.material.baseColor.a=.25f;i.material.doubleSided=true;
    i.material.metallic=.7f;i.material.roughness=.3f;i.material.emission={20,3,1};
    check(bool(r.upsert(1,i)),"full PBR rejected");
    texture->linear[0].x=.9f; // Staging must already own resource copies.
    auto frozen=r.commit().snapshot;
    auto& material=frozen->instances[0].instance.material;
    check(material.baseColorTexture.get()!=texture.get()&&material.baseColorTexture->linear[0].x==.2f,"texture alias retained");
    check(material.metallicRoughnessTexture->linear[0].x==.2f&&material.normalTexture->linear[0].x==.2f
        &&material.occlusionTexture->linear[0].x==.2f&&material.emissionTexture->linear[0].x==.2f,"texture slot not frozen");
    check(material.metallic==.7f&&material.roughness==.3f&&material.emission.x==20&&material.baseColor.a==.25f
        &&material.alphaMode==AlphaMode::blend&&material.doubleSided,"PBR factors lost or converted");
    auto same=frozen->instances[0].instance;
    check(bool(r.upsert(1,same))&&r.commit().changes.empty(),"owned material no-op");
    auto equivalent=std::make_shared<nc::gi::Texture>(*material.baseColorTexture);
    same.material.baseColorTexture=equivalent;
    check(bool(r.upsert(1,same))&&r.commit().changes.empty(),"equivalent texture allocation triggers change");
    for(int slot=0;slot<5;++slot) {
        auto bad=same;auto malformed=std::make_shared<nc::gi::Texture>(*equivalent);
        malformed->width=2;
        if(slot==0)bad.material.baseColorTexture=malformed;
        if(slot==1)bad.material.metallicRoughnessTexture=malformed;
        if(slot==2)bad.material.normalTexture=malformed;
        if(slot==3)bad.material.occlusionTexture=malformed;
        if(slot==4)bad.material.emissionTexture=malformed;
        check(!r.upsert(1,bad),"malformed texture accepted");
    }
    equivalent->linear[0].z=nan;same.material.baseColorTexture=equivalent;
    check(!r.upsert(1,same),"nonfinite texel accepted");
    check(r.remove(key),"material update unexpectedly changed generation");r.commit();
    check(material.baseColorTexture->linear[0].x==.2f,"old snapshot invalidated on removal");
}
void batchingLifecycleAndDependencies() {
    SceneRegistry r;auto i=instance();auto empty=r.snapshot();
    auto k=r.upsert(20,i).key;auto j=i;j.submeshId=4;
    r.upsert(10,j);auto created=r.commit();
    check(created.snapshot->revision==1&&created.changes.size()==2,"creation revision/batch");
    check(created.snapshot->instances[0].key.id==10&&created.changes[0].after->key.id==10,"deterministic ID ordering");
    check(created.snapshot->instances[1].instance.submeshId==3&&created.snapshot->instances[0].instance.sourceId==77,"submesh provenance");
    check(empty->instances.empty()&&empty->revision==0,"snapshot mutated");
    for(int camera=0;camera<8;++camera) {
        check(bool(r.upsert(20,i)),"identical rejected");auto noOp=r.commit();
        check(noOp.changes.empty()&&noOp.snapshot==created.snapshot,"unchanged/camera-independent publication");
    }
    auto moving=i;moving.transform.m[3]=100;r.upsert(20,moving);
    moving.transform.m[3]=200;moving.material.emission={2,3,4};moving.materialRevision=4;r.upsert(20,moving);
    auto moved=r.commit();auto& c=moved.changes[0];
    check(moved.changes.size()==1&&c.revision==2&&c.before->bounds.min.x==-1&&c.after->bounds.min.x==199,"initial/final bounds not coalesced");
    check(c.transformChanged&&c.materialChanged&&!c.geometryChanged&&c.requiresDependentTransportInvalidation,"dependency flags");
    check(c.before->instance.transform.m[3]==0&&c.after->instance.materialRevision==4,"change metadata");
    r.upsert(20,i);r.upsert(20,moving);check(r.commit().snapshot==moved.snapshot,"net no-op batch");
    auto meta=moving;meta.mobility=Mobility::dynamicGeometry;meta.submeshId=8;r.upsert(20,meta);
    auto metadata=r.commit();check(metadata.changes[0].metadataChanged&&!metadata.changes[0].requiresDependentTransportInvalidation,"metadata invalidation");
    auto deform=meta;deform.mobility=Mobility::deforming;r.upsert(20,deform);
    check(r.commit().changes[0].requiresDependentTransportInvalidation,"deformation support change lost transport dependency");
    r.upsert(20,meta);check(r.commit().changes[0].requiresDependentTransportInvalidation,"return from deformation lost transport dependency");
    auto geometry=meta;geometry.geometryRevision=9;r.upsert(20,geometry);
    check(r.commit().changes[0].geometryChanged,"geometry revision ignored");
    geometry.participation.transport=false;r.upsert(20,geometry);
    check(r.commit().changes[0].requiresDependentTransportInvalidation,"transport disable lost previous dependency");
    geometry.transform.m[3]=300;r.upsert(20,geometry);
    check(!r.commit().changes[0].requiresDependentTransportInvalidation,"nontransport mutation invalidates transport");
    check(r.remove(k),"remove failed");auto replacement=r.upsert(20,i);
    check(replacement.key.id==k.id&&replacement.key.generation==k.generation+1,"generation not advanced");
    check(!r.remove(k),"stale key removed replacement");auto replaced=r.commit();
    check(replaced.changes.size()==1&&replaced.changes[0].before->key==k&&replaced.changes[0].after->key==replacement.key,"replacement coalescing");
    check(r.remove(replacement.key),"replacement removal");auto removed=r.commit();
    check(removed.changes[0].before&&!removed.changes[0].after&&removed.changes[0].requiresDependentTransportInvalidation,"removal metadata");
    auto readded=r.upsert(20,i);check(readded.key.generation==3,"readd across batch generation");r.commit();
    auto transient=r.upsert(55,i);r.remove(transient.key);auto stable=r.snapshot();
    check(r.commit().snapshot==stable,"transient create/delete published");
    check(r.upsert(55,i).key.generation==2,"transient generation reused");
    check(!r.remove({999,1}),"unknown removal accepted");
}
void initialFinalAndResourceChanges() {
    SceneRegistry r;auto i=instance();auto key=r.upsert(7,i).key;r.commit();
    auto different=i;auto v=vertices();v[1].position.x=10;
    different.mesh=Mesh::create(v,{0,1,2});r.upsert(7,different);
    auto geometry=r.commit();
    check(geometry.changes[0].geometryChanged&&geometry.changes[0].after->bounds.max.x==10,"mesh replacement not detected");
    auto initial=geometry.snapshot;
    different.transform.m[3]=900;r.upsert(7,different);
    auto bad=different;bad.material.metallic=3;
    check(!r.upsert(7,bad),"invalid update in existing batch accepted");
    r.remove(key);auto removed=r.commit();
    check(removed.changes.size()==1&&removed.changes[0].before->bounds.min.x==-1&&!removed.changes[0].after,"move/delete did not use initial bounds");
    check(initial->instances[0].instance.transform.m[3]==0,"snapshot shares mutable instance state");
    r.upsert(7,i);r.commit();
    auto start=r.snapshot();auto revised=i;revised.materialRevision=17;r.upsert(7,revised);
    auto material=r.commit();
    check(material.changes[0].materialChanged&&material.changes[0].requiresDependentTransportInvalidation,"material revision ignored");
    check(start->instances[0].instance.materialRevision==0,"revision mutated old snapshot");
    revised=i;revised.materialRevision=17;revised.participation.visible=false;revised.participation.castsShadows=false;
    r.upsert(7,revised);auto participation=r.commit();
    check(participation.changes[0].participationChanged&&!participation.changes[0].materialChanged,"participation change classification");
}
void unlitAndLimits() {
    SceneRegistry r;auto i=instance();check(!i.material.unlit,"unlit must default false");
    r.upsert(1,i);auto lit=r.commit().snapshot;
    i.material.unlit=true;check(bool(r.upsert(1,i)),"valid unlit rejected");
    auto unlit=r.commit();
    check(unlit.changes.size()==1&&unlit.changes[0].materialChanged&&unlit.changes[0].requiresDependentTransportInvalidation,"unlit change ignored");
    check(unlit.snapshot->instances[0].instance.material.unlit&&!lit->instances[0].instance.material.unlit,"unlit snapshot preservation");
    r.upsert(1,i);check(r.commit().changes.empty(),"unchanged unlit invalidated scene");
    auto invalid=i;invalid.material.roughness=-1;
    check(!r.upsert(1,invalid)&&r.commit().snapshot==unlit.snapshot,"unlit bypassed validation");
    i.material.unlit=false;r.upsert(1,i);check(r.commit().changes[0].materialChanged,"unlit disable ignored");
    auto oversized=vertices();oversized.resize(maxMeshVertices+1);
    check(!Mesh::create(oversized,{0,1,2}),"mesh vertex source limit");
    std::vector<std::uint32_t> indices(maxMeshIndices+3,0);
    check(!Mesh::create(vertices(),indices),"mesh index source limit");
    auto texture=std::make_shared<nc::gi::Texture>();texture->width=static_cast<int>(maxTextureTexels+1);texture->height=1;
    texture->linear.resize(maxTextureTexels+1);
    i.material.baseColorTexture=texture;check(!r.upsert(1,i),"texture source limit");
    SceneRegistry full;auto shared=instance();
    for(std::size_t id=0;id<maxSceneInstances;++id)check(bool(full.upsert(id,shared)),"quota admitted too few");
    check(!full.upsert(maxSceneInstances,shared),"instance quota exceeded");
    shared.material.unlit=true;check(bool(full.upsert(0,shared)),"quota blocked existing update");
    check(full.remove({0,1})&&bool(full.upsert(maxSceneInstances,shared)),"quota capacity not released");
}
}
int main() {
    static_assert(std::is_same<decltype(SceneRegistry().snapshot()),std::shared_ptr<const Snapshot>>::value,"immutable snapshot API");
    static_assert(std::is_same<decltype(Mesh::create({},{})),std::shared_ptr<const Mesh>>::value,"immutable mesh API");
    static_assert(!std::is_copy_constructible<Mesh>::value&&!std::is_copy_assignable<Mesh>::value,"mesh mutation via mutable copy alias");
    try {
        meshValidation();transformsAndAtomicity();materialValidationAndOwnership();batchingLifecycleAndDependencies();
        initialFinalAndResourceChanges();
        unlitAndLimits();
        std::cout<<"lighting scene tests passed\n";return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}

#include "lighting/LegacyTransport.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
using namespace nc::lighting;
namespace {
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
bool close(float a,float b){return std::abs(a-b)<1e-6f;}
bool same(Vec3 a,Vec3 b){return close(a.x,b.x)&&close(a.y,b.y)&&close(a.z,b.z);}
Instance fixture(){
    Instance i;
    std::vector<Vertex> vertices={{{0,0,0},{0,1,0},{.1f,.2f}},{{1,0,0},{0,1,0},{.3f,.4f}},{{0,0,1},{0,1,0},{.5f,.6f}}};
    i.mesh=Mesh::create(vertices,{0,1,2});i.material.metallic=0;return i;
}
bool diagnostic(const TransportCapture& capture,InstanceKey key,const char* code){
    for(const auto& d:capture.diagnostics)if(d.instance==key&&d.code==code)return true;
    return false;
}
void diffuseAndImmutablePbr(){
    SceneRegistry registry;LegacyTransport adapter;auto white=fixture();registry.upsert(1,white);
    auto colored=white;colored.material.baseColor={.8f,.4f,.2f,1};colored.material.metallic=.25f;
    colored.material.roughness=.17f;colored.material.emission={2,3,4};registry.upsert(2,colored);
    auto batch=registry.commit();auto visual=batch.snapshot;auto converted=adapter.capture(batch,{}).scene;
    check(converted->materials.size()==2&&converted->triangles.size()==2,"diffuse fixture counts");
    check(same(converted->materials[0].albedo,{1,1,1}),"white diffuse conversion");
    check(same(converted->materials[1].albedo,{.6f,.3f,.15f}),"colored metallic diffuse conversion");
    check(same(converted->materials[1].emission,{2,3,4}),"emission factor preservation");
    const auto& original=visual->instances[1].instance.material;
    check(original.metallic==.25f&&original.roughness==.17f&&original.baseColor.r==.8f,"adapter mutated immutable PBR");
    check(visual==registry.snapshot()&&visual->revision==1,"adapter changed visual publication");
}
void affineAndUv(){
    SceneRegistry registry;LegacyTransport adapter;auto i=fixture();
    i.transform.m={0,0,-2,10, 0,3,0,20, 4,0,0,30};registry.upsert(1,i);
    const auto scene=adapter.capture(registry.commit(),{}).scene;
    check(scene->triangles.size()==1,"transformed triangle missing");const auto& t=scene->triangles[0];
    check(same(t.a,{10,20,30})&&same(t.b,{10,20,34})&&same(t.c,{8,20,30}),"affine scale/order/reflection");
    check(close(t.uv[0],.1f)&&close(t.uv[3],.4f)&&close(t.uv[5],.6f),"UVs changed");
}
void noOpAndMaterialUpload(){
    SceneRegistry registry;LegacyTransport adapter;auto i=fixture();registry.upsert(1,i);
    auto batch=registry.commit();auto initial=adapter.capture(batch,{}).scene;
    check(adapter.capture(batch,{}).scene==initial,"same capture changed scene pointer");
    registry.upsert(1,i);auto noOp=registry.commit();
    check(noOp.snapshot==batch.snapshot&&adapter.capture(noOp,{}).scene==initial,"no-op scene pointer unstable");
    i.material.baseColor={.3f,.4f,.5f,1};registry.upsert(1,i);
    auto changed=adapter.capture(registry.commit(),{}).scene;
    check(changed!=initial&&!changed->geometryChanged&&changed->materialsChanged,"material change must request only material upload");
    check(changed->revision==initial->revision+1&&same(changed->materials[0].albedo,{.3f,.4f,.5f}),"material update lost");
    check(same(initial->materials[0].albedo,{1,1,1}),"old transport snapshot mutated");
}
void participationAndOffscreen(){
    SceneRegistry registry;LegacyTransport adapter;auto offscreen=fixture();offscreen.transform.m[3]=100000;
    registry.upsert(1,offscreen);
    auto hidden=fixture();hidden.participation.visible=false;registry.upsert(2,hidden);
    auto excluded=fixture();excluded.participation.transport=false;registry.upsert(3,excluded);
    auto noShadow=fixture();noShadow.participation.castsShadows=false;registry.upsert(4,noShadow);
    auto scene=adapter.capture(registry.commit(),{}).scene;
    check(scene->triangles.size()==2&&scene->triangles[0].a.x==100000,"offscreen must participate; explicitly hidden/excluded must not");
    check(scene->triangles[1].a.x==0,"raster shadow participation must not suppress diffuse transport");
}
void unsupportedDiagnostics(){
    SceneRegistry registry;LegacyTransport adapter;auto i=fixture();i.material.alphaMode=AlphaMode::mask;
    auto mask=registry.upsert(1,i).key;i.material.alphaMode=AlphaMode::blend;auto blend=registry.upsert(2,i).key;
    i.material.alphaMode=AlphaMode::opaque;i.mobility=Mobility::deforming;auto deform=registry.upsert(3,i).key;
    auto supported=fixture();registry.upsert(4,supported);
    auto capture=adapter.capture(registry.commit(),{});
    check(diagnostic(capture,mask,"alpha_transport_unavailable")&&diagnostic(capture,blend,"alpha_transport_unavailable"),"alpha diagnostics missing instance keys");
    check(diagnostic(capture,deform,"deformation_requires_proxy"),"deformation diagnostic missing");
    check(capture.scene->triangles.size()==1,"unsupported material/deformation leaked into transport or removed supported geometry");
}
void unlitLegacyFallback(){
    SceneRegistry registry;LegacyTransport adapter;auto i=fixture();i.material.unlit=true;
    i.material.baseColor={.8f,.6f,.4f,1};i.material.emission={5,3,1};registry.upsert(1,i);
    const auto scene=adapter.capture(registry.commit(),{}).scene;
    check(scene->triangles.size()==1,"unlit fixture must retain occluding geometry");
    check(same(scene->materials[0].albedo,{0,0,0})&&same(scene->materials[0].emission,{0,0,0}),"legacy unlit must have zero reflectance and emission");
}
void invalidLightsAtomic(){
    SceneRegistry registry;LegacyTransport adapter;auto i=fixture();registry.upsert(1,i);auto batch=registry.commit();
    nc::gi::Light valid;valid.intensity=4;valid.position={0,2,0};
    auto initial=adapter.capture(batch,{valid}).scene;
    for(int field=0;field<8;++field){
        auto bad=valid;const float nan=std::numeric_limits<float>::quiet_NaN();
        switch(field){
        case 0:bad.position.x=nan;break;case 1:bad.direction.y=nan;break;case 2:bad.color.z=nan;break;
        case 3:bad.intensity=nan;break;case 4:bad.range=nan;break;case 5:bad.inner=nan;break;
        case 6:bad.outer=nan;break;case 7:bad.intensity=std::numeric_limits<float>::infinity();break;
        }
        bool rejected=false;try{adapter.capture(batch,{bad});}catch(const std::invalid_argument&){rejected=true;}
        check(rejected,"nonfinite light accepted");
        check(adapter.capture(batch,{valid}).scene==initial,"invalid light partially published");
    }
    bool rejected=false;try{adapter.capture(batch,std::vector<nc::gi::Light>(33,valid));}catch(const std::runtime_error&){rejected=true;}
    check(rejected&&adapter.capture(batch,{valid}).scene==initial,"light budget failure not atomic");
    rejected=false;try{adapter.capture(Commit{},{});}catch(const std::invalid_argument&){rejected=true;}
    check(rejected&&adapter.capture(batch,{valid}).scene==initial,"null visual snapshot not atomic");
    auto changed=valid;changed.intensity=8;
    auto next=adapter.capture(registry.commit(),{changed}).scene;
    check(next->revision==initial->revision+1&&next->lightingChanged&&!next->geometryChanged,"failed captures consumed revision or light-only change uploaded geometry");
}
void invalidLightTypeAtomic(){
    SceneRegistry registry;LegacyTransport adapter;registry.upsert(1,fixture());auto batch=registry.commit();
    nc::gi::Light light;auto initial=adapter.capture(batch,{light}).scene;
    light.type=static_cast<nc::gi::LightType>(99);
    bool rejected=false;try{adapter.capture(batch,{light});}catch(const std::invalid_argument&){rejected=true;}
    check(rejected,"out-of-domain light type accepted");
    light.type=nc::gi::LightType::point;
    check(adapter.capture(batch,{light}).scene==initial,"invalid light type partially published");
}
}
int main(){
    int failed=0;
    auto run=[&](const char* name,void(*test)()){
        try{test();std::cout<<"PASS "<<name<<'\n';}
        catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<name<<": "<<e.what()<<'\n';}
    };
    run("diffuse and immutable PBR",diffuseAndImmutablePbr);run("affine and UV",affineAndUv);
    run("no-op and material RT upload",noOpAndMaterialUpload);run("participation and offscreen",participationAndOffscreen);
    run("unsupported diagnostics",unsupportedDiagnostics);run("legacy unlit fallback",unlitLegacyFallback);
    run("invalid lights atomic",invalidLightsAtomic);
    run("invalid light type atomic",invalidLightTypeAtomic);
    return failed?1:0;
}

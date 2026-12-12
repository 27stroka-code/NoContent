#include "gi/WorldGI.h"
#include "gi/HardwareGI.h"
#include "gi/DependencyBounds.h"
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>
using namespace nc::gi;
void check(bool ok,const char*message){if(!ok)throw std::runtime_error(message);}
void quad(Snapshot&s,Vec a,Vec b,Vec c,Vec d,unsigned material=0){s.triangles.push_back({a,b,c,{},material});s.triangles.push_back({a,c,d,{},material});}
void box(Snapshot&s,Vec centre,Vec half,unsigned material){
    auto p=[&](float x,float y,float z){return centre+half*Vec{x,y,z};};
    quad(s,p(-1,-1,1),p(1,-1,1),p(1,-1,-1),p(-1,-1,-1),material);
    quad(s,p(-1,1,-1),p(1,1,-1),p(1,1,1),p(-1,1,1),material);
    quad(s,p(-1,-1,-1),p(1,-1,-1),p(1,1,-1),p(-1,1,-1),material);
    quad(s,p(1,-1,1),p(-1,-1,1),p(-1,1,1),p(1,1,1),material);
    quad(s,p(-1,-1,1),p(-1,-1,-1),p(-1,1,-1),p(-1,1,1),material);
    quad(s,p(1,-1,-1),p(1,-1,1),p(1,1,1),p(1,1,-1),material);
}
std::shared_ptr<Snapshot> scene(Vec prop){
    auto s=std::make_shared<Snapshot>();s->revision=1;s->materials={{{.75f,.75f,.75f}},{{.9f,.04f,.02f}}};
    box(*s,{-6,2,0},{3,2,3},0);box(*s,{6,2,0},{3,2,3},0);
    box(*s,prop,{.4f,.4f,.4f},1);
    s->lights.push_back({LightType::point,{-6,3,-1},{0,-1,0},{1,1,1},35,16});
    s->lights.push_back({LightType::point,{6,3,-1},{0,-1,0},{1,1,1},35,16});return s;
}
Field settle(Solver&solver){
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);Field f;
    for(int i=0;i<6000&&std::chrono::steady_clock::now()<deadline;++i){
        f=solver.advance({-6,1,1},{0,0,-1});
        if(f.metrics.convergedProbes==f.metrics.totalProbes&&!f.metrics.pendingProbes&&!f.metrics.pendingAudits)return f;
    }
    throw std::runtime_error("Dependency fixture did not converge within its time budget");
}
void preserved(const Field&before,const Field&after){
    unsigned right=0;
    for(unsigned i=0;i<before.metrics.totalProbes;++i){const auto*r=before.atlas.data()+i*atlasWidth;
        if(r[dataOffset].r>3.5f){++right;check(std::memcmp(r,after.atlas.data()+i*atlasWidth,atlasWidth*sizeof(Texel))==0,"unaffected enclosed room lost exact coefficients/depth history");}}
    check(right>20,"right room fixture has no preserved probes");
}
void run(Execution execution){
    auto c=Config::preset(Quality::medium);c.execution=execution;c.spacing=1;c.maxProbes=512;c.rays=32;c.lightRays=1;c.probesPerJob=64;c.jobMs=20;c.targetGpuMs=20;c.updateHz=1;
    Solver solver(c,{{-8.8f,0,-2.8f},{8.8f,4,2.8f}});auto original=scene({-6,.5f,1.5f});solver.scene(original);auto before=settle(solver);
    auto moved=scene({-6,1.6f,-1});moved->revision=2;moved->lightingChanged=false;
    moved->changedRegions={{{-6.4f,.1f,1.1f},{-5.6f,.9f,1.9f}},{{-6.4f,1.2f,-1.4f},{-5.6f,2,-.6f}}};
    for(const auto&b:moved->changedRegions)merge(moved->changed,b);
    solver.scene(moved);auto initial=solver.field();
    check(initial.metrics.invalidatedProbes>0&&initial.metrics.preservedProbes>0,"geometry update still invalidates the entire field");
    preserved(before,initial);auto after=settle(solver);preserved(before,after);
    float difference=0;for(unsigned i=0;i<before.metrics.totalProbes;++i)if(before.atlas[i*atlasWidth+dataOffset].r<-3.5f)
        for(unsigned k=0;k<9;++k){auto a=before.atlas[i*atlasWidth+k],b=after.atlas[i*atlasWidth+k];difference+=std::abs(a.r-b.r)+std::abs(a.g-b.g)+std::abs(a.b-b.b);}
    check(difference>.001f,"moving prop toward lamp did not change nearby transport");
    const auto bytes=after.atlas;auto updates=after.metrics.sceneUpdates;
    for(int i=0;i<8;++i){solver.scene(moved);auto turned=solver.advance({float(i),3,10},{1,0,0});
        check(turned.metrics.sceneUpdates==updates&&turned.metrics.probes==0,"same revision/camera restarted GI");
        check(std::memcmp(bytes.data(),turned.atlas.data(),bytes.size()*sizeof(Texel))==0,"camera changed converged lighting history");}
    auto gap=scene({-6,.5f,1.5f});gap->revision=4;gap->geometryChanged=false;gap->lightingChanged=false;solver.scene(gap);
    check(solver.field().metrics.invalidatedProbes==solver.field().metrics.totalProbes,"unknown skipped geometry was not conservatively invalidated");
    auto once=solver.field().metrics.sceneUpdates;solver.scene(gap);
    check(solver.field().metrics.sceneUpdates==once,"coalesced snapshot clone was re-applied repeatedly");
    std::cout<<"PASS "<<(execution==Execution::cpu?"CPU":"RT")<<" preserved="<<initial.metrics.preservedProbes<<" invalidated="<<initial.metrics.invalidatedProbes<<" bytes="<<after.metrics.dependencyBytes<<" moved_light_difference="<<difference<<'\n';
}
int main(){try{
    std::vector<Bounds> regions;for(int i=0;i<100;++i)addChangeRegion(regions,{{float(i),0,0},{float(i)+.5f,1,1}});
    check(regions.size()<=32&&affectedBy({{0,0,0},{1,1,1}},regions)&&affectedBy({{99,0,0},{100,1,1}},regions),"bounded change regions lost influence seeds");
    run(Execution::cpu);const auto rt=hardwareRTSupport();if(rt.available)run(Execution::hardwareRT);else std::cout<<"RT subcase skipped: "<<rt.reason<<'\n';
    return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}

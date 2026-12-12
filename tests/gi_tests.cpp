#include "gi/WorldGI.h"
#include <cmath>
#include <chrono>
#include <iostream>
#include <stdexcept>
using namespace nc::gi;
static void check(bool b,const char* message){if(!b)throw std::runtime_error(message);}
static void quad(Snapshot& s,Vec a,Vec b,Vec c,Vec d,unsigned m){s.triangles.push_back({a,b,c,{},m});s.triangles.push_back({a,c,d,{},m});}
static std::shared_ptr<Snapshot> room(){
    auto s=std::make_shared<Snapshot>();s->revision=1;s->materials={{{.75f,.75f,.75f}},{{.9f,.015f,.015f}}};
    quad(*s,{-3,0,3},{3,0,3},{3,0,-3},{-3,0,-3},0);
    quad(*s,{-3,4,-3},{3,4,-3},{3,4,3},{-3,4,3},0);
    quad(*s,{-3,0,-3},{3,0,-3},{3,4,-3},{-3,4,-3},1);
    quad(*s,{3,0,3},{-3,0,3},{-3,4,3},{3,4,3},0);
    quad(*s,{-3,0,3},{-3,0,-3},{-3,4,-3},{-3,4,3},0);
    quad(*s,{3,0,-3},{3,0,3},{3,4,3},{3,4,-3},0);
    s->lights.push_back({LightType::point,{0,2,0},{0,-1,0},{1,1,1},35,20});return s;
}
int main(){try{
    Config c=Config::preset(Quality::medium);c.spacing=1;c.rays=256;c.probesPerJob=64;c.jobMs=20;
    Solver solver(c,{{-2.9f,0,-2.9f},{2.9f,3.9f,2.9f}});auto scene=room();solver.scene(scene);Field field;
    for(int i=0;i<35;++i)field=solver.advance({0,1.8f,2},{0,0,-1});
    Vec red=field.irradiance({0,1,-2.6f},{0,1,0});std::cout<<"A red bleed "<<red.x<<","<<red.y<<","<<red.z<<"\n";check(red.x>red.y*1.15f&&red.x>.01f,"A: missing red bounce");
    Vec fixed=field.irradiance({0,0,0},{0,1,0});auto before=field;
    // Sampling has no camera/depth/screen arguments. Turning the camera cannot erase light.
    auto turned=solver.advance({0,1.8f,2},{0,0,1});Vec offscreen=before.irradiance({0,0,0},{0,1,0});check((fixed-offscreen).length()<1e-7f,"B: screen-dependent transport");
    auto added=std::make_shared<Snapshot>(*scene);added->revision=2;added->geometryChanged=false;added->lights.push_back({LightType::point,{1,2,1},{0,-1,0},{.2f,.4f,1},10,12});const auto held=solver.field().irradiance({0,0,0},{0,1,0});solver.scene(added);check((held-solver.field().irradiance({0,0,0},{0,1,0})).length()<1e-7f,"adding a lamp erased valid GI before its replacement was ready");
    {auto budget=c;budget.lightRays=9000;budget.validate();check(budget.lightRays==8000,"light ray limit is not 8000");budget.lightRays=0;budget.validate();check(budget.lightRays==1,"light ray lower bound");}
    auto dark=std::make_shared<Snapshot>(*scene);dark->revision=2;dark->lights[0].intensity=0;dark->lightingChanged=true;dark->geometryChanged=false;solver.scene(dark);
    check(solver.field().irradiance({0,0,0},{0,1,0}).length()==0,"D: stale history after light off");
    for(std::size_t row=0;row<before.metrics.totalProbes;++row)for(int k=9;k<dataOffset;++k){auto a=before.atlas[row*atlasWidth+k],b=solver.field().atlas[row*atlasWidth+k];check(a.r==b.r&&a.g==b.g,"Light-only change discarded cached visibility");}
    for(int i=0;i<12;++i)field=solver.advance({0,1.8f,2},{0,0,-1});check(field.irradiance({0,0,0},{0,1,0}).length()==0,"D: ambient replacing bounce");
    auto blue=std::make_shared<Snapshot>(*scene);blue->revision=3;blue->geometryChanged=false;blue->lights[0].color={.01f,.01f,1};solver.scene(blue);for(int i=0;i<25;++i)field=solver.advance({0,1.8f,2},{0,0,-1});Vec b=field.irradiance({0,0,0},{0,1,0});check(b.z>b.x*3,"D: light colour ignored");
    auto moved=std::make_shared<Snapshot>(*scene);moved->revision=4;moved->lightingChanged=false;moved->changed={{-3,0,-3},{3,4,3}};quad(*moved,{-2,0,1},{2,0,1},{2,4,1},{-2,4,1},1);const auto lastLit=solver.field().irradiance({0,0,0},{0,1,0});solver.scene(moved);check((solver.field().irradiance({0,0,0},{0,1,0})-lastLit).length()<1e-7f,"C: geometry update erased displayed GI before retracing");
    for(int i=0;i<15;++i)field=solver.advance({0,1.8f,2},{0,0,-1});check(field.metrics.triangles==14,"C: new geometry missing");
    auto removed=std::make_shared<Snapshot>(*scene);removed->revision=5;solver.scene(removed);field=solver.advance({0,1.8f,2},{0,0,-1});check(field.metrics.triangles==12,"C: removed geometry remains");
    check(field.metrics.atlasBytes<=4096u*80u*16u&&field.metrics.probes<=64&&field.metrics.rays>0,"resource/metrics bounds");
    {
        auto divided=room();divided->lights[0].position.z=-1.5f;
        quad(*divided,{-3,0,0},{3,0,0},{3,4,0},{-3,4,0},0);
        quad(*divided,{-3,4,.04f},{3,4,.04f},{3,0,.04f},{-3,0,.04f},0);
        Solver walls(c,{{-2.9f,0,-2.9f},{2.9f,3.9f,2.9f}});walls.scene(divided);Field closed;
        for(int i=0;i<45;++i)closed=walls.advance({0,1,1},{0,0,-1});
        auto light=closed.irradiance({0,0,-.3f},{0,1,0});auto shadow=closed.irradiance({0,0,.35f},{0,1,0});
        std::cout<<"Thin wall irradiance front="<<light.x<<" behind="<<shadow.x<<'\n';check(shadow.length()<light.length()*.08f,"thin wall leaking exceeds 8 percent");
    }
    {
        Field smooth;smooth.origin={0,0,0};smooth.step={1,1,1};smooth.counts={3,2,2};smooth.atlas.resize(12*atlasWidth);
        for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<3;++x){int i=x+3*(y+2*z);auto row=smooth.atlas.data()+i*atlasWidth;row[0]={x==1?1.f:.2f,0,0,0};row[dataOffset]={float(x),float(y),float(z),1};for(int d=0;d<depthCount;++d)row[9+d]={100,10000,0,0};}
        check(smooth.irradiance({50,.2f,.2f},{0,1,0}).length()==0,"GI volume extrapolated outside its bounds");
        float epsilon=.001f;auto sample=[&](float x){return smooth.irradiance({x,.2f,.2f},{0,1,0}).x;};float left=(sample(1)-sample(1-epsilon))/epsilon,right=(sample(1+epsilon)-sample(1))/epsilon;
        check(std::abs(left-right)<.02f,"GI cell boundary has a visible slope discontinuity");
        // A rendered map wall lies exactly on a volume face. Perspective
        // interpolation can put adjacent fragments on either side by a few ULPs.
        const Vec edges[]={{-.12f,.2f,.2f},{2.12f,.2f,.2f},{.2f,-.12f,.2f},{.2f,1.12f,.2f},{.2f,.2f,-.12f},{.2f,.2f,1.12f}};
        const Vec inward[]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        for(int face=0;face<6;++face){
            const auto p=edges[face],n=inward[face];const auto at=smooth.irradiance(p,n).x;
            check(at>.01f,"GI boundary test has no light");
            for(float offset:{-.00001f,.00001f})
                check(std::abs(smooth.irradiance(p+n*offset,n).x-at)<at*.001f,"GI disappears across a volume face due to float round-off");
            const auto halfway=smooth.irradiance(p-n*.06f,n).x;
            check(halfway>at*.2f&&halfway<at*.8f,"GI border does not fade continuously");
            check(smooth.irradiance(p-n*.15f,n).length()==0,"GI border leaks beyond its narrow guard band");
        }
    }
    {auto tinted=room();tinted->materials[1].albedo={.9f,.9f,.9f};
        for(unsigned i:{4u,5u})tinted->triangles[i].colors={Vec{1,.015f,.015f},Vec{1,.015f,.015f},Vec{1,.015f,.015f}};
        Solver colors(c,{{-2.9f,0,-2.9f},{2.9f,3.9f,2.9f}});colors.scene(tinted);Field out;
        for(int i=0;i<35;++i)out=colors.advance({0,1.8f,2},{0,0,-1});
        auto bleed=out.irradiance({0,1,-2.6f},{0,1,0});check(bleed.x>bleed.y*1.15f&&bleed.x>.01f,"CPU transport ignored vertex colors");}
    {
        auto small=std::make_shared<Snapshot>();
        small->revision=1;
        small->materials={{{.9f,.2f,.2f},{0,80,150}}};
        quad(*small,{-.01f,1,-.01f},{-.01f,1,.01f},{.01f,1,.01f},{.01f,1,-.01f},0);
        for(auto& triangle:small->triangles)triangle.detail=true;
        small->details={{{0,1,0},.01415f,small->materials[0].emission}};
        Solver details(c,{{-1,0,-1},{1,2,1}});
        auto sample=[&]{
            Field current;
            for(int i=0;i<20;++i)current=details.advance({0,.6f,0},{0,1,0});
            return current;
        };
        details.scene(small);
        const auto lit=sample();
        const auto irradiance=lit.irradiance({0,.15f,0},{0,1,0});
        std::cout<<"2 cm emitter floor irradiance "<<irradiance.x<<","<<irradiance.y<<","<<irradiance.z<<'\n';
        check(lit.metrics.triangles==2&&irradiance.z>.005f&&irradiance.y>0&&irradiance.x==0,
              "2 cm emitter failed to transfer its material radiance");
        auto moved=std::make_shared<Snapshot>(*small);
        moved->revision=2;moved->lightingChanged=false;moved->detailChangesOnly=true;
        moved->changedRegions={{{-.02f,.99f,-.02f},{.02f,1.01f,.02f}},
                               {{5.98f,.99f,-.02f},{6.02f,1.01f,.02f}}};
        for(auto& t:moved->triangles){t.a.x+=6;t.b.x+=6;t.c.x+=6;}
        moved->details.front().center.x+=6;
        details.scene(moved);
        const float transition=details.advance({0,.6f,0},{0,1,0}).irradiance({0,.15f,0},{0,1,0}).z;
        check(transition>0&&transition<irradiance.z,"moving a detail did not crossfade the updated probe");
        check(sample().irradiance({0,.15f,0},{0,1,0}).z<irradiance.z*.05f,
              "old location retained the moved 2 cm emitter");
        auto unlit=std::make_shared<Snapshot>(*small);
        unlit->revision=3;unlit->materialsChanged=true;unlit->lightingChanged=false;
        unlit->materials[0].emission={};unlit->details.front().emission={};
        details.scene(unlit);
        check(sample().irradiance({0,.15f,0},{0,1,0}).length()==0,
              "ordinary 2 cm object emitted light in a dark scene");
        auto removed=std::make_shared<Snapshot>();
        removed->revision=4;removed->lightingChanged=false;
        removed->changed={{-.02f,.99f,-.02f},{.02f,1.01f,.02f}};
        details.scene(removed);
        check(sample().metrics.triangles==0,"removed 2 cm emitter remains in the BVH");
    }
    {Solver skipped(c,{{-2.9f,0,-2.9f},{2.9f,3.9f,2.9f}});auto first=room();skipped.scene(first);
        auto latest=std::make_shared<Snapshot>(*first);latest->revision=3;latest->geometryChanged=false;latest->lightingChanged=false;
        quad(*latest,{-2,0,1},{2,0,1},{2,4,1},{-2,4,1},0);skipped.scene(latest);
        check(skipped.field().metrics.triangles==14,"coalesced revision gap reused obsolete geometry");}
    {auto open=room();for(auto&t:open->triangles){t.a.z*=8.f/3;t.b.z*=8.f/3;t.c.z*=8.f/3;}
        open->lights[0].position={0,2,-5};open->lights[0].intensity=1500;open->lights[0].range=40;
        auto closed=std::make_shared<Snapshot>(*open);
        quad(*closed,{-3,0,0},{3,0,0},{3,4,0},{-3,4,0},0);
        quad(*closed,{-3,4,.04f},{3,4,.04f},{3,0,.04f},{-3,0,.04f},0);
        auto cfg=c;cfg.rays=64;
        Solver remote(cfg,{{-2.9f,0,-7.9f},{2.9f,3.9f,7.9f}});remote.scene(closed);Field result;
        for(int i=0;i<80;++i)result=remote.advance({0,1,-5},{0,0,-1});
        auto blocked=result.irradiance({0,0,5},{0,1,0}).length();
        open->revision=2;open->lightingChanged=false;open->changed={{-3,0,0},{3,4,.04f}};remote.scene(open);
        for(int i=0;i<80;++i)result=remote.advance({0,1,-5},{0,0,-1});
        auto unblocked=result.irradiance({0,0,5},{0,1,0}).length();
        check(unblocked>blocked*5+.001f,"removing occluder failed to update lighting five metres outside changed geometry bounds");
        std::cout<<"Remote transport after occluder removal: "<<blocked<<" -> "<<unblocked<<'\n';}
    {WorldGI worker(c,{{-3,0,-3},{3,4,3}});for(int i=0;i<10;++i)worker.request(scene,{0,1,0},{0,0,-1});}
    {
        auto ultra=c;ultra.quality=Quality::ultra;ultra.bounces=2;
        Solver parallel(ultra,{{-2.9f,0,-2.9f},{2.9f,3.9f,2.9f}});parallel.scene(scene);Field result;
        // Work per advance is wall-budgeted. A fixed 30 calls assumes a fast
        // CPU; SSE2/two-core machines must be allowed more scheduling slices.
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
        for(int i=0;i<2048&&std::chrono::steady_clock::now()<deadline;++i){
            result=parallel.advance({0,1.8f,2},{0,0,-1});
            if(result.metrics.refinedProbes==result.metrics.totalProbes)break;
        }
        check(result.metrics.refinedProbes==result.metrics.totalProbes,"Ultra did not finish its full-quality sweep");
        auto red=result.irradiance({0,1,-2.6f},{0,1,0});check(red.x>red.y*1.15f&&red.x>.01f,"Parallel Ultra lost colour transport");
        parallel.scene(dark);for(int i=0;i<15;++i)result=parallel.advance({0,1.8f,2},{0,0,-1});
        check(result.irradiance({0,0,0},{0,1,0}).length()==0,"Parallel Ultra kept stale lighting");
        parallel.scene(moved);for(int i=0;i<15;++i)result=parallel.advance({0,1.8f,2},{0,0,-1});
        check(result.metrics.triangles==14&&result.metrics.rays>0,"Parallel Ultra ignored geometry invalidation");
    }
    c=Config::preset(Quality::off);{WorldGI disabled(c,{{-3,0,-3},{3,4,3}});disabled.request(scene,{},{0,0,-1});check(!disabled.take(),"Off started tracing");}
    std::cout<<"World GI: transport, camera independence, invalidation, dynamic lights/geometry, resource bounds, worker shutdown PASS\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}

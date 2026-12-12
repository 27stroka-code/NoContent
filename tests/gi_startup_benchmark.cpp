#include "gi/WorldGI.h"
#include <chrono>
#include <iostream>
using namespace nc::gi;
int main(){
    auto scene=std::make_shared<Snapshot>();scene->revision=1;scene->materials={{{.6f,.6f,.6f}}};
    auto quad=[&](Vec a,Vec b,Vec c,Vec d){scene->triangles.push_back({a,b,c,{},0});scene->triangles.push_back({a,c,d,{},0});};
    quad({-12.5f,0,12.5f},{12.5f,0,12.5f},{12.5f,0,-12.5f},{-12.5f,0,-12.5f});
    quad({-12.5f,25,-12.5f},{12.5f,25,-12.5f},{12.5f,25,12.5f},{-12.5f,25,12.5f});
    quad({-12.5f,0,-12.5f},{12.5f,0,-12.5f},{12.5f,25,-12.5f},{-12.5f,25,-12.5f});
    quad({12.5f,0,12.5f},{-12.5f,0,12.5f},{-12.5f,25,12.5f},{12.5f,25,12.5f});
    quad({-12.5f,0,12.5f},{-12.5f,0,-12.5f},{-12.5f,25,-12.5f},{-12.5f,25,12.5f});
    quad({12.5f,0,-12.5f},{12.5f,0,12.5f},{12.5f,25,12.5f},{12.5f,25,-12.5f});
    scene->lights.push_back({LightType::point,{0,24.8f,0},{0,-1,0},{1,1,1},3500,70});
    auto config=Config::preset(Quality::medium);Solver solver(config,{{-12.5f,0,-12.5f},{12.5f,25,12.5f}});solver.scene(scene);
    auto start=std::chrono::steady_clock::now();unsigned jobs=0,valid=0;double simulated=0;
    while(jobs<3000){auto f=solver.advance({8,1.8f,9},{-1,0,-1});++jobs;valid=0;for(unsigned i=0;i<f.metrics.totalProbes;++i)if(f.atlas[i*atlasWidth+dataOffset].a>.5f)++valid;
        // Renderer requests cold work at 60 Hz after the startup optimization.
#ifdef NC_GI_FAST_START
        simulated+=1./60;
#else
        simulated+=1./config.updateHz;
#endif
        if(valid>=f.metrics.totalProbes*.95){std::cout<<"probes="<<f.metrics.totalProbes<<" valid="<<valid<<" jobs_to_95="<<jobs<<" scheduled_seconds="<<simulated<<" transport_cpu_ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<<'\n';return 0;}
    }return 1;
}

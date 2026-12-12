#pragma once
#include <array>
namespace nc {
// One vec4 header + two vec4s per surface, front-to-back in the shader.
// Excess windows keep the normal tinted UI skin.
struct WorkspaceGlass {
    static constexpr int limit=10;
    std::array<float,4+limit*8> data{};
    void begin(float width,float height,int level){
        data[0]=width; data[1]=height; data[2]=float(level); data[3]=0;
    }
    void add(float x,float y,float width,float height,float radius,float opacity,float focus,float speed){
        if(!data[2]||opacity<.005f)return;
        int n=int(data[3]);
        if(n==limit){
            for(int i=4;i<4+8*(limit-1);++i)data[i]=data[i+8];
            --n;
        }
        auto p=data.data()+4+n*8;
        p[0]=x; p[1]=y; p[2]=width; p[3]=height;
        p[4]=radius; p[5]=opacity; p[6]=focus; p[7]=speed;
        data[3]=float(n+1);
    }
};
}

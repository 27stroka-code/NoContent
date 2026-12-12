#pragma once
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <string>
#include <vector>

// Renderer-independent transport. All vectors/colours are linear, distances in metres.
namespace nc::gi {
constexpr int atlasWidth=80, depthSide=8, depthCount=64, dataOffset=73;
constexpr float pi=3.14159265358979323846f;
struct Vec {
    float x=0,y=0,z=0;
    Vec operator+(Vec b)const{return{x+b.x,y+b.y,z+b.z};}
    Vec operator-(Vec b)const{return{x-b.x,y-b.y,z-b.z};}
    Vec operator*(float s)const{return{x*s,y*s,z*s};}
    Vec operator/(float s)const{return *this*(1/s);}
    Vec operator*(Vec b)const{return{x*b.x,y*b.y,z*b.z};}
    float dot(Vec b)const{return x*b.x+y*b.y+z*b.z;}
    Vec cross(Vec b)const{return{y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x};}
    float length()const;
    Vec unit()const;
};
struct Bounds { Vec min{1e30f,1e30f,1e30f},max{-1e30f,-1e30f,-1e30f}; void add(Vec); bool contains(Vec,float margin=0)const; };
struct Texel {float r=0,g=0,b=0,a=0;};
struct Texture { int width=0,height=0; std::vector<Vec> linear; Vec sample(float u,float v)const; };
struct Material { Vec albedo{.5f,.5f,.5f},emission{}; std::shared_ptr<const Texture> texture; };
struct Triangle { Vec a,b,c; std::array<float,6> uv{}; unsigned material=0;bool detail=false;
    std::array<Vec,3> colors{Vec{1,1,1},Vec{1,1,1},Vec{1,1,1}};
};
enum class LightType { point,spot,directional };
struct Light { LightType type=LightType::point; Vec position,direction{0,-1,0},color{1,1,1}; float intensity=0,range=0,inner=.8f,outer=.7f; };
struct DetailRegion { Vec center; float radius; Vec emission; };
struct Snapshot { std::uint64_t revision=0; std::vector<Triangle> triangles; std::vector<Material> materials; std::vector<Light> lights; Bounds changed; bool lightingChanged=true,geometryChanged=true,materialsChanged=false;
    std::vector<Bounds> changedRegions; // Individual seeds; their transport influence is not limited to these boxes.
    std::vector<DetailRegion> details;
    bool detailChangesOnly=false;
};
enum class Quality { off,low,medium,high,ultra };
enum class Execution {cpu,hardwareRT};
class HardwareGI;
struct RTProbe;
struct Config {
    Execution execution=Execution::cpu;
    unsigned lightRays=1; // Shadow samples per light at each transport shading point.
    unsigned smoothing=2; // Off / Low / Medium / High; native GPU filter only.
    Quality quality=Quality::medium; float spacing=2.f,jobMs=3.f,targetGpuMs=2.f,updateHz=30.f;
    unsigned rays=96,probesPerJob=16,maxProbes=2048,bounces=1;
    static Config preset(Quality);
    void validate();
};
struct Metrics { std::uint64_t revision=0,serial=0,rays=0; unsigned probes=0,totalProbes=0,triangles=0,initializedProbes=0,refinedProbes=0; double traceMs=0,bvhMs=0; std::size_t atlasBytes=0,bvhBytes=0;std::string tracing="cpu",device,fallback;unsigned lightRays=1;
    std::uint64_t sceneUpdates=0;unsigned invalidatedProbes=0,preservedProbes=0,pendingProbes=0,pendingAudits=0,convergedProbes=0;std::size_t dependencyBytes=0;
};
struct Field {
    std::string error;
    Vec origin,step; std::array<int,3> counts{0,0,0}; std::vector<Texel> atlas; Metrics metrics;
    Vec irradiance(Vec position,Vec normal)const;
};
class Solver {
public:
    Solver(Config,Bounds);
    ~Solver();
    void scene(std::shared_ptr<const Snapshot>);
    Field advance(Vec camera,Vec forward,const std::atomic<bool>* cancel=nullptr);
    const Field& field()const{return field_;}
private:
    struct Node {Bounds box; unsigned start=0,count=0,left=0,right=0;};
    struct Probe {Vec position; unsigned samples=0; std::uint64_t updated=0; float priority=1,variation=1;bool preview=false,depthValid=false,inside=false;
        Bounds dependencies,visibilityDependencies;bool dependenciesValid=false,auditPending=false,detailTransition=false;std::uint64_t dirtySince=0;
    };
    struct Hit {float distance=1e30f,u=0,v=0; unsigned triangle=0; Vec normal; bool back=false;};
    struct TraceTriangle {Vec a,e1,e2,normal;float area,offset;};
    struct DetailCone {Vec axis;float height=0,score=0;};
    unsigned build(unsigned start,unsigned count);
    void updateDetailCones();
    bool hit(Vec origin,Vec direction,float limit,Hit&)const;
    Vec radiance(Vec origin,Vec direction,unsigned bounce,std::uint32_t& rng,unsigned lightRays)const;
    Vec direct(Vec position,Vec normal,float offset,unsigned lightRays)const;
    void update(unsigned index,std::uint64_t& rays,const RTProbe* prepared=nullptr);
    Config config_; Field field_; std::vector<Probe> probes_;
    std::shared_ptr<const Snapshot> scene_; std::vector<unsigned> order_; std::vector<Node> nodes_;
    std::shared_ptr<const Snapshot> sceneInput_;
    std::vector<Bounds> auditChanges_;
    std::vector<TraceTriangle> traceTriangles_;
    std::vector<DetailCone> detailCones_;
    std::unique_ptr<HardwareGI> hardware_;
    std::uint64_t epoch_=0; double bvhMs_=0;
    double rtProbeMs_=0;
};
class WorldGI {
public:
    WorldGI(Config,Bounds); ~WorldGI();
    WorldGI(const WorldGI&)=delete; WorldGI& operator=(const WorldGI&)=delete;
    void request(std::shared_ptr<const Snapshot>,Vec camera,Vec forward);
    std::shared_ptr<const Field> take();
private:
    void run();
    Config config_; Bounds bounds_; std::atomic<bool> stop_{false};
    std::mutex mutex_; std::condition_variable cv_; std::thread worker_;
    std::shared_ptr<const Snapshot> pending_; std::shared_ptr<const Field> result_;
    Vec camera_,forward_; bool requested_=false;
};
std::array<float,9> basis(Vec);
Vec octDirection(float u,float v);
}

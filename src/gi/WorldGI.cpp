#include "WorldGI.h"
#include "HardwareGI.h"
#include "DependencyBounds.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <numeric>
#include <stdexcept>

namespace nc::gi {
using Clock=std::chrono::steady_clock;
static thread_local std::uint64_t tracedRays=0;
static thread_local Bounds* activeDependencies=nullptr;
struct DependencyScope {
    Bounds* previous;
    explicit DependencyScope(Bounds&bounds):previous(activeDependencies){activeDependencies=&bounds;}
    ~DependencyScope(){activeDependencies=previous;}
};
static void recordRay(Vec origin,Vec direction,float distance){
    if(activeDependencies){activeDependencies->add(origin);activeDependencies->add(origin+direction*std::max(0.f,distance));}
}
static double ms(Clock::time_point a){return std::chrono::duration<double,std::milli>(Clock::now()-a).count();}
static Vec bounded(Vec v,float cap=1e4f){return{std::clamp(v.x,0.f,cap),std::clamp(v.y,0.f,cap),std::clamp(v.z,0.f,cap)};}
float Vec::length()const{return std::sqrt(dot(*this));}
Vec Vec::unit()const{float l=length();return l>1e-9f?*this/l:Vec{0,1,0};}
void Bounds::add(Vec p){min={std::min(min.x,p.x),std::min(min.y,p.y),std::min(min.z,p.z)};max={std::max(max.x,p.x),std::max(max.y,p.y),std::max(max.z,p.z)};}
bool Bounds::contains(Vec p,float m)const{return p.x>=min.x-m&&p.y>=min.y-m&&p.z>=min.z-m&&p.x<=max.x+m&&p.y<=max.y+m&&p.z<=max.z+m;}
Vec Texture::sample(float u,float v)const{
    if(width<1||height<1||linear.size()!=std::size_t(width*height))return{1,1,1};
    int x=std::min(width-1,int((u-std::floor(u))*width)),y=std::min(height-1,int((v-std::floor(v))*height));
    return linear[y*width+x];
}
std::array<float,9> basis(Vec d){return{.282094792f,.488602512f*d.y,.488602512f*d.z,.488602512f*d.x,1.09254843f*d.x*d.y,1.09254843f*d.y*d.z,.315391565f*(3*d.z*d.z-1),1.09254843f*d.x*d.z,.546274215f*(d.x*d.x-d.y*d.y)};}
Vec octDirection(float u,float v){Vec d{u,v,1-std::abs(u)-std::abs(v)};if(d.z<0){d.x=(1-std::abs(v))*(u>=0?1:-1);d.y=(1-std::abs(u))*(v>=0?1:-1);}return d.unit();}
static std::array<float,2> oct(Vec d){d=d/(std::abs(d.x)+std::abs(d.y)+std::abs(d.z)+1e-10f);if(d.z<0)return{(1-std::abs(d.y))*(d.x>=0?1.f:-1.f),(1-std::abs(d.x))*(d.y>=0?1.f:-1.f)};return{d.x,d.y};}
Config Config::preset(Quality q){Config c;c.quality=q;switch(q){
case Quality::off:c.probesPerJob=0;break;
case Quality::low:c.spacing=3;c.rays=64;c.probesPerJob=8;c.jobMs=1.5f;c.targetGpuMs=1;c.updateHz=15;c.maxProbes=1024;break;
case Quality::medium:break;
case Quality::high:c.spacing=1.5f;c.rays=128;c.probesPerJob=24;c.jobMs=5;c.targetGpuMs=3;c.bounces=2;break;
case Quality::ultra:c.spacing=1;c.rays=256;c.probesPerJob=32;c.jobMs=8;c.targetGpuMs=5;c.maxProbes=4096;c.bounces=2;break;}return c;}
void Config::validate(){
    lightRays=std::clamp(lightRays,1u,8000u);
    smoothing=std::min(smoothing,3u);
    if(!std::isfinite(spacing)||!std::isfinite(jobMs)||!std::isfinite(targetGpuMs)||!std::isfinite(updateHz))throw std::invalid_argument("GI non-finite configuration");
    spacing=std::clamp(spacing,.5f,16.f);jobMs=std::clamp(jobMs,.25f,20.f);targetGpuMs=std::clamp(targetGpuMs,.25f,20.f);updateHz=std::clamp(updateHz,1.f,60.f);
    rays=std::clamp(rays,32u,512u);maxProbes=std::clamp(maxProbes,8u,4096u);bounces=std::clamp(bounces,1u,2u);probesPerJob=quality==Quality::off?0:std::clamp(probesPerJob,1u,64u);
}
static float visibility(const Field& f,int index,Vec point){
    auto row=f.atlas.data()+index*atlasWidth;Vec p{row[dataOffset].r,row[dataOffset].g,row[dataOffset].b};Vec delta=point-p;float distance=delta.length();auto uv=oct(delta.unit());
    float tx=(uv[0]*.5f+.5f)*depthSide-.5f,ty=(uv[1]*.5f+.5f)*depthSide-.5f;int x=int(std::floor(tx)),y=int(std::floor(ty));float fx=tx-x,fy=ty-y;
    auto tap=[&](int a,int b){if(a<0){a=0;b=7-b;}else if(a>7){a=7;b=7-b;}if(b<0){b=0;a=7-a;}else if(b>7){b=7;a=7-a;}return row[9+b*depthSide+a];};
    auto lerp=[](Texel a,Texel b,float f){return Texel{a.r*(1-f)+b.r*f,a.g*(1-f)+b.g*f,0,0};};
    auto m=lerp(lerp(tap(x,y),tap(x+1,y),fx),lerp(tap(x,y+1),tap(x+1,y+1),fx),fy);float difference=distance-m.r;
    if(difference<=.025f)return 1;
    float variance=std::max(m.g-m.r*m.r,.0001f);float v=variance/(variance+difference*difference);return v*v*v;
}
Vec Field::irradiance(Vec position,Vec normal)const{
    if(atlas.empty())return{};
    const auto last=origin+step*Vec{float(counts[0]-1),float(counts[1]-1),float(counts[2]-1)};
    // Match the GPU border continuation: exact map walls must not flicker
    // between valid irradiance and black because of interpolation round-off.
    const auto minimum=origin-Vec{.12f,.12f,.12f},maximum=last+Vec{.12f,.12f,.12f};
    const float outside=std::max({0.f,minimum.x-position.x,minimum.y-position.y,minimum.z-position.z,
        position.x-maximum.x,position.y-maximum.y,position.z-maximum.z});
    const float edge=std::clamp(outside/.12f,0.f,1.f),boundaryWeight=1-edge*edge*(3-2*edge);
    if(boundaryWeight<=0)return {};
    normal=normal.unit();Vec biased=position+normal*.06f;
    Vec g{(biased.x-origin.x)/step.x,(biased.y-origin.y)/step.y,(biased.z-origin.z)/step.z};int base[3];float frac[3];float coords[3]{g.x,g.y,g.z};
    for(int a=0;a<3;++a){float v=std::clamp(coords[a],0.f,float(counts[a]-1));base[a]=std::min(counts[a]-2,int(v));float f=v-base[a];frac[a]=f*f*(3-2*f);}
    auto sh=basis(normal);Vec sum{};float total=0;
    for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){int i=base[0]+x+counts[0]*(base[1]+y+counts[1]*(base[2]+z));auto r=atlas.data()+i*atlasWidth;if(r[dataOffset].a<=0)continue;
        float w=(x?frac[0]:1-frac[0])*(y?frac[1]:1-frac[1])*(z?frac[2]:1-frac[2]);Vec p{r[dataOffset].r,r[dataOffset].g,r[dataOffset].b};
        float facing=std::clamp(.5f+.5f*(p-position).unit().dot(normal),0.f,1.f);w*=std::max(.01f,facing*facing)*visibility(*this,i,biased);Vec e{};
        for(int k=0;k<9;++k)e=e+Vec{r[k].r,r[k].g,r[k].b}*sh[k];sum=sum+bounded(e)*w;total+=w;
    }return total>1e-5f?sum*(boundaryWeight/total):Vec{};
}
Solver::Solver(Config c,Bounds bounds):config_(c){
    config_.validate();float spacing=config_.spacing;Vec size=bounds.max-bounds.min;
    if(size.x<=0||size.y<=0||size.z<=0||size.length()>10000)throw std::invalid_argument("GI invalid volume");
    auto dimensions=[&]{return std::array<int,3>{std::max(2,int(std::ceil(size.x/spacing))),std::max(2,int(std::ceil(size.y/spacing))),std::max(2,int(std::ceil(size.z/spacing)))};};
    auto n=dimensions();while(std::uint64_t(n[0])*n[1]*n[2]>config_.maxProbes){spacing*=1.05f;n=dimensions();}
    field_.origin=bounds.min+Vec{.12f,.12f,.12f};field_.step={(size.x-.24f)/(n[0]-1),(size.y-.24f)/(n[1]-1),(size.z-.24f)/(n[2]-1)};field_.counts=n;
    for(int z=0;z<n[2];++z)for(int y=0;y<n[1];++y)for(int x=0;x<n[0];++x)probes_.push_back({field_.origin+field_.step*Vec{float(x),float(y),float(z)}});
    field_.atlas.resize(probes_.size()*atlasWidth);field_.metrics.totalProbes=unsigned(probes_.size());field_.metrics.atlasBytes=field_.atlas.size()*sizeof(Texel);
    field_.metrics.lightRays=config_.lightRays;
    if(config_.execution==Execution::hardwareRT){try{hardware_=std::make_unique<HardwareGI>();field_.metrics.tracing="gpu-rt";field_.metrics.device=hardware_->device();}catch(const std::exception&e){field_.metrics.fallback=e.what();config_.execution=Execution::cpu;}}
}
Solver::~Solver()=default;
void Solver::updateDetailCones(){
    detailCones_.clear();
    if(hardware_||config_.quality<Quality::medium||scene_->details.empty())return;
    const auto step=field_.step, origin=field_.origin;
    if(step.x<=0||step.y<=0||step.z<=0)return;
    detailCones_.resize(probes_.size());
    const auto count=field_.counts;
    // Rank by projected solid angle and source brightness. Limit each candidate
    // to nearby grid cells and reserve a single stratum in each probe's budget.
    const Vec reach=step*2.f;
    for(const auto& detail:scene_->details){
        const auto p=detail.center-origin;
        const float center[]{p.x,p.y,p.z}, spacing[]{step.x,step.y,step.z};
        int first[3],last[3];
        for(int a=0;a<3;++a){
            const float cell=center[a]/spacing[a];
            first[a]=int(std::clamp(std::ceil(cell-2.f),0.f,float(count[a])));
            last[a]=int(std::clamp(std::floor(cell+2.f),-1.f,float(count[a]-1)));
        }
        for(int z=first[2];z<=last[2];++z)for(int y=first[1];y<=last[1];++y)for(int x=first[0];x<=last[0];++x){
            const auto index=x+count[0]*(y+count[1]*z);
            const auto delta=detail.center-probes_[index].position;
            const float distance2=delta.dot(delta);
            if(distance2<=0)continue;
            const float angularRadius2=detail.radius*detail.radius/distance2;
            if(!(angularRadius2>1e-7f&&angularRadius2<.5f)||
               (delta.x/reach.x)*(delta.x/reach.x)+(delta.y/reach.y)*(delta.y/reach.y)+(delta.z/reach.z)*(delta.z/reach.z)>1.f)continue;
            const float height=angularRadius2/(1.f+std::sqrt(1.f-angularRadius2));
            const float brightness=detail.emission.dot({.2126f,.7152f,.0722f});
            const float score=height*(1.f+brightness);
            if(score>detailCones_[index].score)
                detailCones_[index]={delta/std::sqrt(distance2),height,score};
        }
    }
}
unsigned Solver::build(unsigned start,unsigned count){
    unsigned at=unsigned(nodes_.size());nodes_.push_back({});Bounds b,centres;
    for(unsigned i=start;i<start+count;++i){auto&t=scene_->triangles[order_[i]];b.add(t.a);b.add(t.b);b.add(t.c);centres.add((t.a+t.b+t.c)/3);}
    nodes_[at].box=b;if(count<=6){nodes_[at].start=start;nodes_[at].count=count;return at;}
    Vec extent=centres.max-centres.min;int axis=extent.y>extent.x?1:0;if(extent.z>(axis?extent.y:extent.x))axis=2;
    auto centroid=[&](unsigned i){auto&t=scene_->triangles[i];Vec c=(t.a+t.b+t.c)/3;return axis==0?c.x:axis==1?c.y:c.z;};
    unsigned mid=start+count/2;std::nth_element(order_.begin()+start,order_.begin()+mid,order_.begin()+start+count,[&](unsigned a,unsigned c){return centroid(a)<centroid(c);});
    unsigned left=build(start,count/2),right=build(mid,count-count/2);nodes_[at].left=left;nodes_[at].right=right;return at;
}
void Solver::scene(std::shared_ptr<const Snapshot> s){
    if(!s||s==sceneInput_)return;if(s->triangles.size()>200000||s->lights.size()>32||s->materials.size()>8192)throw std::invalid_argument("GI scene resource limit");
    auto t=Clock::now();bool first=!scene_;sceneInput_=s;
    // The worker coalesces requests. A latest light-only/material-only delta may
    // follow geometry revisions it never consumed; flags from just that last
    // capture are insufficient to reuse the old acceleration structures.
    const bool gap=scene_&&s->revision!=scene_->revision+1;
    if(gap){auto complete=std::make_shared<Snapshot>(*s);complete->geometryChanged=true;complete->materialsChanged=true;complete->lightingChanged=true;s=std::move(complete);}
    scene_=std::move(s);
    if(first||scene_->geometryChanged){
        order_.resize(scene_->triangles.size());
        std::iota(order_.begin(),order_.end(),0u);
        nodes_.clear();nodes_.reserve(order_.size()*2);
        if(!order_.empty())build(0,unsigned(order_.size()));
        traceTriangles_.clear();traceTriangles_.reserve(scene_->triangles.size());
        for(const auto& triangle:scene_->triangles){
            const Vec e1=triangle.b-triangle.a,e2=triangle.c-triangle.a;
            const auto cross=e1.cross(e2);
            const float area=cross.length();
            const float offset=triangle.detail?std::clamp(std::sqrt(area)*.01f,.0001f,.005f):.005f;
            traceTriangles_.push_back({triangle.a,e1,e2,area>1e-20f?cross/area:Vec{},area,offset});
        }
    }
    if(first||scene_->geometryChanged||scene_->materialsChanged)updateDetailCones();
    if(first||scene_->geometryChanged||scene_->materialsChanged)bvhMs_=ms(t);
    const bool dark=std::none_of(scene_->lights.begin(),scene_->lights.end(),[](const Light&l){return l.intensity>0;})&&std::none_of(scene_->materials.begin(),scene_->materials.end(),[](const Material&m){return m.emission.length()>0;});
    std::vector<Bounds> changes;bool unknown=false;
    if(!scene_->changedRegions.empty()){
        for(const auto&box:scene_->changedRegions){if(!validBounds(box))unknown=true;else addChangeRegion(changes,box);}
    }else if(validBounds(scene_->changed))changes.push_back(scene_->changed);
    else unknown=true;
    const bool global=first||gap||scene_->lightingChanged||unknown||dark;
    if(global)auditChanges_.clear();else for(const auto&box:changes)addChangeRegion(auditChanges_,box);
    field_.metrics.invalidatedProbes=field_.metrics.preservedProbes=0;++field_.metrics.sceneUpdates;
    for(std::size_t i=0;i<probes_.size();++i){auto&p=probes_[i];
        const bool affected=global||!p.dependenciesValid||affectedBy(p.dependencies,changes,config_.spacing*2);
        if(affected){
            if(p.priority<=1)p.dirtySince=epoch_;
            p.samples=0;p.priority=8;p.variation=1;p.auditPending=false;
            p.detailTransition=!global&&scene_->detailChangesOnly&&field_.atlas[i*atlasWidth+dataOffset].a>.5f;
            if(first||dark){std::fill_n(field_.atlas.begin()+i*atlasWidth,9,Texel{});field_.atlas[i*atlasWidth+dataOffset].a=0;}
            if(first||scene_->geometryChanged)p.depthValid=false;
            ++field_.metrics.invalidatedProbes;
        }else{
            // Do not reset coefficients, sample count, depth or convergence in
            // retained regions. Audits only follow scene changes, never cameras.
            if(p.priority<=1&&!p.preview)p.auditPending=true;
            ++field_.metrics.preservedProbes;
        }
    }
    field_.metrics.dependencyBytes=probes_.size()*sizeof(Bounds)*2+auditChanges_.capacity()*sizeof(Bounds)+detailCones_.capacity()*sizeof(DetailCone);
    field_.metrics.revision=scene_->revision;field_.metrics.triangles=unsigned(order_.size());field_.metrics.bvhMs=bvhMs_;field_.metrics.bvhBytes=nodes_.size()*sizeof(Node)+order_.size()*sizeof(unsigned)+traceTriangles_.size()*sizeof(TraceTriangle);
    if(hardware_){try{hardware_->scene(*scene_);}catch(const std::exception&e){hardware_.reset();config_.execution=Execution::cpu;field_.metrics.tracing="cpu";field_.metrics.fallback=e.what();}}
    if(hardware_)field_.metrics.triangles=unsigned(scene_->triangles.size());
}
static bool boxHit(const Bounds& b,Vec o,Vec d,float limit){float near=0,far=limit;float origin[]{o.x,o.y,o.z},dir[]{d.x,d.y,d.z},lo[]{b.min.x,b.min.y,b.min.z},hi[]{b.max.x,b.max.y,b.max.z};
    for(int a=0;a<3;++a){if(std::abs(dir[a])<1e-12f){if(origin[a]<lo[a]||origin[a]>hi[a])return false;continue;}float t0=(lo[a]-origin[a])/dir[a],t1=(hi[a]-origin[a])/dir[a];if(t0>t1)std::swap(t0,t1);near=std::max(near,t0);far=std::min(far,t1);if(near>far)return false;}return true;}
bool Solver::hit(Vec o,Vec d,float limit,Hit& out)const{
    ++tracedRays;
    if(nodes_.empty()){recordRay(o,d,limit);return false;}unsigned stack[64],top=0;stack[top++]=0;bool found=false;out.distance=limit;
    while(top){auto&n=nodes_[stack[--top]];if(!boxHit(n.box,o,d,out.distance))continue;
        if(!n.count){stack[top++]=n.left;stack[top++]=n.right;continue;}
        for(unsigned i=n.start;i<n.start+n.count;++i){unsigned index=order_[i];auto&t=traceTriangles_[index];Vec p=d.cross(t.e2);float det=t.e1.dot(p);if(std::abs(det)<=std::max(1e-20f,t.area*1e-7f))continue;float inv=1/det;Vec tv=o-t.a;float u=tv.dot(p)*inv;if(u<0||u>1)continue;Vec q=tv.cross(t.e1);float v=d.dot(q)*inv;if(v<0||u+v>1)continue;float distance=t.e2.dot(q)*inv;
            if(distance<=.00005f||distance>=out.distance)continue;Vec normal=t.normal;out={distance,u,v,index,normal,normal.dot(d)>0};found=true;
        }
    }recordRay(o,d,found?out.distance:limit);return found;
}
Vec Solver::direct(Vec p,Vec n,float bias,unsigned samples)const{
    Vec e{};for(auto&l:scene_->lights){Vec delta=l.type==LightType::directional?l.direction*-1:l.position-p;float distance=delta.length();Vec d=delta.unit();float nl=std::max(0.f,n.dot(d));if(nl<=0||l.intensity<=0)continue;
        float attenuation=1;if(l.type!=LightType::directional){if(l.range>0&&distance>=l.range)continue;float r=l.range>0?distance/l.range:0;attenuation=std::max(0.f,1-r*r*r*r)/std::max(.01f,distance*distance);}
        if(l.type==LightType::spot){float c=(d*-1).dot(l.direction);float cone=std::clamp((c-l.outer)/std::max(.0001f,l.inner-l.outer),0.f,1.f);attenuation*=cone*cone;}
        if(attenuation<=0)continue;Vec tangent=(std::abs(d.y)<.9f?Vec{0,1,0}:Vec{1,0,0}).cross(d).unit(),bitangent=d.cross(tangent);unsigned visible=0;
        for(unsigned s=0;s<samples;++s){float r=samples==1?0:std::sqrt((s+.5f)/samples),a=2.39996323f*s;Vec offset=(tangent*std::cos(a)+bitangent*std::sin(a))*(r*(l.type==LightType::directional?.002f:.04f));Vec direction=l.type==LightType::directional?(d+offset).unit():(delta+offset).unit();float limit=l.type==LightType::directional?1e5f:(delta+offset).length()-.01f;Hit blocker;if(!hit(p+n*bias,direction,limit,blocker))++visible;}
        e=e+l.color*(l.intensity*attenuation*nl*float(visible)/samples);
    }return e;
}
static float random(std::uint32_t& state){state=state*1664525u+1013904223u;return float(state>>8)/16777216.f;}
Vec Solver::radiance(Vec origin,Vec direction,unsigned bounce,std::uint32_t& rng,unsigned lightRays)const{
    Hit h;if(!hit(origin,direction,1e4f,h))return{};auto&t=scene_->triangles[h.triangle];if(t.material>=scene_->materials.size())return{};auto&m=scene_->materials[t.material];Vec n=h.back?h.normal*-1:h.normal,p=origin+direction*h.distance;
    Vec albedo=bounded(m.albedo,.95f);if(m.texture){float w=1-h.u-h.v;albedo=albedo*m.texture->sample(t.uv[0]*w+t.uv[2]*h.u+t.uv[4]*h.v,t.uv[1]*w+t.uv[3]*h.u+t.uv[5]*h.v);}
    albedo=albedo*(t.colors[0]*(1-h.u-h.v)+t.colors[1]*h.u+t.colors[2]*h.v);
    const float bias=traceTriangles_[h.triangle].offset;
    Vec result=m.emission+albedo*direct(p,n,bias,lightRays)/pi;
    if(bounce>1){float r=std::sqrt(random(rng)),phi=2*pi*random(rng);Vec tangent=(std::abs(n.y)<.9f?Vec{0,1,0}:Vec{1,0,0}).cross(n).unit();Vec bitangent=n.cross(tangent);Vec next=tangent*(r*std::cos(phi))+bitangent*(r*std::sin(phi))+n*std::sqrt(1-r*r);result=result+albedo*radiance(p+n*bias,next,bounce-1,rng,lightRays);}
    return bounded(result);
}
void Solver::update(unsigned index,std::uint64_t& rays,const RTProbe* prepared){
    // Probe directions and the angular filter never depend on the scene. Build
    // once instead of evaluating 4096 powers for every probe, every update.
    struct Kernel{std::array<Vec,depthCount> direction;std::array<std::array<float,depthCount>,depthCount> weight{};Kernel(){
        for(int k=0;k<depthCount;++k)direction[k]=octDirection(2*((k%depthSide+.5f)/depthSide)-1,2*((k/depthSide+.5f)/depthSide)-1);
        for(int k=0;k<depthCount;++k){float total=0;for(int j=0;j<depthCount;++j){weight[k][j]=std::pow(std::max(0.f,direction[k].dot(direction[j])),32.f);total+=weight[k][j];}for(auto&w:weight[k])w/=total;}
    }};
    static const Kernel kernel;
    auto&p=probes_[index];auto row=field_.atlas.data()+index*atlasWidth;std::array<Vec,9> sh{};unsigned back=0;float maxDistance=std::max({field_.step.x,field_.step.y,field_.step.z})*4;
    const bool auditing=p.auditPending&&p.priority<=1&&!p.preview;
    const bool oldInside=p.inside;
    std::array<Texel,atlasWidth> saved{};if(auditing)std::copy_n(row,atlasWidth,saved.begin());
    Bounds captured;if(p.depthValid)merge(captured,p.visibilityDependencies);captured.add(p.position);
    DependencyScope dependencies(captured);
    auto finishDependencies=[&](){
        const bool discovered=auditing&&(oldInside!=p.inside||affectedBy(captured,auditChanges_,config_.spacing*2));
        if(!p.dependenciesValid||!p.samples||discovered)p.dependencies=captured;else merge(p.dependencies,captured);
        p.dependenciesValid=true;p.auditPending=false;
        if(auditing&&!discovered){std::copy_n(saved.begin(),atlasWidth,row);p.inside=oldInside;p.updated=epoch_;p.priority=1;return false;}
        if(discovered)p.samples=0;
        return true;
    };
    const bool preview=p.samples==0;const unsigned sourceSamples=hardware_?std::min(8u,config_.lightRays):preview?std::min(4u,config_.lightRays):config_.lightRays;
    const unsigned desired=preview?32:p.samples>=8&&p.variation<.04f?std::max(32u,config_.rays/2):config_.rays;
    const unsigned rayBudget=hardware_?desired:std::min(desired,std::max(1u,16384u/(sourceSamples*std::max(1u,unsigned(scene_->lights.size())))));
    const auto seed=index*747796405u+std::uint32_t(epoch_)*2891336453u+1;RTProbe gpuResult;
    if(hardware_){try{gpuResult=prepared?*prepared:hardware_->probes({{p.position,maxDistance,rayBudget,sourceSamples,preview?1:config_.bounces,seed,unsigned((epoch_*8+index*7919ull)%config_.lightRays),config_.lightRays}}).front();tracedRays+=gpuResult.rays;merge(captured,gpuResult.dependencies);}catch(const std::exception&e){field_.metrics.fallback=e.what();field_.metrics.tracing="cpu";hardware_.reset();config_.execution=Execution::cpu;update(index,rays);return;}}
    if(!p.depthValid||auditing){std::array<float,depthCount> distances;
    if(hardware_){distances=gpuResult.distance;back=gpuResult.back;}else for(int k=0;k<depthCount;++k){Vec d=kernel.direction[k];Hit h;bool found=hit(p.position,d,maxDistance,h);float distance=found?h.distance:maxDistance;if(found&&h.back)++back;distances[k]=distance;++rays;}
    // Angular moment filtering accounts for depth variation across a texel's cone.
    // A constant epsilon variance incorrectly rejects grazing samples of the floor.
    for(int k=0;k<depthCount;++k){float mean=0,second=0;
        for(int j=0;j<depthCount;++j){float w=kernel.weight[k][j];mean+=w*distances[j];second+=w*distances[j]*distances[j];}
        row[9+k]={mean,second+.0001f,0,0};
    }
    p.inside=back>depthCount/2;p.depthValid=true;
    Bounds visibility;visibility.add(p.position);
    for(int k=0;k<depthCount;++k)visibility.add(p.position+kernel.direction[k]*distances[k]);
    p.visibilityDependencies=visibility;
    }
    // An air probe sees front faces. Most back faces means it is inside a solid.
    if(p.inside){if(!finishDependencies())return;row[dataOffset]={p.position.x,p.position.y,p.position.z,0};p.samples=64;p.preview=false;p.updated=epoch_;p.priority=1;return;}
    std::uint32_t rng=seed;float rotation=random(rng)*2*pi;
    if(hardware_)sh=gpuResult.sh;
    else {
        const DetailCone cone=detailCones_.empty()?DetailCone{}:detailCones_[index];
        const unsigned guided=cone.height>0&&rayBudget>=16?
            (preview?4u:config_.quality==Quality::ultra?12u:config_.quality==Quality::high?8u:4u):0u;
        const unsigned uniform=rayBudget-guided;
        const auto gather=[&](Vec direction,float solidAngle){
            const auto light=radiance(p.position,direction,preview?1:config_.bounces,rng,sourceSamples);
            const auto weights=basis(direction);
            for(int k=0;k<9;++k)sh[k]=sh[k]+light*(weights[k]*solidAngle);
            rays+=preview?1:config_.bounces;
        };
        // Integrate the sphere outside the cone, then the cone separately.
        // Rays in both strata still test actual geometry and visibility.
        const float jitter=guided?random(rng):.5f;
        for(unsigned i=0;i<uniform;++i){
            const float z=1-2*(i+jitter)/uniform;
            const float r=std::sqrt(std::max(0.f,1-z*z)),phi=2.39996323f*i+rotation;
            const Vec direction{r*std::cos(phi),r*std::sin(phi),z};
            if(!guided||direction.dot(cone.axis)<1.f-cone.height)gather(direction,4*pi/uniform);
        }
        if(guided){
            const auto tangent=(std::abs(cone.axis.y)<.9f?Vec{0,1,0}:Vec{1,0,0}).cross(cone.axis).unit();
            const auto bitangent=cone.axis.cross(tangent);
            for(unsigned i=0;i<guided;++i){
                const float height=cone.height*(i+jitter)/guided;
                const float radius=std::sqrt(height*(2-height)),phi=2.39996323f*i+rotation;
                gather(cone.axis*(1-height)+(tangent*std::cos(phi)+bitangent*std::sin(phi))*radius,2*pi*cone.height/guided);
            }
        }
    }
    if(!finishDependencies())return;
    Vec previous{row[0].r,row[0].g,row[0].b};float relative=(sh[0]*pi-previous).length()/std::max(.01f,previous.length());p.variation=p.samples?p.variation*.8f+std::min(relative,1.f)*.2f:1;
    float historyLimit=.92f; // Responsiveness is independent of the source sample target.
    float history=p.samples?std::min(historyLimit,float(p.samples)/float(p.samples+1)):0;
    // Replace history on major changes. A small object's local radiance
    // crosses two updates to ease motion without delaying visibility.
    if(p.priority>1||p.preview)history=0;
    if(p.detailTransition){
        history=preview?.35f:.15f;
        if(!preview)p.detailTransition=false;
    }
    for(int k=0;k<9;++k){float convolution=k==0?pi:k<4?2*pi/3:pi/4;Vec value=sh[k]*convolution;Texel old=row[k];row[k]={old.r*history+value.x*(1-history),old.g*history+value.y*(1-history),old.b*history+value.z*(1-history),0};}
    row[dataOffset]={p.position.x,p.position.y,p.position.z,1};p.samples=std::min(p.samples+1,64u);p.updated=epoch_;p.priority=1;p.preview=preview;
}
Field Solver::advance(Vec camera,Vec forward,const std::atomic<bool>* cancel){
    auto start=Clock::now();++epoch_;std::vector<std::pair<float,unsigned>> priorities;priorities.reserve(probes_.size());
    for(unsigned i=0;i<probes_.size();++i){auto&p=probes_[i];Vec delta=p.position-camera;float importance=1/(1+delta.length()*.1f);float visible=delta.unit().dot(forward.unit())>.1f?1.6f:1;float age=float(epoch_-p.updated);float score=p.priority*1000+(p.samples?0:20000)+(p.preview?10000:0)+age*8+importance*visible*80/(1+std::sqrt(float(p.samples)));priorities.emplace_back(-score,i);}
    // Aging uses scheduling turns, not a wall-clock deadline. Repeated movement
    // must not reset an already pending invalidation's age or starve distant work.
    const auto historyDeadline=std::max(std::uint64_t(config_.updateHz*2),std::uint64_t(2*probes_.size()/std::max(1u,field_.metrics.probes)));
    for(auto&entry:priorities){auto&p=probes_[entry.second];auto age=epoch_-p.dirtySince;if(p.priority>1&&age>std::uint64_t(config_.updateHz*2))entry.first=-1000000.f-float(age);if(p.priority>1&&age>historyDeadline)field_.atlas[entry.second*atlasWidth+dataOffset].a=0;}
    std::sort(priorities.begin(),priorities.end());unsigned count=0;std::uint64_t rays=0;
    bool cold=std::any_of(probes_.begin(),probes_.end(),[](const Probe&p){return p.samples==0||p.preview;});unsigned limit=hardware_?256u:cold?std::min(64u,config_.probesPerJob*4):config_.probesPerJob;
    if(scene_&&limit>0){
        // Each job owns disjoint probe rows; scene/BVH stay immutable until both
        // workers finish. Keep the same wall-clock budget and at most two lanes.
        std::vector<unsigned> selected;selected.reserve(limit);
        // Retained history gets a bounded, lower-priority verification sweep.
        // It must not consume every dirty slot or silently remain unaudited.
        unsigned audits=0;const unsigned auditLimit=std::max(1u,config_.probesPerJob/4);
        for(auto entry:priorities){auto&p=probes_[entry.second];
            if(p.auditPending&&p.priority<=1&&!p.preview){if(audits>=auditLimit)continue;++audits;}
            else{if(p.priority==1&&!p.preview&&p.samples>=64)continue;if(p.priority==1&&p.samples>=16u&&p.variation<.04f&&epoch_-p.updated<unsigned(config_.updateHz))continue;}
            selected.push_back(entry.second);if(selected.size()>=limit)break;}
        if(hardware_&&!selected.empty()&&!(cancel&&cancel->load())){
            // One submission for many workgroups, with a bounded amount of
            // source sampling per pass. Never trade away angular coverage.
            const double dispatchBudget=std::min(double(config_.jobMs),double(config_.targetGpuMs)*.5);
            double submittedMs=0;std::size_t at=0;
            while(at<selected.size()&&hardware_&&!(cancel&&cancel->load())){
                if(at&&(ms(start)>=config_.jobMs||submittedMs>=dispatchBudget))break;
                unsigned batchLimit=rtProbeMs_>0?unsigned(std::clamp((dispatchBudget-submittedMs)/rtProbeMs_,1.,32.)):32u;
                auto end=std::min(selected.size(),at+batchLimit);
                std::vector<RTRequest> jobs;for(auto i=at;i<end;++i){auto index=selected[i];auto&p=probes_[index];bool preview=p.samples==0;unsigned desired=preview?32:p.samples>=8&&p.variation<.04f?std::max(32u,config_.rays/2):config_.rays;
                    jobs.push_back({p.position,std::max({field_.step.x,field_.step.y,field_.step.z})*4,desired,std::min(8u,config_.lightRays),preview?1:config_.bounces,index*747796405u+std::uint32_t(epoch_)*2891336453u+1,unsigned((epoch_*8+index*7919ull)%config_.lightRays),config_.lightRays});}
                try{auto results=hardware_->probes(jobs);double elapsed=hardware_->probeGpuMs();if(elapsed>0){double cost=elapsed/jobs.size();submittedMs+=elapsed;rtProbeMs_=rtProbeMs_>0?rtProbeMs_*.7+cost*.3:cost;}else submittedMs=dispatchBudget;auto before=tracedRays;
                    for(std::size_t i=0;i<jobs.size();++i)update(selected[at+i],rays,&results[i]);count+=unsigned(jobs.size());rays+=tracedRays-before;at=end;
                }catch(const std::exception&e){field_.metrics.fallback=e.what();field_.metrics.tracing="cpu";hardware_.reset();config_.execution=Execution::cpu;}
            }
        }
        if(!hardware_){
        std::atomic<unsigned> next{0},completed{0};std::atomic<std::uint64_t> totalRays{0};
        auto work=[&]{auto before=tracedRays;std::uint64_t ignored=0;while(!(cancel&&cancel->load())){unsigned at=next.fetch_add(1);if(at>=selected.size())break;if(at>0&&ms(start)>=config_.jobMs)break;update(selected[at],ignored);++completed;}totalRays.fetch_add(tracedRays-before);};
        if(!hardware_&&config_.quality==Quality::ultra&&std::thread::hardware_concurrency()>=4&&selected.size()>1){auto helper=std::async(std::launch::async,work);work();helper.get();}else work();
        count=completed.load();rays=totalRays.load();
        }
    }
    field_.metrics.pendingProbes=unsigned(std::count_if(probes_.begin(),probes_.end(),[](const Probe&p){return p.priority>1;}));
    field_.metrics.convergedProbes=unsigned(std::count_if(probes_.begin(),probes_.end(),[](const Probe&p){return p.samples>=64&&!p.preview;}));
    field_.metrics.pendingAudits=unsigned(std::count_if(probes_.begin(),probes_.end(),[](const Probe&p){return p.auditPending;}));
    if(!field_.metrics.pendingAudits)auditChanges_.clear();
    field_.metrics.initializedProbes=unsigned(std::count_if(probes_.begin(),probes_.end(),[](const Probe&p){return p.samples>0;}));
    field_.metrics.refinedProbes=unsigned(std::count_if(probes_.begin(),probes_.end(),[](const Probe&p){return p.samples>0&&!p.preview;}));
    field_.metrics.probes=count;field_.metrics.rays=rays;field_.metrics.serial=epoch_;field_.metrics.traceMs=ms(start);field_.metrics.bvhMs=bvhMs_;bvhMs_=0;return field_;
}
WorldGI::WorldGI(Config c,Bounds b):config_(c),bounds_(b){config_.validate();if(config_.quality!=Quality::off)worker_=std::thread([this]{run();});}
WorldGI::~WorldGI(){stop_=true;cv_.notify_one();if(worker_.joinable())worker_.join();}
void WorldGI::request(std::shared_ptr<const Snapshot> s,Vec c,Vec f){if(!worker_.joinable())return;{std::lock_guard<std::mutex> lock(mutex_);pending_=std::move(s);camera_=c;forward_=f;requested_=true;}cv_.notify_one();}
std::shared_ptr<const Field> WorldGI::take(){std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);if(!lock)return{};auto out=std::move(result_);return out;}
void WorldGI::run(){
    // A selected mod map can replace the provisional room before any tracing
    // request. Do not allocate its probe field / Vulkan device just to destroy
    // them during that transition.
    std::unique_ptr<Solver> solver;std::uint64_t failedRevision=~std::uint64_t(0);while(!stop_){std::shared_ptr<const Snapshot> snapshot;Vec camera,forward;
        {std::unique_lock<std::mutex> lock(mutex_);cv_.wait(lock,[&]{return stop_||requested_;});if(stop_)break;snapshot=pending_;camera=camera_;forward=forward_;requested_=false;}
        if(!snapshot||snapshot->revision==failedRevision)continue;
        std::shared_ptr<Field> result;
        try{if(!solver)solver=std::make_unique<Solver>(config_,bounds_);solver->scene(snapshot);result=std::make_shared<Field>(solver->advance(camera,forward,&stop_));}
        catch(const std::exception&e){failedRevision=snapshot->revision;result=std::make_shared<Field>();result->metrics.revision=snapshot->revision;result->error=e.what();}
        {std::lock_guard<std::mutex> lock(mutex_);if(!stop_&&pending_&&pending_->revision==result->metrics.revision)result_=std::move(result);}
    }
}
}

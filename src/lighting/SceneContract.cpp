#include "lighting/SceneContract.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace nc::lighting {
namespace {
bool finite(float v) { return std::isfinite(v); }
bool finite(Vec3 v) { return finite(v.x) && finite(v.y) && finite(v.z); }
bool finite(Color v) { return finite(v.r)&&finite(v.g)&&finite(v.b)&&finite(v.a); }
bool unit(float v) { return finite(v) && v>=0 && v<=1; }
bool nonnegative(Vec3 v) { return finite(v)&&v.x>=0&&v.y>=0&&v.z>=0; }
bool equal(Vec3 a, Vec3 b) { return a.x==b.x&&a.y==b.y&&a.z==b.z; }
bool equal(Color a, Color b) { return a.r==b.r&&a.g==b.g&&a.b==b.b&&a.a==b.a; }
using TexturePtr = std::shared_ptr<const gi::Texture>;
bool equal(const TexturePtr& a, const TexturePtr& b) {
    if(a==b) return true;
    if(!a||!b||a->width!=b->width||a->height!=b->height||a->linear.size()!=b->linear.size()) return false;
    for(std::size_t i=0;i<a->linear.size();++i) if(!equal(a->linear[i],b->linear[i])) return false;
    return true;
}
bool valid(const TexturePtr& t) {
    if(!t) return true;
    if(t->width<=0||t->height<=0) return false;
    const auto w=static_cast<std::size_t>(t->width), h=static_cast<std::size_t>(t->height);
    if(w>std::numeric_limits<std::size_t>::max()/h || w*h>maxTextureTexels || w*h!=t->linear.size()) return false;
    return std::all_of(t->linear.begin(),t->linear.end(),[](Vec3 v){return finite(v);});
}
bool valid(const PbrMaterial& m) {
    // Both unlit values are valid; unlit never bypasses factor/texture validation.
    return finite(m.baseColor)&&unit(m.baseColor.r)&&unit(m.baseColor.g)&&unit(m.baseColor.b)&&unit(m.baseColor.a)
        &&unit(m.metallic)&&unit(m.roughness)&&nonnegative(m.emission)
        &&finite(m.normalScale)&&m.normalScale>=0&&unit(m.occlusionStrength)&&unit(m.alphaCutoff)
        &&(m.alphaMode==AlphaMode::opaque||m.alphaMode==AlphaMode::mask||m.alphaMode==AlphaMode::blend)
        &&valid(m.baseColorTexture)&&valid(m.metallicRoughnessTexture)&&valid(m.normalTexture)
        &&valid(m.occlusionTexture)&&valid(m.emissionTexture);
}
bool equal(const PbrMaterial& a, const PbrMaterial& b) {
    return equal(a.baseColor,b.baseColor)&&a.metallic==b.metallic&&a.roughness==b.roughness
        &&equal(a.emission,b.emission)&&a.normalScale==b.normalScale&&a.occlusionStrength==b.occlusionStrength
        &&a.alphaMode==b.alphaMode&&a.alphaCutoff==b.alphaCutoff&&a.doubleSided==b.doubleSided&&a.unlit==b.unlit
        &&equal(a.baseColorTexture,b.baseColorTexture)&&equal(a.metallicRoughnessTexture,b.metallicRoughnessTexture)
        &&equal(a.normalTexture,b.normalTexture)&&equal(a.occlusionTexture,b.occlusionTexture)
        &&equal(a.emissionTexture,b.emissionTexture);
}
bool equal(Participation a, Participation b) {
    return a.visible==b.visible&&a.castsShadows==b.castsShadows&&a.receivesShadows==b.receivesShadows&&a.transport==b.transport;
}
Change difference(const SceneInstance& a, const SceneInstance& b) {
    Change c;
    c.geometryChanged=a.instance.mesh!=b.instance.mesh||a.instance.geometryRevision!=b.instance.geometryRevision;
    c.transformChanged=a.instance.transform.m!=b.instance.transform.m;
    c.materialChanged=a.instance.materialRevision!=b.instance.materialRevision||!equal(a.instance.material,b.instance.material);
    c.participationChanged=!equal(a.instance.participation,b.instance.participation);
    c.metadataChanged=a.instance.mobility!=b.instance.mobility||a.instance.sourceId!=b.instance.sourceId||a.instance.submeshId!=b.instance.submeshId;
    return c;
}
bool changed(const Change& c) {
    return c.geometryChanged||c.transformChanged||c.materialChanged||c.participationChanged||c.metadataChanged;
}
void add(Bounds& b, Vec3 v) {
    b.min={std::min(b.min.x,v.x),std::min(b.min.y,v.y),std::min(b.min.z,v.z)};
    b.max={std::max(b.max.x,v.x),std::max(b.max.y,v.y),std::max(b.max.z,v.z)};
}
bool worldBounds(const Instance& i, Bounds& b) {
    for(float v:i.transform.m) if(!finite(v)) return false;
    const auto& local=i.mesh->bounds();
    bool first=true;
    for(unsigned mask=0;mask<8;++mask) {
        Vec3 p=i.transform.point({mask&1?local.max.x:local.min.x,mask&2?local.max.y:local.min.y,mask&4?local.max.z:local.min.z});
        if(!finite(p)) return false;
        if(first) {b={p,p};first=false;} else add(b,p);
    }
    return true;
}
void freeze(PbrMaterial& m) {
    // Never retain external mutable aliases. This is an owned RGB resource snapshot,
    // independent of engine/GPU lifetime. Mesh storage is already immutable by API.
    auto copy=[](TexturePtr& t){if(t)t=std::make_shared<const gi::Texture>(*t);};
    copy(m.baseColorTexture);copy(m.metallicRoughnessTexture);copy(m.normalTexture);
    copy(m.occlusionTexture);copy(m.emissionTexture);
}
} // namespace

Mesh::Mesh(std::vector<Vertex> v,std::vector<std::uint32_t> i,Bounds b)
    :vertices_(std::move(v)),indices_(std::move(i)),bounds_(b) {}
std::shared_ptr<const Mesh> Mesh::create(const std::vector<Vertex>& vertices,
    const std::vector<std::uint32_t>& indices,std::string* error) {
    auto fail=[&](const char* text)->std::shared_ptr<const Mesh>{if(error)*error=text;return {};};
    if(vertices.empty()||indices.empty()||indices.size()%3) return fail("Mesh requires vertices and complete indexed triangles");
    if(vertices.size()>maxMeshVertices||indices.size()>maxMeshIndices) return fail("Mesh source resource limit exceeded");
    Bounds b{vertices.front().position,vertices.front().position};
    for(const auto& v:vertices) {
        if(!finite(v.position)||!finite(v.normal)||!finite(v.uv.x)||!finite(v.uv.y)||!finite(v.color)
            ||!unit(v.color.r)||!unit(v.color.g)||!unit(v.color.b)||!unit(v.color.a))
            return fail("Mesh attributes must be finite; vertex colour must be in [0,1]");
        add(b,v.position);
    }
    for(auto index:indices) if(index>=vertices.size()) return fail("Mesh index out of bounds");
    if(error)error->clear();
    return std::shared_ptr<const Mesh>(new Mesh(vertices,indices,b));
}
Vec3 Transform::point(Vec3 p) const {
    // Double intermediates avoid false float overflow when large terms cancel.
    auto row=[&](int k){return static_cast<float>(double(m[k])*p.x+double(m[k+1])*p.y+double(m[k+2])*p.z+m[k+3]);};
    return {row(0),row(4),row(8)};
}
SceneRegistry::SceneRegistry():snapshot_(std::make_shared<const Snapshot>()) {}
UpdateResult SceneRegistry::upsert(std::uint64_t id,const Instance& input) {
    auto fail=[](const char* error){return UpdateResult{false,{},error};};
    if(!input.mesh) return fail("Instance requires immutable mesh");
    if(staged_.find(id)==staged_.end()&&staged_.size()>=maxSceneInstances)
        return fail("Scene instance source quota exceeded");
    if(!valid(input.material)) return fail("Invalid PBR factors or texture data");
    if(input.mobility!=Mobility::staticGeometry&&input.mobility!=Mobility::dynamicGeometry&&input.mobility!=Mobility::deforming)
        return fail("Invalid mobility");
    Bounds bounds;
    if(!worldBounds(input,bounds)) return fail("Transform or transformed bounds are not finite");
    auto existing=staged_.find(id);
    if(existing!=staged_.end()) {
        SceneInstance candidate{existing->second.key,input,bounds};
        if(!changed(difference(existing->second,candidate))) return {true,existing->second.key,{}};
        freeze(candidate.instance.material);
        existing->second=std::move(candidate);
        return {true,existing->second.key,{}};
    }
    auto previous=generations_.find(id);
    const auto generation=previous==generations_.end()?0:previous->second;
    if(generation==std::numeric_limits<std::uint64_t>::max()) return fail("Instance generation exhausted");
    SceneInstance candidate{{id,generation+1},input,bounds};
    freeze(candidate.instance.material);
    staged_.emplace(id,std::move(candidate));
    generations_[id]=generation+1;
    return {true,{id,generation+1},{}};
}
bool SceneRegistry::remove(InstanceKey key) {
    auto it=staged_.find(key.id);
    if(it==staged_.end()||it->second.key!=key) return false;
    staged_.erase(it);return true;
}
Commit SceneRegistry::commit() {
    std::vector<Change> changes;
    auto old=snapshot_->instances.begin();auto next=staged_.begin();
    while(old!=snapshot_->instances.end()||next!=staged_.end()) {
        Change c;
        if(next==staged_.end()||(old!=snapshot_->instances.end()&&old->key.id<next->first)) {
            c.before=*old++;
        } else if(old==snapshot_->instances.end()||next->first<old->key.id) {
            c.after=next++->second;
        } else {
            c=difference(*old,next->second);
            if(!changed(c)&&old->key==next->second.key) {++old;++next;continue;}
            c.before=*old++;c.after=next++->second;
        }
        if(!c.before||!c.after||c.before->key!=c.after->key)
            c.geometryChanged=c.transformChanged=c.materialChanged=c.participationChanged=c.metadataChanged=true;
        const bool transport=(c.before&&c.before->instance.participation.transport)||(c.after&&c.after->instance.participation.transport);
        const bool deformationSupportChanged=c.before&&c.after&&
            ((c.before->instance.mobility==Mobility::deforming)!=(c.after->instance.mobility==Mobility::deforming));
        c.requiresDependentTransportInvalidation=transport&&(c.geometryChanged||c.transformChanged||c.materialChanged||c.participationChanged||deformationSupportChanged);
        changes.push_back(std::move(c));
    }
    if(changes.empty())return {snapshot_,{}};
    if(snapshot_->revision==std::numeric_limits<std::uint64_t>::max())
        throw std::overflow_error("Scene revision exhausted");
    auto published=std::make_shared<Snapshot>();
    published->revision=snapshot_->revision+1;
    published->instances.reserve(staged_.size());
    for(const auto& entry:staged_)published->instances.push_back(entry.second);
    for(auto& c:changes)c.revision=published->revision;
    snapshot_=std::move(published);
    return {snapshot_,std::move(changes)};
}
} // namespace nc::lighting

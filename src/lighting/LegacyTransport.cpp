#include "LegacyTransport.h"
#include "gi/DependencyBounds.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace nc::lighting {
namespace {
bool same(Vec3 a,Vec3 b){return a.x==b.x&&a.y==b.y&&a.z==b.z;}
bool same(const gi::Light&a,const gi::Light&b){
    return a.type==b.type&&same(a.position,b.position)&&same(a.direction,b.direction)
        &&same(a.color,b.color)&&a.intensity==b.intensity&&a.range==b.range
        &&a.inner==b.inner&&a.outer==b.outer;
}
bool sameLights(const std::vector<gi::Light>&a,const std::vector<gi::Light>&b){
    return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin(),[](auto&a,auto&b){return same(a,b);});
}
bool geometryChange(const Change&c){
    if(c.before&&c.after&&c.before->instance.material.alphaMode!=c.after->instance.material.alphaMode)return true;
    return !c.before||!c.after||c.geometryChanged||c.transformChanged||c.participationChanged||c.metadataChanged;
}
bool small(const Bounds& bounds){
    const auto extent=bounds.max-bounds.min;
    return std::max({extent.x,extent.y,extent.z})<=.25f;
}
}
const TransportCapture& LegacyTransport::capture(const Commit& commit,const std::vector<gi::Light>& lights){
    if(!commit.snapshot)throw std::invalid_argument("lighting snapshot missing");
    if(visual_==commit.snapshot&&result_.scene&&sameLights(result_.scene->lights,lights))return result_;
    for(const auto&l:lights){
        if(l.type!=gi::LightType::point&&l.type!=gi::LightType::spot&&l.type!=gi::LightType::directional)
            throw std::invalid_argument("invalid legacy light type");
        auto finite=[](Vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);};
        if(!finite(l.position)||!finite(l.direction)||!finite(l.color)||!std::isfinite(l.intensity)
            ||!std::isfinite(l.range)||!std::isfinite(l.inner)||!std::isfinite(l.outer))
            throw std::invalid_argument("non-finite legacy light");
    }
    auto next=std::make_shared<gi::Snapshot>();
    TransportCapture output;
    next->lights=lights;
    next->revision=revision_+1;
    next->lightingChanged=!result_.scene||!sameLights(result_.scene->lights,lights);
    // A skipped commit has no complete delta. Conservatively rebuild and refresh
    // all dependencies instead of trusting just the most recent changed bounds.
    bool gap=visual_&&commit.snapshot->revision!=visual_->revision+1&&visual_!=commit.snapshot;
    next->geometryChanged=!visual_||gap||std::any_of(commit.changes.begin(),commit.changes.end(),geometryChange);
    next->materialsChanged=!visual_||gap||std::any_of(commit.changes.begin(),commit.changes.end(),[](const Change&c){return c.materialChanged||!c.before||!c.after;});
    next->detailChangesOnly=!gap&&!next->lightingChanged&&!commit.changes.empty()&&
        std::all_of(commit.changes.begin(),commit.changes.end(),[](const auto& change){
            return (!change.before||small(change.before->bounds))&&(!change.after||small(change.after->bounds));
        });
    for(const auto&c:commit.changes){
        if(c.before){next->changed.add(c.before->bounds.min);next->changed.add(c.before->bounds.max);gi::addChangeRegion(next->changedRegions,{c.before->bounds.min,c.before->bounds.max});}
        if(c.after){next->changed.add(c.after->bounds.min);next->changed.add(c.after->bounds.max);gi::addChangeRegion(next->changedRegions,{c.after->bounds.min,c.after->bounds.max});}
    }
    if(gap)for(const auto&i:commit.snapshot->instances){next->changed.add(i.bounds.min);next->changed.add(i.bounds.max);}
    for(const auto&entry:commit.snapshot->instances){
        const auto&i=entry.instance;const auto&m=i.material;
        if(!i.participation.transport||!i.participation.visible)continue;
        auto report=[&](const char*code){output.diagnostics.push_back({entry.key,code});};
        if(i.mobility==Mobility::deforming){report("deformation_requires_proxy");continue;}
        if(m.alphaMode!=AlphaMode::opaque){report("alpha_transport_unavailable");continue;}
        if(m.normalTexture)report("normal_map_geometric_fallback");
        if(m.metallicRoughnessTexture)report("metallic_roughness_map_factor_fallback");
        if(m.emissionTexture)report("emission_map_factor_fallback");
        if(m.occlusionTexture)report("occlusion_map_not_used_for_transport");
        if(next->materials.size()>=8192||next->triangles.size()+i.mesh->indices().size()/3>200000)
            throw std::runtime_error("legacy GI scene resource limit");
        gi::Material material;
        material.albedo=Vec3{m.baseColor.r,m.baseColor.g,m.baseColor.b}*(1-m.metallic);
        material.emission=m.emission;material.texture=m.baseColorTexture;
        if(m.unlit){material.albedo={};material.emission={};}
        const auto materialId=unsigned(next->materials.size());next->materials.push_back(std::move(material));
        const auto extent=entry.bounds.max-entry.bounds.min;
        const bool detail=small(entry.bounds);
        if(detail&&extent.length()>0)
            next->details.push_back({entry.bounds.min+extent*.5f,extent.length()*.5f,next->materials[materialId].emission});
        const auto&vertices=i.mesh->vertices();const auto&indices=i.mesh->indices();
        for(std::size_t at=0;at<indices.size();at+=3){
            const auto&a=vertices[indices[at]],&b=vertices[indices[at+1]],&c=vertices[indices[at+2]];
            gi::Triangle t{i.transform.point(a.position),i.transform.point(b.position),i.transform.point(c.position),
                {a.uv.x,a.uv.y,b.uv.x,b.uv.y,c.uv.x,c.uv.y},materialId,detail};
            t.colors={Vec3{a.color.r,a.color.g,a.color.b},Vec3{b.color.r,b.color.g,b.color.b},Vec3{c.color.r,c.color.g,c.color.b}};
            next->triangles.push_back(t);
        }
    }
    // Keep the legacy solver's own resource ceiling separate from the future
    // logical-light registry. This adapter is not a new public light limit.
    if(lights.size()>32)throw std::runtime_error("legacy GI light budget exceeded");
    output.scene=std::move(next);
    result_=std::move(output);visual_=commit.snapshot;++revision_;
    return result_;
}
}

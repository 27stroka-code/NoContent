#include "color/Color.h"
#include "WorldView.h"
#include "WorldGIRender.h"
#include "ShaderSDK.h"
#include "platform/GraphicsCapabilities.h"
#include <iostream>
#include "component/MeshComponent.h"
#include "component/Body3DComponent.h"
#include "texture/TextureData.h"
#include "pool/TextureDataPool.h"
#include "subsystem/MeshSystem.h"
#include <cmath>
#include <algorithm>
#include <tuple>

#include "LightingStyle.h"
namespace nc {
namespace {
doriax::Vector3 vec(Position p){return {float(p.x),float(p.y),float(p.z)};}

class SurfaceMesh {
    using Attribute = doriax::AttributeType;
    doriax::MeshComponent& mesh_;
    doriax::Attribute *position_,*normal_,*uv_,*color_,*index_;
public:
    explicit SurfaceMesh(doriax::Shape& shape)
        : mesh_(shape.getComponent<doriax::MeshComponent>()),
          position_(mesh_.buffer.getAttribute(Attribute::POSITION)),
          normal_(mesh_.buffer.getAttribute(Attribute::NORMAL)),
          uv_(mesh_.buffer.getAttribute(Attribute::TEXCOORD1)),
          color_(mesh_.buffer.getAttribute(Attribute::COLOR)),
          index_(mesh_.indices.getAttribute(Attribute::INDEX)){
        mesh_.buffer.clear();
        mesh_.indices.clear();
        mesh_.vertexCount=0;
    }
    uint16_t vertex(doriax::Vector3 p,doriax::Vector3 normal,doriax::Vector2 uv,float tone=1,float coolShade=0){
        mesh_.buffer.addVector3(position_,p);
        mesh_.buffer.addVector3(normal_,normal);
        mesh_.buffer.addVector2(uv_,uv);
        const doriax::Vector3 tint=doriax::Vector3(1,1,1)*(1-coolShade)
            +doriax::Vector3(.025f,.045f,.085f)*coolShade;
        mesh_.buffer.addVector4(color_,{tone*tint.x,tone*tint.y,tone*tint.z,1});
        return uint16_t(mesh_.vertexCount++);
    }
    void triangle(uint16_t a,uint16_t b,uint16_t c){
        for(auto index:{a,b,c})mesh_.indices.addUInt16(index_,index);
    }
    void finish(doriax::Scene& scene){
        scene.getSystem<doriax::MeshSystem>()->calculateMeshAABB(mesh_);
        mesh_.needUpdateBuffer=true;
    }
};

std::unique_ptr<doriax::Shape> surfaceShape(doriax::Scene& scene,const ModManifest& mod,
                                           const std::string& path,Position origin,bool scatter){
    const auto key="heightfield:"+mod.files->source()+"/"+path;
    auto shape=std::make_unique<doriax::Shape>(&scene);
    shape->createBox(1,1,1);
    shape->setPosition(vec(origin));
    shape->setCastShadows(!scatter);
    shape->setFaceCulling(!scatter);
    if(auto cached=doriax::TextureDataPool::get(key)){
        auto image=cached->at(0);
        image.setDataOwned(false);
        shape->setTexture(key,image);
    }else{
        std::vector<std::uint8_t> bytes;
        try{bytes=mod.files->readBytes(path);}catch(const std::exception&){return nullptr;}
        if(bytes.size()<24||bytes.size()>4*1024*1024||bytes[0]!=137||
           bytes[1]!='P'||bytes[2]!='N'||bytes[3]!='G')return nullptr;
        auto dimension=[&](int i){
            return (unsigned(bytes[i])<<24)|(unsigned(bytes[i+1])<<16)|
                   (unsigned(bytes[i+2])<<8)|unsigned(bytes[i+3]);
        };
        if(dimension(16)>2048||dimension(20)>2048)return nullptr;
        doriax::TextureData image(bytes.data(),unsigned(bytes.size()));
        if(!image.getData()||image.getWidth()<=0||image.getHeight()<=0)return nullptr;
        shape->setTexture(key,image);
        if(auto stored=doriax::TextureDataPool::get(key))stored->at(0).setDataOwned(true);
    }
    auto material=shape->getMaterial();
    material.metallicFactor=0;
    material.roughnessFactor=.95f;
    material.baseColorTexture.setWrapU(doriax::TextureWrap::REPEAT);
    material.baseColorTexture.setWrapV(doriax::TextureWrap::REPEAT);
    material.baseColorTexture.setMinFilter(doriax::TextureFilter::LINEAR_MIPMAP_LINEAR);
    shape->setMaterial(material);
    return shape;
}

struct ScatterRandom {
    std::uint32_t state;

    float unit(){
        state^=state<<13;
        state^=state>>17;
        state^=state<<5;
        return float(state>>8)*(1.f/16777216.f);
    }
};

float scatterFraction(const ScatterFalloff& profile,float distance){
    for(std::size_t i=0;i<profile.bands.size();++i){
        const auto& band=profile.bands[i];
        const auto start=band.radius-profile.transition,end=band.radius+profile.transition;
        if(distance>=end)continue;
        if(distance<=start)return float(band.fraction);
        const auto next=i+1<profile.bands.size()?profile.bands[i+1].fraction:0;
        const double t=(distance-start)/(end-start);
        return float(band.fraction+(next-band.fraction)*t*t*(3-2*t));
    }
    return 0;
}

// Stratification avoids unintentional bare bands and keeps tile geometry deterministic.
struct ScatterSamples {
    ScatterSamples(float width,float depth,double density,std::uint32_t seed)
        : count(unsigned(std::round(density*width*depth))),
          columns(std::max(1u,unsigned(std::ceil(std::sqrt(count*width/depth))))),
          rows(std::max(1u,(count+columns-1)/columns)), width(width), depth(depth), random{seed|1u} {}

    float unit(){return random.unit();}

    doriax::Vector2 position(unsigned i){
        return {(i%columns+unit())*width/columns,(i/columns+unit())*depth/rows};
    }

    const unsigned count,columns,rows;
    const float width,depth;
    ScatterRandom random;
};

bool buildRegionSurface(doriax::Scene& scene,const ModManifest& mod,const RegionSurface& grid,
                        std::unique_ptr<doriax::Shape>& terrain,std::unique_ptr<doriax::Shape>& scatter,
                        std::unique_ptr<doriax::Shape>& scatterCasters,
                        std::vector<std::array<Position,3>>& faces){
    const unsigned nx=grid.columns,nz=grid.rows;
    const float step=float(grid.step);
    const float width=(nx-1)*step,depth=(nz-1)*step;
    const auto height=[&](unsigned x,unsigned z){return grid.heights[z*nx+x];};
    const auto sampledHeight=[&](float x,float z){
        const unsigned ix=std::min(unsigned(x/step),nx-2),iz=std::min(unsigned(z/step),nz-2);
        const float u=x/step-ix,v=z/step-iz;
        const double a=height(ix,iz),c=height(ix+1,iz+1);
        return float(u>v?a*(1-u)+height(ix+1,iz)*(u-v)+c*v:a*(1-v)+height(ix,iz+1)*(v-u)+c*u);
    };
    const auto point=[&](unsigned index){
        return Position{grid.origin.x+(index%nx)*grid.step,
                        grid.origin.y+grid.heights[index],grid.origin.z+(index/nx)*grid.step};
    };
    std::optional<SurfaceMesh> surface;
    if(!grid.texture.empty()){
        terrain=surfaceShape(scene,mod,grid.texture,grid.origin,false);
        if(!terrain)return false;
        terrain->setCastShadows(grid.castShadows);
        surface.emplace(*terrain);
        for(unsigned z=0;z<nz;++z)for(unsigned x=0;x<nx;++x){
            const auto x0=x?x-1:x,x1=std::min(x+1,nx-1);
            const auto z0=z?z-1:z,z1=std::min(z+1,nz-1);
            doriax::Vector3 normal(float((height(x0,z)-height(x1,z))/((x1-x0)*step)),1,
                                    float((height(x,z0)-height(x,z1))/((z1-z0)*step)));
            normal.normalize();
            surface->vertex({x*step,float(height(x,z)),z*step},normal,{float(x*grid.step/grid.repeat),float(z*grid.step/grid.repeat)});
        }
    }
    if(surface||grid.collision){
        if(grid.collision)faces.reserve(faces.size()+2*(nx-1)*(nz-1));
        for(unsigned z=0;z+1<nz;++z)for(unsigned x=0;x+1<nx;++x){
            const unsigned a=z*nx+x,b=a+1,d=a+nx,c=d+1;
            if(surface){surface->triangle(a,d,c);surface->triangle(a,c,b);}
            if(grid.collision){faces.push_back({point(a),point(d),point(c)});faces.push_back({point(a),point(c),point(b)});}
        }
    }
    if(surface&&grid.groundCoverDensity>0){
        // Append opaque, two-sided blades to the ground batch. The varied
        // angles preserve sparse coverage from every viewing direction.
        ScatterSamples samples(width,depth,grid.groundCoverDensity,grid.seed);
        const doriax::Vector3 normal(0,1,0);
        for(unsigned i=0;i<samples.count;++i){
            const auto p=samples.position(i);
            const doriax::Vector3 base(p.x,sampledHeight(p.x,p.y)-.06f,p.y);
            const float angle=samples.unit()*6.2831853f;
            const float halfWidth=.071f+.064f*samples.unit();
            const float height=.27f+.21f*samples.unit();
            const float tone=.61f+.19f*samples.unit();
            const doriax::Vector3 across(std::cos(angle)*halfWidth,0,std::sin(angle)*halfWidth);
            const auto tip=base+doriax::Vector3(0,height,0)+across*.4f;
            const doriax::Vector2 uv(p.x/float(grid.repeat),p.y/float(grid.repeat));
            const auto left=surface->vertex(base-across,normal,uv,tone*.77f);
            const auto right=surface->vertex(base+across,normal,uv,tone*.77f);
            const auto top=surface->vertex(tip,normal,uv,tone);
            surface->triangle(left,right,top);
            surface->triangle(right,left,top);
        }
    }
    if(surface)surface->finish(scene);
    if(grid.scatterDensity==0)return true;

    scatter=surfaceShape(scene,mod,grid.scatterTexture,grid.origin,true);
    if(!scatter)return false;
    if(grid.scatterShadows){
        scatterCasters=surfaceShape(scene,mod,grid.scatterTexture,grid.origin,true);
        if(!scatterCasters)return false;
        scatterCasters->setCastShadows(true);
    }
    const auto configureBladeLighting=[](doriax::Shape& shape){
        shape.setReceiveShadows(true);
#ifdef NC_DORIAX_LEGACY
        shape.setFaceCulling(true);
#else
        auto material=shape.getMaterial();
        material.foliageTransmission=.88f;
        shape.setMaterial(material);
#endif
    };
    // Closed tufts must face outwards. A back-facing triangle inverts the
    // authored up normal in the two-sided mesh shader, blackening one side.
    const bool closed=grid.scatterBladeDepth>0 && balancedLighting();
    configureBladeLighting(*scatter);
    if(closed)scatter->setFaceCulling(true);
    SurfaceMesh blades(*scatter);
    std::optional<SurfaceMesh> casters;
    if(scatterCasters){
        configureBladeLighting(*scatterCasters);
        if(closed)scatterCasters->setFaceCulling(true);
        casters.emplace(*scatterCasters);
    }
    ScatterSamples samples(width,depth,grid.scatterDensity,grid.seed);
    const doriax::Vector3 normal(0,1,0);
    unsigned accepted=0;
    for(unsigned i=0;i<samples.count;++i){
        const auto p=samples.position(i);
        ScatterRandom tuft{(samples.random.state^0x85ebca77u)|1u};
        if(grid.scatterFalloff){
            const auto& profile=*grid.scatterFalloff;
            const float dx=float(grid.origin.x-profile.focus.x)+p.x;
            const float dz=float(grid.origin.z-profile.focus.z)+p.y;
            if(tuft.unit()>=scatterFraction(profile,std::sqrt(dx*dx+dz*dz)))continue;
        }
        ++accepted;
        auto& random=grid.scatterFalloff?tuft:samples.random;
        for(unsigned blade=0;blade<7;++blade){
            const float x=std::clamp(p.x+(random.unit()-.5f)*.28f,0.f,width);
            const float z=std::clamp(p.y+(random.unit()-.5f)*.28f,0.f,depth);
            const float angle=random.unit()*6.2831853f;
            const float halfWidth=.013f+.013f*random.unit();
            const float height=.14f+.28f*random.unit();
            const float shade=.15f+.25f*random.unit();
            const float rootShade=std::min(.40f,shade+.045f);
            const doriax::Vector3 across(std::cos(angle)*halfWidth,0,std::sin(angle)*halfWidth);
            const doriax::Vector3 lean(std::cos(angle+.6f)*height*.28f,0,std::sin(angle+.6f)*height*.28f);
            const doriax::Vector3 base(x,sampledHeight(x,z)-.012f,z);
            // One blade per tuft casts a contact shadow.
            auto& mesh=casters&&blade==0?*casters:blades;
            const auto left=mesh.vertex(base-across,normal,{0,0},1,rootShade);
            const auto right=mesh.vertex(base+across,normal,{1,0},1,rootShade);
            const auto tip=mesh.vertex(base+doriax::Vector3(0,height,0)+lean,normal,{.5f,1},1,shade);
            if(closed)mesh.triangle(left,tip,right);
            else mesh.triangle(left,right,tip);
            if(grid.scatterBladeDepth>0){
                // A third side gives the blade visible coverage when viewed edge-on.
                const auto depth=float(grid.scatterBladeDepth);
                const doriax::Vector3 rearOffset(-std::sin(angle)*depth,0,std::cos(angle)*depth);
                const auto rear=mesh.vertex(base+rearOffset,normal,{.5f,0},1,rootShade);
                if(closed){
                    mesh.triangle(right,tip,rear);
                    mesh.triangle(rear,tip,left);
                }else{
                    mesh.triangle(right,rear,tip);
                    mesh.triangle(rear,left,tip);
                }
            }
#ifdef NC_DORIAX_LEGACY
            mesh.triangle(right,left,tip);
#endif
        }
    }
    if(accepted==0){
        scatterCasters.reset();
        scatter.reset();
        return true;
    }
    blades.finish(scene);
    if(casters)casters->finish(scene);
    return true;
}
}
bool WorldView::setRegion(const std::string& owner,const StaticRegion& region){
    if(!validRegion(region))return false;
    const auto key=owner+":"+region.id;
    if(!regions_.count(key)&&regions_.size()>=worldRegionLimit)return false;
    std::size_t count=0;
    for(const auto& instance:region.instances){
        auto found=mods_.visuals.find(instance.prefab);
        if(instance.prefab.rfind(owner+".",0)!=0||found==mods_.visuals.end()||!world_.isPrefabAvailable(instance.prefab))return false;
        for(const auto& p:found->second.parts)if(p.shape!=VisualShape::box)return false;
        count+=found->second.parts.size();
    }
    // One batch has one material. Keep this explicit rather than silently
    // assigning the first SDK material to unrelated instances in a mixed batch.
    std::string materialPrefab;const SurfaceMaterial* commonMaterial=nullptr;
    for(const auto&i:region.instances)if(mods_.visuals.at(i.prefab).surfaceMaterial){materialPrefab=i.prefab;commonMaterial=mods_.visuals.at(i.prefab).surfaceMaterial.get();break;}
    if(commonMaterial)for(const auto&i:region.instances)if(mods_.visuals.at(i.prefab).surfaceMaterial.get()!=commonMaterial)return false;
    RegionRender next;next.owner=owner;
    const auto origin=region.surface?vec(region.surface->origin):!region.boxes.empty()?vec(region.boxes.front().offset):!region.triangles.empty()?vec(region.triangles.front()[0]):!region.instances.empty()?vec(region.instances.front().position):doriax::Vector3::ZERO;
    if(count){
        next.batch=std::make_unique<doriax::Shape>(&scene_);next.batch->createBox(1,1,1);next.batch->setPosition(origin);
        next.batch->setReceiveLights(true);next.batch->setReceiveShadows(false);next.batch->setCastShadows(false);
        doriax::Material material;material.metallicFactor=0;material.roughnessFactor=.95f;next.batch->setMaterial(material);
        if(commonMaterial)shaderSDK_->apply(*next.batch,materialPrefab);
        next.batch->createInstancedMesh();next.batch->setMaxInstances(unsigned(count));
        for(const auto& i:region.instances){const auto& q=i.rotation;doriax::Quaternion rotation{float(q[0]),float(q[1]),float(q[2]),float(q[3])};
            for(const auto& part:mods_.visuals.at(i.prefab).parts){
                const doriax::Vector3 offset{float(part.offset.x*i.axisScale.x*i.scale),float(part.offset.y*i.axisScale.y*i.scale),float(part.offset.z*i.axisScale.z*i.scale)};
                const doriax::Vector3 size{float(part.size.x*i.axisScale.x*i.scale),float(part.size.y*i.axisScale.y*i.scale),float(part.size.z*i.axisScale.z*i.scale)};
                next.batch->addInstance(vec(i.position)+rotation*offset-origin,rotation,size,
                    {float(color::decodeSRGB(part.color[0])),float(color::decodeSRGB(part.color[1])),float(color::decodeSRGB(part.color[2])),1});
            }
        }next.batch->getComponent<doriax::MeshComponent>().needReload=true;
    }
    std::vector<std::array<Position,3>> facesFromGrid;
    if(region.surface){
        const auto mod=std::find_if(mods_.ordered.begin(),mods_.ordered.end(),
                                    [&](const auto& m){return m.id==owner;});
        if(mod==mods_.ordered.end()||!buildRegionSurface(scene_,*mod,*region.surface,next.terrain,next.scatter,next.scatterCasters,facesFromGrid))
            return false;
    }
    constexpr unsigned verticesPerMesh=MAX_SHAPE_VERTICES_3D, indicesPerMesh=MAX_SHAPE_INDICES_3D;
#ifdef NC_DORIAX_LEGACY
    constexpr unsigned meshesPerBody=MAX_SHAPES;
#else
    constexpr unsigned meshesPerBody=MAX_SHAPES_3D;
#endif
    constexpr unsigned meshBoxes=std::min(verticesPerMesh/8,indicesPerMesh/36);
    constexpr unsigned bodyBoxes=meshBoxes*meshesPerBody;
    static_assert(meshBoxes>0&&bodyBoxes>=128,"region mesh partition capacity");
    constexpr unsigned faces[]={0,3,2,0,2,1,4,5,6,4,6,7,0,4,7,0,7,3,1,2,6,1,6,5,0,1,5,0,5,4,3,7,6,3,6,2};
    // Keep collision batches bounded independently of Doriax's inline storage size.
    for(std::size_t start=0;start<region.boxes.size();start+=bodyBoxes){
        auto collider=std::make_unique<doriax::Object>(&scene_);collider->setPosition(origin);auto body=collider->getBody3D();
        const auto end=std::min(region.boxes.size(),start+bodyBoxes);
        for(auto chunk=start;chunk<end;chunk+=meshBoxes){
            std::vector<doriax::Vector3> vertices;std::vector<uint16_t> indices;vertices.reserve(meshBoxes*8);indices.reserve(meshBoxes*36);
            for(auto index=chunk;index<std::min(end,chunk+meshBoxes);++index){const auto& b=region.boxes[index];const auto at=vec(b.offset)-origin,half=vec(b.size)*.5f;const auto base=unsigned(vertices.size());
                for(const auto& p:{doriax::Vector3(-1,-1,-1),{1,-1,-1},{1,1,-1},{-1,1,-1},{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}})vertices.push_back(at+doriax::Vector3(p.x*half.x,p.y*half.y,p.z*half.z));
                for(auto vertex:faces)indices.push_back(uint16_t(base+vertex));
            }
            if(body.createMeshShape(std::move(vertices),std::move(indices))<0)return false;
        }
        body.setType(doriax::BodyType::STATIC);body.load();body.setFriction(.8f);body.setPosition(origin);next.colliders.push_back(std::move(collider));
    }
    // Open static surfaces have no internal vertical box faces to snag players.
    // Partition before copying into Doriax's bounded RAW_MESH containers.
    const auto triangleCount=region.triangles.size()+facesFromGrid.size();
    const auto faceAt=[&](std::size_t index)->const std::array<Position,3>&{
        return index<region.triangles.size()?region.triangles[index]:facesFromGrid[index-region.triangles.size()];
    };
    std::size_t triangle=0;
    while(triangle<triangleCount){
        auto collider=std::make_unique<doriax::Object>(&scene_);collider->setPosition(origin);auto body=collider->getBody3D();
        for(unsigned shape=0;shape<meshesPerBody&&triangle<triangleCount;++shape){
            std::vector<doriax::Vector3> vertices;std::vector<uint16_t> indices;
            using VertexKey=std::tuple<double,double,double>;
            std::map<VertexKey,uint16_t> shared;
            while(triangle<triangleCount&&indices.size()+3<=indicesPerMesh){
                const auto& face=faceAt(triangle);std::size_t added=0;
                for(const auto& p:face)if(!shared.count({p.x,p.y,p.z}))++added;
                if(vertices.size()+added>verticesPerMesh)break;
                for(const auto& p:face){auto entry=shared.emplace(VertexKey{p.x,p.y,p.z},uint16_t(vertices.size()));
                    if(entry.second)vertices.push_back(vec(p)-origin);
                    indices.push_back(entry.first->second);
                }
                ++triangle;
            }
            if(indices.empty())return false;
            if(body.createMeshShape(std::move(vertices),std::move(indices))<0)return false;
        }
        body.setType(doriax::BodyType::STATIC);body.load();body.setFriction(.8f);body.setPosition(origin);next.colliders.push_back(std::move(collider));
    }
    removeRegion(owner,region.id);
    for(auto& collider:next.colliders)physics_.registerExternal(collider->getBody3D(),ContactKind::wall);
    regions_[key]=std::move(next);return true;
}
bool WorldView::removeRegion(const std::string& owner,const std::string& id){
    const auto found=regions_.find(owner+":"+id);if(found==regions_.end())return true;
    for(auto& collider:found->second.colliders)physics_.unregisterExternal(collider->getBody3D());regions_.erase(found);return true;
}
bool WorldView::setEnvironment(const std::string& owner,const WorldEnvironment* environment){
    if(!environmentOwner_.empty()&&environmentOwner_!=owner)return false;
    if(!environment){
        environmentSkyPending_=false;
#ifndef NC_DORIAX_LEGACY
        scene_.setMeshLodEnabled(false);
#endif
        if(anchorOwner_==owner)releaseAnchor(owner,true);
        if(environmentOwner_.empty())return true;
        const bool replaced=environment_.replaceRoom;environmentOwner_.clear();coordinateOrigin_={};worldFog_.reset();
        scene_.setBackgroundColor(.035f,.038f,.042f);scene_.setGlobalIllumination(.08f,{.80f,.86f,.94f});
        if(replaced){createRoom();environmentSkyPending_=true;restorePlayer(environmentPlayer_);}
        else if(sky_){sky_->getComponent<doriax::SkyComponent>().visible=true;scene_.setGlobalIllumination(.45f,{.90f,.95f,1.f});}
        if(sunShafts_){
            sunShafts_->setEnabled(true);
            sunShafts_->setSunFillFalloff(true);
        }
        environmentGIPending_=true;captureLightingBaseline();return true;
    }
    if(!validEnvironment(*environment))return false;
    const bool initial=environmentOwner_.empty();
    if(!initial&&environment_.replaceRoom!=environment->replaceRoom)return false;
    const bool rebuildSky=environment->sky&&(initial||!environment_.sky||environment_.sunPreset!=environment->sunPreset||environment_.clouds!=environment->clouds);
    const bool reuseSky=initial&&environment->sky&&!environment->clouds&&sky_&&ceilingLight_&&environment->sunPreset==(roomOptions_.sunPreset<0?1:roomOptions_.sunPreset);
    const bool removeSky=!initial&&environment_.sky&&!environment->sky;
    auto samePosition=[](Position a,Position b){return a.x==b.x&&a.y==b.y&&a.z==b.z;};
    if(initial||environment_.worldGI!=environment->worldGI||
        (environment->worldGI&&(!samePosition(environment_.giMin,environment->giMin)||!samePosition(environment_.giMax,environment->giMax))))environmentGIPending_=true;
    if(initial){
        environmentPlayer_=savePlayer();
        coordinateOrigin_=environment->coordinateOrigin;
    }
    environmentOwner_=owner;environment_=*environment;
#ifndef NC_DORIAX_LEGACY
    const bool meshLod=environment_.meshLod&&!graphicsPolicy().legacy;
    if(scene_.isMeshLodEnabled()!=meshLod){
        scene_.setMeshLodThreshold(.75f);
        scene_.setMeshLodEnabled(meshLod);
        std::cout<<"[DORIAX_LOD] enabled="<<meshLod<<" owner="<<owner<<'\n';
    }
#endif
    if(initial&&environment_.replaceRoom){
        environmentGIPending_=true;for(auto& shape:room_)physics_.unregisterExternal(shape->getBody3D());room_.clear();lightFixture_.clear();
        if(!reuseSky){sunShafts_.reset();sunShadow_.reset();ceilingLight_.reset();sky_.reset();}
    }
    if((rebuildSky&&!reuseSky)||removeSky){sunShafts_.reset();sunShadow_.reset();ceilingLight_.reset();sky_.reset();}
    // Cube generation belongs to the renderer update, outside Lua's callback
    // time quota. Identical existing daylight can be retained immediately.
    if(rebuildSky)environmentSkyPending_=!reuseSky;
    if(removeSky)environmentSkyPending_=false;
    if(!worldFog_)worldFog_=std::make_unique<doriax::Fog>(&scene_);
    if(sky_)sky_->getComponent<doriax::SkyComponent>().visible=environment_.sky;
    if(sunShafts_){
        sunShafts_->setEnabled(environment_.sky);
        sunShafts_->setSunFillFalloff(environment_.sunFillFalloff,environment_.sunFillMinimum);
    }
    worldFog_->setType(doriax::FogType::LINEAR);worldFog_->setColor(vec(environment_.fogColor));worldFog_->setLinearStartEnd(float(environment_.fogStart),float(environment_.fogEnd));
    scene_.setBackgroundColor(float(environment_.fogColor.x),float(environment_.fogColor.y),float(environment_.fogColor.z));
    scene_.setGlobalIllumination(float(environment_.ambient),environment_.sky?doriax::Vector3(.95f,.98f,1.f):doriax::Vector3(1,.95f,.83f));captureLightingBaseline();return true;
}
bool WorldView::teleportPlayer(const std::string& owner,Position feet){
    if(owner!=environmentOwner_||!validPosition(feet))return false;
    const auto p=vec(feet)+doriax::Vector3(0,.95f,0);rebuildPlayerCollider(false,p,doriax::Vector3::ZERO);gaitBlend_=0;cameraImpulseOffset_=cameraImpulseVelocity_=crouchCameraOffset_=crouchCameraVelocity_=0;grounded_=true;updateCamera();return true;
}
bool WorldView::shiftOrigin(const std::string& owner,Position delta){
    if(owner!=environmentOwner_||!environment_.replaceRoom||minecraftState_.attached||!validPosition(delta)||std::abs(delta.x)>512||std::abs(delta.y)>512||std::abs(delta.z)>512)return false;
    const auto d=vec(delta);auto valid=[&](doriax::Vector3 p){p-=d;return validPosition({p.x,p.y,p.z});};
    if(!playerBody_||!valid(playerBody_->getPosition()))return false;
    if(environment_.worldGI&&(!valid(vec(environment_.giMin))||!valid(vec(environment_.giMax))))return false;
    for(const auto& r:regions_){for(auto* m:{r.second.batch.get(),r.second.terrain.get(),r.second.scatter.get(),r.second.scatterCasters.get()})if(m&&!valid(m->getPosition()))return false;for(auto& collider:r.second.colliders)if(!valid(collider->getBody3D().getPosition()))return false;}
    if(!world_.shiftOrigin(delta))return false;
    coordinateOrigin_={coordinateOrigin_.x+delta.x,coordinateOrigin_.y+delta.y,coordinateOrigin_.z+delta.z};
    // Translation only: no collider recreation, mouse reset or velocity change.
    playerBody_->setPosition(playerBody_->getPosition()-d);
    if(cameraDetached())detachedPosition_-=d;
    if(!anchorOwner_.empty())anchorSafeFeet_={anchorSafeFeet_.x-delta.x,anchorSafeFeet_.y-delta.y,anchorSafeFeet_.z-delta.z};
    for(auto& r:regions_){for(auto* m:{r.second.batch.get(),r.second.terrain.get(),r.second.scatter.get(),r.second.scatterCasters.get()})if(m)m->setPosition(m->getPosition()-d);for(auto& collider:r.second.colliders){auto body=collider->getBody3D();body.setPosition(body.getPosition()-d);}}
    for(auto& object:objects_)for(auto& shape:object.second)shape->setPosition(shape->getPosition()-d);
    for(auto& model:worldModels_)model.second->setPosition(model.second->getPosition()-d);
    for(auto& [id,entity]:renderedEntities_){
        auto& p=entity.position;
        p={p.x-delta.x,p.y-delta.y,p.z-delta.z};
        const auto active=playback_.find(id);
        const auto& prefab=active==playback_.end()?entity.prefabId:active->second.state.prefab;
        entityChunks_[id].range=visualChunks(entity,mods_.visuals.at(prefab));
    }
    for(auto& particle:particles_)if(!particle.viewSmoke){particle.position-=d;if(particle.shape)particle.shape->setPosition(particle.position);}
    for(auto& beam:beams_)beam.shape->setPosition(beam.shape->getPosition()-d);
    for(auto& light:modLights_)light.second->setPosition(light.second->getPosition()-d);
    lightRegistry_.shift({float(delta.x),float(delta.y),float(delta.z)});
    for(auto& light:logicalLightObjects_)light.second->setPosition(light.second->getPosition()-d);
    for(auto& flash:flashes_)flash.second.light->setPosition(flash.second.light->getPosition()-d);
    for(auto& projectile:projectiles_){projectile.second.position-=d;if(projectile.second.model)projectile.second.model->setPosition(projectile.second.position);}
    if(environment_.worldGI){environment_.giMin={environment_.giMin.x-delta.x,environment_.giMin.y-delta.y,environment_.giMin.z-delta.z};
        environment_.giMax={environment_.giMax.x-delta.x,environment_.giMax.y-delta.y,environment_.giMax.z-delta.z};environmentGIPending_=true;}
    refreshProjectileBatches();refreshImpactBatches();refreshSlideBatches();updateCamera();updateChunkVisibility();return true;
}
bool WorldView::canStand(Position feet){
    if(!validPosition(feet))return false;
    auto ground=raycastFrom({feet.x,feet.y+.15,feet.z},{0,-1,0},.45);
    if(!ground.hit||ground.normal.y<.6)return false;
    return !spherecastFrom({feet.x,feet.y+.34,feet.z},{0,1,0},1.24,.32).hit;
}
bool WorldView::anchorPlayer(const std::string& owner,EntityId target,Position offset,double eye,
                             std::optional<double> yawDegrees){
    if(!target)return releaseAnchor(owner);
    if(minecraftAttached()||bodyPaused_||(!anchorOwner_.empty()&&anchorOwner_!=owner)||
        (!motionOwner_.empty()&&motionOwner_!=owner))return false;
    const auto entity=world_.get(target,owner);
    if(!entity||(environmentOwner_!=owner&&entity->physics.motion!=BodyMotion::staticBody))return false;
    const auto p=playerContext();
    if(std::hypot(p.feet.x-entity->position.x,p.feet.z-entity->position.z)>3||
        std::abs(p.feet.y-entity->position.y)>3)return false;
    if(anchorOwner_.empty()){
        anchorSafeFeet_=p.feet;
        playerBody_->setIsSensor(true);
        playerBody_->setGravityFactor(0);
    }
    anchorOwner_=owner;
    anchorTarget_=target;
    anchorOffset_=offset;
    anchorEye_=float(eye);
    if(yawDegrees)yaw_=float(*yawDegrees*3.141592653589793/180);
    updateAnchor();
    return true;
}
void WorldView::updateAnchor(){
    auto entity=world_.get(anchorTarget_);if(!entity){releaseAnchor(anchorOwner_,true);return;}
    const auto& q=entity->rotation;doriax::Quaternion rotation{float(q[0]),float(q[1]),float(q[2]),float(q[3])};
    if((rotation*doriax::Vector3(0,1,0)).y<.5f){releaseAnchor(anchorOwner_,true);return;}
    playerBody_->setPosition(vec(entity->position)+rotation*vec(anchorOffset_)+doriax::Vector3(0,playerColliderHeight()*.5f,0));playerBody_->setLinearVelocity(doriax::Vector3::ZERO);gaitBlend_=0;
}
bool WorldView::releaseAnchor(const std::string& owner,bool force){
    if(anchorOwner_.empty())return true;if(anchorOwner_!=owner)return false;
    const auto entity=world_.get(anchorTarget_);const auto p=entity?entity->position:playerContext().feet;Position stand;bool found=false;
    for(int i=0;i<16&&!found;i++){double a=i*3.141592653589793/8;Position feet{p.x+std::cos(a)*1.15,p.y+.02,p.z+std::sin(a)*1.15};auto floor=raycastFrom({feet.x,feet.y+1,feet.z},{0,-1,0},2);if(floor.hit){feet.y=floor.position.y+.03;if(canStand(feet)){stand=feet;found=true;}}}
    if(!found&&canStand(anchorSafeFeet_)){stand=anchorSafeFeet_;found=true;}
    if(!found&&!force)return false;
    if(!found)stand=anchorSafeFeet_;
    anchorOwner_.clear();anchorTarget_=0;playerBody_->setIsSensor(false);playerBody_->setGravityFactor(1);rebuildPlayerCollider(false,vec(stand)+doriax::Vector3(0,.95f,0),doriax::Vector3::ZERO);updateCamera();return true;
}
}

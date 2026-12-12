#include "EngineVisibility.h"
#include "ScenarioMediaView.h"
#include "server/World.h"
#include "Shape.h"
#include "subsystem/AudioSystem.h"
#include "soloud.h"
#include "soloud_wav.h"
#include <algorithm>
#include <map>

namespace nc {
namespace {
using doriax::Shape;
using doriax::Vector3;

Vector3 center(const ScenarioRect& rect,float z) {
    return {(rect.left+rect.right)*.5f,(rect.bottom+rect.top)*.5f,z};
}
Vector3 rgb(std::uint32_t value) {
    return {float((value>>16)&255)/255.f,float((value>>8)&255)/255.f,float(value&255)/255.f};
}
void unlit(Shape& shape) {
    shape.setReceiveLights(false);
    shape.setReceiveShadows(false);
    shape.setCastShadows(false);
}
struct Overlay {
    std::unique_ptr<Shape> mesh;
    ScenarioRect rect{};
};
struct Panel {
    std::unique_ptr<Shape> staticMesh;
    std::vector<Overlay> overlay;
};
struct Voice {
    std::unique_ptr<SoLoud::Wav> audio;
    SoLoud::handle id=0;
    ~Voice(){ if(id) doriax::AudioSystem::getSoloud().stop(id); }
};
}
struct ScenarioMediaView::State {
    doriax::Scene& scene;
    const World& world;
    std::map<EntityId,Panel> panels;
    std::map<EntityId,std::unique_ptr<Voice>> voices;

    State(doriax::Scene& s,const World& w):scene(s),world(w){}
    bool draw(EntityId entity,int layer,const std::vector<ScenarioRect>& rects) {
        if (!world.entities().count(entity)) return false;
        auto& panel=panels[entity];
        if (layer==1) {
            while (panel.overlay.size()<rects.size()) {
                Overlay item;
                item.mesh=std::make_unique<Shape>(&scene);
                item.mesh->createBox(1,1,.0005f);
                unlit(*item.mesh);
                panel.overlay.push_back(std::move(item));
            }
            for (std::size_t i=0;i<panel.overlay.size();++i) {
                auto& overlay=panel.overlay[i];
                setLocalVisible(overlay.mesh,i<rects.size());
                if (i>=rects.size()) continue;
                overlay.rect=rects[i];
                const auto col=rgb(overlay.rect.rgb);
                overlay.mesh->setColor(col.x,col.y,col.z);
                overlay.mesh->setScale(Vector3{overlay.rect.right-overlay.rect.left,overlay.rect.top-overlay.rect.bottom,1});
            }
            return true;
        }
        if (rects.empty()) { panels.erase(entity); return true; }
        auto shape=std::make_unique<Shape>(&scene);
        shape->createBox(.01f,.01f,.01f);
        auto& mesh=shape->getComponent<doriax::MeshComponent>();
        mesh.buffer.clearAll();
        mesh.indices.clear();
        mesh.submeshes[0].attributes.clear();
        mesh.buffer.addAttribute(doriax::AttributeType::POSITION,3);
        mesh.buffer.addAttribute(doriax::AttributeType::NORMAL,3);
        mesh.buffer.addAttribute(doriax::AttributeType::TEXCOORD1,2);
        mesh.buffer.addAttribute(doriax::AttributeType::COLOR,4);
        for (std::size_t i=0;i<rects.size();++i) {
            const auto& r=rects[i];
            const auto c=rgb(r.rgb);
            // Keep static elements below the playhead even on dense plots.
            const float z=.050f+.009f*float(i)/float(rects.size());
            const Vector3 a{r.left,r.bottom,z},b{r.right,r.bottom,z},
                          d{r.left,r.top,z},e{r.right,r.top,z};
            for (const auto& vertex:{a,b,e,a,e,d}) {
                mesh.buffer.addVector3(doriax::AttributeType::POSITION,vertex);
                mesh.buffer.addVector3(doriax::AttributeType::NORMAL,{0,0,1});
                mesh.buffer.addVector2(doriax::AttributeType::TEXCOORD1,{0,0});
                mesh.buffer.addVector4(doriax::AttributeType::COLOR,{c.x,c.y,c.z,1});
            }
        }
        mesh.vertexCount=mesh.submeshes[0].vertexCount=static_cast<unsigned>(rects.size()*6);
        mesh.needUpdateAABB=mesh.needUpdateBuffer=true;
        unlit(*shape);
        shape->setFaceCulling(true);
        panel.staticMesh=std::move(shape);
        return true;
    }

    bool play(EntityId entity,int rate,const std::vector<float>& samples) {
        if (!world.entities().count(entity) || !doriax::AudioSystem::init()) return false;
        auto voice=std::make_unique<Voice>();
        voice->audio=std::make_unique<SoLoud::Wav>();
        auto data=std::make_unique<float[]>(samples.size());
        std::copy(samples.begin(),samples.end(),data.get());
        if (voice->audio->loadRawWave(data.get(),static_cast<unsigned>(samples.size()),float(rate),1,false,true))
            return false;
        data.release();
        voices.erase(entity);
        auto& mixer=doriax::AudioSystem::getSoloud();
        voice->id=mixer.play(*voice->audio,.8f);
        if (!mixer.isValidVoiceHandle(voice->id)) return false;
        voices.emplace(entity,std::move(voice));
        return true;
    }

    double position(EntityId entity) {
        auto found=voices.find(entity);
        if (found==voices.end()) return -1;
        auto& mixer=doriax::AudioSystem::getSoloud();
        if (!mixer.isValidVoiceHandle(found->second->id)) {
            voices.erase(found);
            return -1;
        }
        return mixer.getStreamPosition(found->second->id);
    }
};

ScenarioMediaView::ScenarioMediaView(doriax::Scene& scene,const World& world)
    :state_(std::make_unique<State>(scene,world)) {}
ScenarioMediaView::~ScenarioMediaView()=default;

ScenarioMediaHost ScenarioMediaView::host() {
    return {
        [this](EntityId id,int layer,const auto& rects){return state_->draw(id,layer,rects);},
        [this](EntityId id,int rate,const auto& pcm){return state_->play(id,rate,pcm);},
        [this](EntityId id){return state_->position(id);},
        [this](EntityId id){state_->voices.erase(id);},
        [this](EntityId id){state_->voices.erase(id);state_->panels.erase(id);}
    };
}

void ScenarioMediaView::sync() {
    auto& state=*state_;
    for (auto it=state.panels.begin();it!=state.panels.end();) {
        auto found=state.world.entities().find(it->first);
        if (found==state.world.entities().end()) {
            state.voices.erase(it->first);
            it=state.panels.erase(it);
            continue;
        }
        auto& panel=it->second;
        const auto& pose=found->second;
        const Vector3 origin{float(pose.position.x),float(pose.position.y),float(pose.position.z)};
        const auto& q=pose.rotation;
        const doriax::Quaternion orientation{float(q[0]),float(q[1]),float(q[2]),float(q[3])};
        if(panel.staticMesh) {
            panel.staticMesh->setPosition(origin);
            panel.staticMesh->setRotation(orientation);
        }
        for (std::size_t i=0;i<panel.overlay.size();++i) {
            auto& item=panel.overlay[i];
            if (!item.mesh->isVisible()) continue;
            item.mesh->setPosition(origin+orientation*center(item.rect,.063f+float(i)*.001f));
            item.mesh->setRotation(orientation);
        }
        ++it;
    }
}

bool ScenarioMediaView::ready() const {
    for (const auto& item:state_->panels) {
        const auto loaded=[](const Shape& shape) {
            return !shape.isVisible()||shape.getComponent<doriax::MeshComponent>().loaded;
        };
        if (item.second.staticMesh&&!loaded(*item.second.staticMesh))return false;
        for (const auto& rect:item.second.overlay) if (!loaded(*rect.mesh))return false;
    }
    return true;
}
}

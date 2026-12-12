#include "ReplicationSnapshot.h"
#include "PrefabRegistry.h"
#include "WorldMetrics.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <tuple>

namespace nc::replication {
namespace {
bool finite(Position p){
    return std::abs(p.x)<=1e12 && std::abs(p.y)<=1e12 && std::abs(p.z)<=1e12;
}
auto components(Position p){return std::tuple{p.x,p.y,p.z};}
auto components(const materials::Overrides& m){
    return std::tie(m.density,m.mass,m.friction,m.restitution,m.color,m.emission,m.metallic,m.roughness,m.opacity);
}
bool equal(const EntityState& a,const EntityState& b){
    return a.prefabId==b.prefabId && components(a.position)==components(b.position) &&
        components(a.velocity)==components(b.velocity) && components(a.angularVelocity)==components(b.angularVelocity) &&
        a.rotation==b.rotation && a.color==b.color && a.sleeping==b.sleeping && a.grounded==b.grounded &&
        a.health==b.health && a.materialId==b.materialId && components(a.materialOverrides)==components(b.materialOverrides);
}
bool valid(const EntityState& e){
    if(e.id<=0 || e.prefabId.size()>128 || !nc::validId(e.prefabId,true) || !validPosition(e.position) ||
       !finite(e.velocity) || !finite(e.angularVelocity) || !(e.health>=0 && e.health<=100) ||
       e.materialId.size()>128 || (!e.materialId.empty() && !materials::validId(e.materialId)) ||
       materials::validate(e.materialOverrides))return false;
    double length=0;
    for(double v:e.rotation)length+=v*v;
    return length>.99 && length<1.01 && std::all_of(e.color.begin(),e.color.end(),
        [](double v){return v>=0 && v<=1;});
}
auto find(const Snapshot& snapshot,EntityId id){
    return std::lower_bound(snapshot.entities.begin(),snapshot.entities.end(),id,
        [](const EntityState& state,EntityId key){return state.id<key;});
}
Position mix(Position a,Position b,double t){
    return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};
}
Snapshot header(const Snapshot& s){
    Snapshot out;
    out.version=s.version;out.sequence=s.sequence;out.tick=s.tick;out.timestampUs=s.timestampUs;
    out.highestAllocated=s.highestAllocated;out.origin=s.origin;out.localPlayer=s.localPlayer;
    return out;
}
}

Update delta(const Snapshot& previous,const Snapshot& current){
    if(!previous.sequence || previous.sequence>=current.sequence ||
       previous.version!=current.version || components(previous.origin)!=components(current.origin))
        return {current,Scope::full,0,{}};
    Update result{header(current),Scope::delta,previous.sequence,{}};
    for(const auto& item:current.entities){
        const auto old=find(previous,item.id);
        if(old==previous.entities.end() || old->id!=item.id || !equal(*old,item))result.state.entities.push_back(item);
    }
    for(const auto& item:previous.entities){
        const auto present=find(current,item.id);
        if(present==current.entities.end() || present->id!=item.id)result.removed.push_back(item.id);
    }
    return result;
}

Update select(const Snapshot& current,const std::vector<EntityId>& ids){
    Update result{header(current),Scope::selection,0,{}};
    if(ids.size()>metrics::maxSessionEntities)throw std::invalid_argument("replication_selection_limit");
    for(const auto& item:current.entities)
        if(std::find(ids.begin(),ids.end(),item.id)!=ids.end())result.state.entities.push_back(item);
    return result;
}

ApplyResult Replica::apply(const Update& update){
    const auto& s=update.state;
    const bool full=update.scope==Scope::full,incremental=update.scope==Scope::delta;
    if(s.version!=snapshotVersion || !s.sequence || (!full && !incremental && update.scope!=Scope::selection) ||
       (!incremental && (update.base || !update.removed.empty())) ||
       s.highestAllocated<0 || !finite(s.origin) || s.entities.size()>metrics::maxSessionEntities ||
       update.removed.size()>metrics::maxSessionEntities)return ApplyResult::invalid;
    if(s.sequence<=latest_.sequence)return ApplyResult::stale;
    if(s.tick<latest_.tick || s.timestampUs<latest_.timestampUs || s.highestAllocated<latest_.highestAllocated)
        return ApplyResult::invalid;
    if(incremental && (!baseline_ || update.base!=latest_.sequence ||
                         components(s.origin)!=components(latest_.origin)))return ApplyResult::needsFull;
    if(!full && !incremental && latest_.sequence && components(s.origin)!=components(latest_.origin))
        return ApplyResult::needsFull;
    if(s.localPlayer){
        const auto& p=*s.localPlayer;
        if(!finite(p.feet) || !finite(p.direction) || !finite(p.velocity) || !(p.health>=0 && p.health<=100))
            return ApplyResult::invalid;
    }
    EntityId last=0;
    for(const auto& item:s.entities){
        if(!valid(item) || item.id<=last || item.id>s.highestAllocated)return ApplyResult::invalid;
        const auto existing=find(latest_,item.id);
        const bool present=existing!=latest_.entities.end() && existing->id==item.id;
        if((present && existing->prefabId!=item.prefabId) ||
           (!present && item.id<=completeWatermark_))return ApplyResult::invalid;
        last=item.id;
    }
    std::map<EntityId,EntityState> next;
    if(!full)for(const auto& e:latest_.entities)next.emplace(e.id,e);
    last=0;
    for(EntityId id:update.removed){
        const auto incoming=find(s,id);
        if(id<=last || (incoming!=s.entities.end() && incoming->id==id) || !next.erase(id))
            return ApplyResult::invalid;
        last=id;
    }
    if(full){
        Snapshot frame=s;
        previous_=std::move(latest_);
        latest_=std::move(frame);
    }else{
        for(const auto& item:s.entities)next.insert_or_assign(item.id,item);
        if(next.size()>metrics::maxSessionEntities)return ApplyResult::invalid;
        auto frame=header(s);
        frame.entities.reserve(next.size());
        for(auto& entry:next)frame.entities.push_back(std::move(entry.second));
        previous_=std::move(latest_);
        latest_=std::move(frame);
    }
    baseline_=full||incremental;
    if(baseline_)completeWatermark_=s.highestAllocated;
    return ApplyResult::applied;
}

std::optional<EntityState> Replica::sample(EntityId id,std::uint64_t time) const{
    const auto current=find(latest_,id);
    if(current==latest_.entities.end() || current->id!=id)return {};
    const auto prior=find(previous_,id);
    if(prior==previous_.entities.end() || prior->id!=id || time>=latest_.timestampUs ||
       previous_.timestampUs>=latest_.timestampUs)return *current;
    const auto elapsed=time>previous_.timestampUs?time-previous_.timestampUs:0;
    const double t=double(elapsed)/double(latest_.timestampUs-previous_.timestampUs);
    EntityState result=*current;
    const Position a{prior->position.x+(previous_.origin.x-latest_.origin.x),
                     prior->position.y+(previous_.origin.y-latest_.origin.y),
                     prior->position.z+(previous_.origin.z-latest_.origin.z)};
    result.position=mix(a,current->position,t);
    result.velocity=mix(prior->velocity,current->velocity,t);
    result.angularVelocity=mix(prior->angularVelocity,current->angularVelocity,t);
    double dot=0,length=0;
    for(int i=0;i<4;i++)dot+=prior->rotation[i]*current->rotation[i];
    for(int i=0;i<4;i++){
        result.rotation[i]=prior->rotation[i]*(1-t)+current->rotation[i]*t*(dot<0?-1:1);
        length+=result.rotation[i]*result.rotation[i];
    }
    for(auto& v:result.rotation)v/=std::sqrt(length);
    return result;
}
}


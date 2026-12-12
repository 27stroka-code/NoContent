#include "ReplicationHost.h"
#include "PrefabRegistry.h"
#include <algorithm>
#include <cmath>

namespace nc::replication {
bool RemotePlayers::join(PeerId peer,PlayerId id){
    if(!peer || !id || players_.size()>=64 ||
       std::any_of(players_.begin(),players_.end(),[&](const auto& p){return p.second.peer==peer;}))return false;
    return players_.emplace(id,Slot{peer,{id,{ },0},{},0,0}).second;
}
bool RemotePlayers::leave(PeerId peer){
    for(auto it=players_.begin();it!=players_.end();++it)if(it->second.peer==peer){
        players_.erase(it);
        return true;
    }
    return false;
}
bool RemotePlayers::submit(PeerId peer,PlayerId id,PlayerInput input){
    auto it=players_.find(id);
    if(it==players_.end() || it->second.peer!=peer || input.sequence<=it->second.received ||
       !(std::abs(input.forward)<=1 && std::abs(input.strafe)<=1 &&
         std::abs(input.yaw)<=3.141593 && std::abs(input.pitch)<=1.570797) ||
       (input.buttons&~std::uint32_t(jump|sprint|crouch|interact)))return false;
    it->second.received=input.sequence;
    it->second.pending=input;
    return true;
}
std::optional<PlayerInput> RemotePlayers::take(PlayerId id){
    auto it=players_.find(id);
    if(it==players_.end() || !it->second.pending)return {};
    const auto input=it->second.pending;
    it->second.taken=input->sequence;
    it->second.pending.reset();
    return input;
}
bool RemotePlayers::publish(PlayerId id,const LocalPlayerState& state,std::uint64_t acknowledged){
    const auto finite=[](Position p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);};
    auto it=players_.find(id);
    if(it==players_.end() || acknowledged>it->second.taken || acknowledged<it->second.player.acknowledged ||
       !(state.health>=0 && state.health<=100) ||
       !finite(state.feet) || !finite(state.direction) || !finite(state.velocity))return false;
    it->second.player.state=state;
    it->second.player.acknowledged=acknowledged;
    return true;
}
const RemotePlayer* RemotePlayers::get(PlayerId id) const{
    const auto it=players_.find(id);
    return it==players_.end()?nullptr:&it->second.player;
}

const char* PublicData::declare(const std::string& mod,const std::string& channel,std::uint32_t version){
    if(!version || mod.size()>64 || channel.size()>48 || !nc::validId(mod) || !nc::validId(channel))return "invalid_channel";
    const Key key{mod,channel};
    auto existing=channels_.find(key);
    if(existing!=channels_.end())return existing->second==version?nullptr:"channel_version_conflict";
    if(channels_.size()>=64)return "channel_limit";
    channels_.emplace(key,version);
    return nullptr;
}
const char* PublicData::write(const std::string& mod,const std::string& channel,EntityId entity,
                              std::string_view payload,std::uint64_t tick){
    const Key key{mod,channel};
    const auto schema=channels_.find(key);
    if(schema==channels_.end())return "channel_not_declared";
    if(entity<0 || payload.size()>1024)return "invalid_payload";
    if(tick_!=tick){tick_=tick;writes_=0;}
    const auto item=std::make_pair(key,entity);
    const auto existing=values_.find(item);
    if(existing!=values_.end() && existing->second.data.payload==payload)return nullptr;
    if(writes_>=32 || (existing!=values_.end() && existing->second.tick==tick))return "replication_rate_limit";
    if(existing==values_.end() && values_.size()>=256)return "replication_value_limit";
    values_.insert_or_assign(item,Value{{mod,channel,entity,schema->second,++revision_,std::string(payload)},tick});
    ++writes_;
    return nullptr;
}
const DataValue* PublicData::read(const std::string& mod,const std::string& channel,EntityId entity) const{
    const auto value=values_.find({{mod,channel},entity});
    return value==values_.end()?nullptr:&value->second.data;
}
std::vector<DataValue> PublicData::values() const{
    std::vector<DataValue> snapshot;
    snapshot.reserve(values_.size());
    for(const auto& item:values_)snapshot.push_back(item.second.data);
    return snapshot;
}
void PublicData::removeEntity(EntityId id){
    if(!id)return;
    for(auto it=values_.begin();it!=values_.end();)
        if(it->first.second==id)it=values_.erase(it);else ++it;
}
void PublicData::removeMod(const std::string& mod){
    for(auto it=values_.begin();it!=values_.end();)
        if(it->first.first.first==mod)it=values_.erase(it);else ++it;
    for(auto it=channels_.begin();it!=channels_.end();)
        if(it->first.first==mod)it=channels_.erase(it);else ++it;
}
}

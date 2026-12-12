#include "EventHub.h"
#include "server/PrefabRegistry.h"
#include <algorithm>
#include <cctype>
namespace nc {
namespace {
const std::set<std::string> builtins = {
    "lifecycle:load","lifecycle:start","lifecycle:update","lifecycle:fixed_update","lifecycle:unload","lifecycle:save",
    "action:interact","action:use","player:move","player:jump","player:crouch","player:interact",
    "physics:contact_begin","physics:contact_end","physics:result","entity:spawn","entity:removed","entity:interact","input:scroll","world:origin_shift",
    "workspace:mode","workspace:window","workspace:tool","workspace:pointer","workspace:key","workspace:text","workspace:widget","workspace:selection","workspace:cursor"
};
}
void EventHub::addOwner(const std::string& owner, std::vector<std::string> dependencies) {
    owners_.emplace(owner, Owner{std::move(dependencies)});
}
void EventHub::removeOwner(const std::string& owner) {
    owners_.erase(owner);
    for (auto it=subscriptions_.begin(); it!=subscriptions_.end();)
        if (it->second.owner==owner) it=subscriptions_.erase(it); else ++it;
    for (auto it=actions_.begin(); it!=actions_.end();) {
        if (it->second.owner!=owner) {++it;continue;}
        for(auto& [key,actions]:pressedActions_)
            actions.erase(std::remove(actions.begin(),actions.end(),it->first),actions.end());
        it=actions_.erase(it);
    }
    for (auto it=declarations_.begin(); it!=declarations_.end();)
        if (it->second.owner==owner) it=declarations_.erase(it); else ++it;
    queue_.erase(std::remove_if(queue_.begin(), queue_.end(), [&](const LuaEvent& e) {
        return e.target==owner || e.source==owner;
    }), queue_.end());
}
const char* EventHub::resolve(const std::string& owner, const std::string& name, std::string& canonical) const {
    if (!owners_.count(owner)) return "mod_disabled";
    canonical=name;
    if (builtins.count(name)) return nullptr;
    const auto colon=name.find(':');
    if (colon==std::string::npos) return "unknown_event";
    const auto category=name.substr(0,colon), local=name.substr(colon+1);
    if (category!="action" && category!="custom") return "unknown_event";
    const auto dot=local.find('.');
    if(dot==std::string::npos ? !validId(local)
        : (!validId(local.substr(0,dot))||!validId(local.substr(dot+1)))) return "invalid_event_name";
    canonical=category+":"+ (local.find('.')==std::string::npos ? owner+"."+local : local);
    if (category=="action") {
        const auto action=actions_.find(canonical);
        return action!=actions_.end() && action->second.owner==owner ? nullptr : "unknown_or_private_action";
    }
    const auto declaration=declarations_.find(canonical);
    if (declaration==declarations_.end()) return "undeclared_event";
    if (declaration->second.owner==owner) return nullptr;
    const auto& deps=owners_.at(owner).dependencies;
    return declaration->second.isPublic
        && std::find(deps.begin(),deps.end(),declaration->second.owner)!=deps.end() ? nullptr : "event_forbidden";
}
const char* EventHub::declare(const std::string& owner,const std::string& name,bool publicEvent,std::string& canonical) {
    if (!owners_.count(owner) || !validId(name)) return "invalid_event_name";
    canonical="custom:"+owner+"."+name;
    if (declarations_.count(canonical)) return "duplicate_event";
    const auto count=std::count_if(declarations_.begin(),declarations_.end(),[&](const auto& d){return d.second.owner==owner;});
    if (static_cast<std::size_t>(count)>=maxDeclarations) return "event_declaration_limit";
    declarations_.emplace(canonical,Declaration{owner,publicEvent});
    return nullptr;
}
const char* EventHub::registerAction(const std::string& owner,const std::string& name,std::string key,std::string& canonical,bool consume,bool enabled) {
    if (!owners_.count(owner) || !validId(name)) return "invalid_action_name";
    if(name=="interact"||name=="use") return "reserved_action";
    for (char& c:key) if(c>='a' && c<='z') c=static_cast<char>(c-'a'+'A');
    const bool letter=key.size()==1 && ((key[0]>='A'&&key[0]<='Z')||(key[0]>='0'&&key[0]<='9'));
    const std::set<std::string> functionKeys={"F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12"};
    if (!letter && !functionKeys.count(key)) return "invalid_key";
    if (key.size()==1 && (std::string("WASD").find(key[0])!=std::string::npos||((key=="Q"||key=="E"||key=="F")&&!consume))) return "reserved_key";
    canonical="action:"+owner+"."+name;
    if (actions_.count(canonical)) return "duplicate_action";
    const auto count=std::count_if(actions_.begin(),actions_.end(),[&](const auto& a){return a.second.owner==owner;});
    if (static_cast<std::size_t>(count)>=maxActions) return "action_limit";
    actions_.emplace(canonical,Action{owner,std::move(key),consume,enabled});
    return nullptr; // A shared key broadcasts to all registered actions, ordered by qualified ID.
}
const char* EventHub::enableAction(const std::string& owner,const std::string& name,bool enabled) {
    if(!validId(name))return "invalid_action_name";
    const auto canonical="action:"+owner+"."+name;auto found=actions_.find(canonical);
    if(found==actions_.end()||found->second.owner!=owner)return "unknown_or_private_action";
    if(found->second.enabled&&!enabled)for(auto& pressed:pressedActions_) {
        auto& names=pressed.second;auto old=std::find(names.begin(),names.end(),canonical);
        if(old!=names.end()){enqueue({canonical,owner,{},{{"phase",std::string("released")},{"key",pressed.first}}});names.erase(old);}
    }
    found->second.enabled=enabled;return nullptr;
}
const char* EventHub::subscribe(const std::string& owner,const std::string& canonical,int reference,std::uint64_t& token) {
    const auto count=std::count_if(subscriptions_.begin(),subscriptions_.end(),[&](const auto& s){return s.second.owner==owner;});
    if (static_cast<std::size_t>(count)>=maxSubscriptions) return "subscription_limit";
    token=nextToken_++;
    subscriptions_.emplace(token,EventSubscription{token,owner,canonical,reference});
    return nullptr;
}
int EventHub::unsubscribe(const std::string& owner,std::uint64_t token) {
    const auto it=subscriptions_.find(token);
    if (it==subscriptions_.end() || it->second.owner!=owner) return -1;
    const int reference=it->second.reference;
    subscriptions_.erase(it);
    return reference;
}
std::vector<EventSubscription> EventHub::subscriptions(const std::string& name,const std::string& target) const {
    std::vector<EventSubscription> result;
    for (const auto& pair:subscriptions_)
        if (pair.second.name==name && (target.empty()||pair.second.owner==target)) result.push_back(pair.second);
    return result;
}
const char* EventHub::enqueue(LuaEvent event) {
    if (event.depth>maxDepth) return "event_depth_limit";
    if(subscriptions(event.name,event.target).empty()) return nullptr;
    if (queue_.size()>=maxQueue-1) {++dropped_;return "event_queue_limit";} // One slot reserved for a continuation.
    event.subscriptionCutoff=nextToken_-1;
    queue_.push_back(std::move(event));
    return nullptr;
}
const char* EventHub::emit(const std::string& owner,const std::string& canonical,EventData data,unsigned depth) {
    const auto declaration=declarations_.find(canonical);
    if (declaration==declarations_.end()||declaration->second.owner!=owner) return "event_forbidden";
    return enqueue({canonical,{},owner,std::move(data),0,0,0,depth});
}
bool EventHub::pop(LuaEvent& event) {
    if(queue_.empty()) return false;
    event=std::move(queue_.front());queue_.pop_front();return true;
}
bool EventHub::key(const std::string& key,bool down) {
    if(down) {
        if(!heldKeys_.insert(key).second)return consumedKeys_.count(key)!=0;
        auto& pressed=pressedActions_[key];
        for(const auto& a:actions_)if(a.second.enabled&&a.second.consume&&a.second.key==key){pressed.push_back(a.first);consumedKeys_.insert(key);break;}
        if(pressed.empty())for(const auto& a:actions_)if(a.second.enabled&&a.second.key==key)pressed.push_back(a.first);
        for(const auto& name:pressed){const auto& a=actions_.at(name);enqueue({name,a.owner,{},{{"phase",std::string("pressed")},{"key",key}}});}
        return consumedKeys_.count(key)!=0;
    }
    const bool consumed=consumedKeys_.erase(key)!=0;
    if(!heldKeys_.erase(key))return consumed;
    auto pressed=pressedActions_.find(key);
    if(pressed!=pressedActions_.end()){
        for(const auto& name:pressed->second){auto a=actions_.find(name);if(a!=actions_.end())enqueue({name,a->second.owner,{},{{"phase",std::string("released")},{"key",key}}});}
        pressedActions_.erase(pressed);
    }
    return consumed;
}
}

#pragma once
#include "server/Spawn.h"
#include <deque>
#include <map>
#include <set>
#include <variant>
#include <vector>
namespace nc {
using EventValue = std::variant<bool, double, std::string, std::int64_t>;
using EventData = std::map<std::string, EventValue>;
struct LuaEvent {
    std::string name, target, source;
    EventData data;
    EntityId entity = 0, other = 0, removedId = 0;
    unsigned depth = 0;
    std::uint64_t subscriptionCutoff = 0;
    std::uint64_t afterToken = 0;
};
struct EventSubscription { std::uint64_t token; std::string owner, name; int reference; };
class EventHub {
public:
    static constexpr std::size_t maxQueue = 4096, maxSubscriptions = 64, maxActions = 16, maxDeclarations = 16;
    static constexpr unsigned maxDepth = 8;
    void addOwner(const std::string& owner, std::vector<std::string> dependencies);
    void removeOwner(const std::string& owner);
    bool hasOwner(const std::string& owner) const { return owners_.count(owner) != 0; }
    const char* resolve(const std::string& owner, const std::string& name, std::string& canonical) const;
    const char* declare(const std::string& owner, const std::string& name, bool publicEvent, std::string& canonical);
    const char* registerAction(const std::string& owner, const std::string& name, std::string key, std::string& canonical,bool consume=false,bool enabled=true);
    const char* enableAction(const std::string& owner,const std::string& name,bool enabled);
    const char* subscribe(const std::string& owner, const std::string& canonical, int reference, std::uint64_t& token);
    int unsubscribe(const std::string& owner, std::uint64_t token);
    std::vector<EventSubscription> subscriptions(const std::string& name, const std::string& target = {}) const;
    bool stillSubscribed(std::uint64_t token) const { return subscriptions_.count(token) != 0; }
    const char* emit(const std::string& owner, const std::string& canonical, EventData data, unsigned depth);
    const char* enqueue(LuaEvent event);
    bool pop(LuaEvent& event);
    void resume(LuaEvent event) { queue_.push_front(std::move(event)); }
    bool key(const std::string& key, bool down);
    void releaseKeys(){const auto keys=heldKeys_;for(const auto& keyName:keys)key(keyName,false);}
    std::size_t pending() const { return queue_.size(); }
    std::size_t subscriptionCount() const { return subscriptions_.size(); }
    std::size_t actionCount() const { return actions_.size(); }
    std::uint64_t droppedEvents() const { return dropped_; }
private:
    struct Owner { std::vector<std::string> dependencies; };
    struct Declaration { std::string owner; bool isPublic; };
    struct Action { std::string owner, key; bool consume=false,enabled=true; };
    std::map<std::string, Owner> owners_;
    std::map<std::string, Declaration> declarations_;
    std::map<std::string, Action> actions_;
    std::map<std::uint64_t, EventSubscription> subscriptions_;
    std::set<std::string> heldKeys_;
    std::set<std::string> consumedKeys_;
    std::map<std::string,std::vector<std::string>> pressedActions_;
    std::deque<LuaEvent> queue_;
    std::uint64_t nextToken_ = 1;
    std::uint64_t dropped_ = 0;
};
}

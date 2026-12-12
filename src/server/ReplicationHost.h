#pragma once
#include "ReplicationSnapshot.h"
#include <map>
#include <string_view>

namespace nc::replication {
using PeerId = std::uint64_t;
using PlayerId = std::uint64_t;
enum InputButtons : std::uint32_t { jump=1, sprint=2, crouch=4, interact=8 };
struct PlayerInput {
    std::uint64_t sequence=0;
    double forward=0, strafe=0, yaw=0, pitch=0;
    std::uint32_t buttons=0;
};
struct RemotePlayer {
    PlayerId id=0;
    std::optional<LocalPlayerState> state;
    std::uint64_t acknowledged=0;
};

// PeerId comes from the authenticated adapter context, never the input payload.
class RemotePlayers {
public:
    bool join(PeerId,PlayerId);
    bool leave(PeerId);
    bool submit(PeerId,PlayerId,PlayerInput);
    std::optional<PlayerInput> take(PlayerId);
    bool publish(PlayerId,const LocalPlayerState&,std::uint64_t acknowledged);
    const RemotePlayer* get(PlayerId) const;
private:
    struct Slot {
        PeerId peer;
        RemotePlayer player;
        std::optional<PlayerInput> pending;
        std::uint64_t received=0,taken=0;
    };
    std::map<PlayerId,Slot> players_;
};

struct DataValue {
    std::string mod,channel;
    EntityId entity=0; // Zero denotes session data.
    std::uint32_t version=0;
    std::uint64_t revision=0;
    std::string payload; // Opaque bytes. Adapters or mods define their encoding.
};

class PublicData {
public:
    const char* declare(const std::string& mod,const std::string& channel,std::uint32_t version);
    const char* write(const std::string& mod,const std::string& channel,EntityId,std::string_view,std::uint64_t tick);
    const DataValue* read(const std::string& mod,const std::string& channel,EntityId) const;
    std::vector<DataValue> values() const;
    void removeEntity(EntityId);
    void removeMod(const std::string&);
private:
    using Key=std::pair<std::string,std::string>;
    struct Value { DataValue data; std::uint64_t tick=0; };
    std::map<Key,std::uint32_t> channels_;
    std::map<std::pair<Key,EntityId>,Value> values_;
    std::uint64_t revision_=0,tick_=0;
    unsigned writes_=0;
};
}

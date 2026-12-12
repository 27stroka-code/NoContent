#pragma once
#include <cstdint>
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nc::minecraft {
struct Snapshot {
    std::uint64_t generation=0, sequence=0, frames=0, bytes=0;
    bool listening=false, attached=false, playing=false, screen=false, companion=false,ultrakill=false;
    std::string phase="closed", reason, dimension,action,screenId,abilityReason;
    std::string minecraftVersion,loaderId,loaderVersion;
    double x=0,y=0,z=0,vx=0,vy=0,vz=0,yaw=0,pitch=0,health=20,stamina=3;
    unsigned capabilities=0;
    std::uint64_t actionSequence=0;
    unsigned actionWeapon=0;
    bool ground=false,offhand=false;
    double eyeHeight=1.62;
    double inputAckMs=0,inputFrameMs=0,inputUploadMs=0;
    unsigned frameWidth=0,frameHeight=0;
};
struct Frame { unsigned width=0,height=0;std::uint64_t sequence=0,inputId=0;double inputFrameMs=0;std::chrono::steady_clock::time_point receivedAt;std::vector<std::uint8_t> rgba; };
// Receive and input delivery are independent. Lua and GPU access stay on the main thread.
class BridgeSession {
public:
    BridgeSession();
    ~BridgeSession();
    BridgeSession(const BridgeSession&)=delete;
    BridgeSession& operator=(const BridgeSession&)=delete;
    bool open(const std::filesystem::path& endpoint);
    void close();
    Snapshot snapshot() const;
    std::optional<Frame> takeFrame();
    void markFrameUploaded(const Frame& frame);
    bool command(const std::string& kind,const std::string& value="",double a=0,double b=0);
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}

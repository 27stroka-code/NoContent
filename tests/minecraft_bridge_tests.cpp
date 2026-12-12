#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "platform/Sockets.h"
#include "minecraft/BridgeSession.h"
#include "minecraft/RuntimeProfile.h"
#include "json.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>
#include <stdexcept>
using Json=nlohmann::json;
using namespace nc::minecraft;
static void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
template<class F>static void until(F f){for(int i=0;i<300;i++){if(f())return;std::this_thread::sleep_for(std::chrono::milliseconds(5));}throw std::runtime_error("worker_timeout");}
static void sendBytes(SOCKET s,const std::vector<unsigned char>& bytes){std::size_t p=0;while(p<bytes.size()){int n=send(s,reinterpret_cast<const char*>(bytes.data()+p),int(bytes.size()-p),0);check(n>0,"test_send");p+=n;}}
static std::vector<unsigned char> packet(unsigned char type,const std::string& value){unsigned n=unsigned(value.size()+1);std::vector<unsigned char> out{static_cast<unsigned char>(n>>24),static_cast<unsigned char>(n>>16),static_cast<unsigned char>(n>>8),static_cast<unsigned char>(n),type};out.insert(out.end(),value.begin(),value.end());return out;}
static void receiveBytes(SOCKET s,unsigned char* data,std::size_t bytes){while(bytes){const int n=recv(s,reinterpret_cast<char*>(data),int(bytes),0);check(n>0,"test_receive");data+=n;bytes-=n;}}
static Json input(SOCKET s){
    for(int i=0;i<20;i++){unsigned char head[4];receiveBytes(s,head,4);const unsigned size=(unsigned(head[0])<<24)|(unsigned(head[1])<<16)|(unsigned(head[2])<<8)|head[3];check(size>0&&size<=4096,"test_reply_bounds");std::vector<unsigned char> body(size);receiveBytes(s,body.data(),size);if(body[0]==16)return Json::parse(body.begin()+1,body.end());check(body[0]==18,"test_reply_type");}
    throw std::runtime_error("missing_immediate_input");
}
int main(){try{
    const auto root=std::filesystem::temp_directory_path()/("nc-mc-contract-"+std::to_string(
#ifdef _WIN32
GetCurrentProcessId()
#else
getpid()
#endif
));const auto endpoint=root/"endpoint.json";
    const auto profile=root/"existing profile";
    std::filesystem::create_directories(profile/"mods");
    std::ofstream(profile/"mods"/"nocontent-bridge-client-0.1.0.jar")<<"adapter fixture";
    const auto launcher=root/"launcher.json";
    {std::ofstream f(launcher);f<<Json{{"schema",1},{"mode","attach"},{"gameDirectory",profile.u8string()}};}
    BridgeSession host;check(host.open(endpoint),"listener_open");Json config;{std::ifstream f(endpoint);f>>config;}
    const auto profileEndpoint=profile/"config"/"nocontent-bridge-endpoint.json";
    {Json mirrored;std::ifstream f(profileEndpoint);f>>mirrored;check(mirrored==config,"profile_endpoint_matches_private_listener");}
    until([&]{return host.snapshot().reason=="start_selected_profile";});
    check(host.snapshot().listening&&!host.snapshot().attached,"manual_profile_waits_without_launcher");
    auto connect=[&]{SOCKET s=socket(AF_INET,SOCK_STREAM,0);sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);address.sin_port=htons(config["port"].get<unsigned short>());check(::connect(s,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0,"loopback_connect");return s;};
    auto hello=[&](SOCKET s,const std::string& version="21.1.238"){sendBytes(s,packet(1,Json{{"protocol",1},{"minecraft","1.21.1"},{"neoforge",version},{"token",config["token"]}}.dump()));until([&]{return host.snapshot().attached;});};
    {auto s=connect();sendBytes(s,packet(1,"{\"token\":\"wrong\"}"));until([&]{return host.snapshot().reason=="runtime_profile_mismatch";});check(!host.snapshot().attached,"bad_token_denied");closesocket(s);}
    {auto s=connect();sendBytes(s,packet(1,"{\"token\":\""+config["token"].get<std::string>()+"\""));until([&]{return host.snapshot().reason=="invalid_ipc_json";});check(host.snapshot().reason.find(config["token"].get<std::string>())==std::string::npos,"parse_error_must_not_echo_secret");closesocket(s);}
    auto s=connect();hello(s);const auto generation=host.snapshot().generation;
    Json state={{"sequence",1},{"playing",true},{"x",-16.25},{"y",64},{"z",17},{"vx",29.7},{"vy",0},{"vz",0},{"yaw",90},{"pitch",0},{"health",20},{"companion",false},{"capabilities",63}};
    state["offhand"]=true;sendBytes(s,packet(2,state.dump()));until([&]{return host.snapshot().sequence==1;});check(host.snapshot().offhand&&host.snapshot().x==-16.25&&host.snapshot().capabilities==0,"typed_state_no_unnegotiated_capabilities");
    check(host.command("key","87",1),"ordered_input_enqueue");check(!host.command("arbitrary_native_command"),"command_allowlist");
    // Java sends no more state/frame data here. Input must still arrive now.
    const auto delivered=input(s);check(delivered.at("kind")=="key"&&delivered.at("a")==1,"input_without_frame_clock");
    sendBytes(s,packet(5,Json{{"id",delivered.at("id")}}.dump()));until([&]{return host.snapshot().inputAckMs>0;});
    // A real RGBA frame, including packet header; no renderer or Minecraft claim is made here.
    std::vector<unsigned char> frame{0,0,0,29,3,0,0,0,2,0,0,0,2,0,0,0,1};frame.insert(frame.end(),16,123);sendBytes(s,frame);
    until([&]{return host.snapshot().frames==1;});auto image=host.takeFrame();check(image&&image->rgba.size()==16&&image->rgba.front()==123,"frame_mailbox");check(!host.takeFrame(),"frame_consumed_once");
    // A partial Full HD upload blocks the receiver, but cannot block the sender.
    const unsigned fullSize=1920*1080*4+13;std::vector<unsigned char> full{static_cast<unsigned char>(fullSize>>24),static_cast<unsigned char>(fullSize>>16),static_cast<unsigned char>(fullSize>>8),static_cast<unsigned char>(fullSize),3,0,0,7,128,0,0,4,56,0,0,0,2};full.resize(fullSize+4,211);
    sendBytes(s,std::vector<unsigned char>(full.begin(),full.begin()+1024));
    check(host.command("key","87",0),"release_during_large_frame");const auto released=input(s);check(released.at("a")==0,"release_must_not_wait_for_frame_upload");
    sendBytes(s,std::vector<unsigned char>(full.begin()+1024,full.end()));until([&]{return host.snapshot().frames==2;});image=host.takeFrame();check(image&&image->width==1920&&image->height==1080&&image->rgba.size()==1920*1080*4&&image->rgba.back()==211,"full_hd_frame_integrity");
    // A rendered-input marker is independent of the earlier delivery ACK.
    const auto renderedId=released.at("id").get<std::uint64_t>();
    sendBytes(s,packet(5,Json{{"id",renderedId}}.dump()));
    std::vector<unsigned char> timed{0,0,0,37,6,0,0,0,2,0,0,0,2,0,0,0,3};
    for(int shift=56;shift>=0;shift-=8)timed.push_back(static_cast<unsigned char>(renderedId>>shift));timed.insert(timed.end(),16,42);sendBytes(s,timed);
    until([&]{return host.snapshot().frames==3;});image=host.takeFrame();
    check(image&&image->inputId==renderedId&&image->rgba.front()==42&&image->inputFrameMs>0,"frame_correlated_after_delivery_ack");
    host.markFrameUploaded(*image);check(host.snapshot().inputUploadMs>=image->inputFrameMs,"measure_input_through_texture_upload");
    sendBytes(s,packet(2,state.dump()));until([&]{return !host.snapshot().attached;});check(host.snapshot().reason=="stale_snapshot","duplicate_sequence_rejected");closesocket(s);
    for(const auto* version:{"21.1.237","21.2.0","21.1.264-beta","21.1.9999999999"}){
        const auto previous=host.snapshot().generation;
        s=connect();sendBytes(s,packet(1,Json{{"protocol",1},{"minecraft","1.21.1"},{"neoforge",version},{"token",config["token"]}}.dump()));
        // Wait for this peer to close rather than observing the previous error.
        char reply;check(recv(s,&reply,1,0)==0,"unsupported_loader_disconnect");
        check(!host.snapshot().attached&&host.snapshot().generation==previous,"unsupported_loader_rejected");closesocket(s);
    }
    s=connect();hello(s,"21.1.264");check(host.snapshot().generation>generation&&host.snapshot().sequence==0,"winterF_loader_patch_and_reconnect");
    // Huge declared lengths must be rejected before allocating or reading the payload.
    sendBytes(s,{127,255,255,255});until([&]{return host.snapshot().reason=="ipc_size_limit";});closesocket(s);
    host.close();check(!std::filesystem::exists(endpoint),"secret_endpoint_removed");
    check(!std::filesystem::exists(profileEndpoint),"profile_secret_endpoint_removed");
    {std::ofstream f(launcher);f<<Json{{"schema",1},{"mode","attach"},{"gameDirectory",(root/"missing profile").u8string()}};}
    check(host.open(endpoint),"missing_profile_listener");until([&]{return host.snapshot().reason=="launcher_configuration_failed";});host.close();
    {std::ofstream f(launcher);f<<Json{{"schema",1},{"mode","unsupported"}};}
    check(host.open(endpoint),"unsupported_mode_listener");until([&]{return host.snapshot().reason=="launcher_configuration_failed";});host.close();
    const Json forgePolicy={{"schema",1},{"minecraft","1.20.1"},{"loader","forge"},{"loaderVersion","47.4.28"},{"clientJar","nocontent-bridge-forge1201-client-0.1.0.jar"}};
    const auto policy=RuntimeProfile::parse(forgePolicy);
    check(policy.accepts(Json{{"minecraft","1.20.1"},{"loader","forge"},{"loaderVersion","47.4.28"}}),"forge_exact_policy");
    for(const auto* v:{"47.4.10","47.4.29","47.4.28-beta","47.4.28.0","47.4.99999999"})check(!policy.accepts(Json{{"minecraft","1.20.1"},{"loader","forge"},{"loaderVersion",v}}),"forge_other_version_rejected");
    check(!policy.accepts(Json{{"minecraft","1.21.1"},{"loader","forge"},{"loaderVersion","47.4.28"}}),"wrong_game_rejected");
    auto badPolicy=forgePolicy;badPolicy["clientJar"]="../other.jar";
    bool rejected=false;try{RuntimeProfile::parse(badPolicy);}catch(...){rejected=true;}check(rejected,"adapter_path_traversal_rejected");
    std::ofstream(profile/"mods"/policy.clientJar)<<"forge fixture";
    {std::ofstream f(launcher);f<<Json{{"schema",1},{"mode","attach"},{"gameDirectory",profile.u8string()},{"runtime",forgePolicy}};}
    check(host.open(endpoint),"forge_listener");{std::ifstream f(endpoint);f>>config;}
    check(config["minecraft"]=="1.20.1"&&config["runtime"]==forgePolicy&&!config.contains("neoforgeMin"),"forge_endpoint_truthful");
    until([&]{return host.snapshot().reason=="start_selected_profile";});
    s=connect();sendBytes(s,packet(1,Json{{"protocol",1},{"minecraft","1.20.1"},{"loader","forge"},{"loaderVersion","47.4.28"},{"token",config["token"]}}.dump()));
    until([&]{return host.snapshot().attached;});check(host.command("key","65",1),"forge_input");check(input(s)["value"]=="65","forge_ordered_input");
    closesocket(s);host.close();check(!std::filesystem::exists(profileEndpoint),"forge_rendezvous_removed");
    {std::ofstream f(launcher);f<<Json{{"schema",1},{"runtime",badPolicy}};}
    check(!host.open(endpoint)&&host.snapshot().reason=="runtime_profile_invalid","invalid_policy_fails_closed");
    std::filesystem::remove(profile/"mods"/policy.clientJar);
    std::filesystem::remove(launcher);std::filesystem::remove(profile/"mods"/"nocontent-bridge-client-0.1.0.jar");std::filesystem::remove(profile/"mods");std::filesystem::remove(profile/"config");std::filesystem::remove(profile);std::filesystem::remove(root);
    std::cout<<"PASS existing profile, authentication, full-duplex input while idle and during Full HD upload, input acknowledgement, RGBA, bounds, reconnect, cleanup\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}

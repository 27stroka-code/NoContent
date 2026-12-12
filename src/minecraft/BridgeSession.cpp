#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "platform/Sockets.h"
#ifdef _WIN32
#include <bcrypt.h>
#include <sddl.h>
#else
#include <sys/random.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif
#include "BridgeSession.h"
#include "RuntimeProfile.h"
#include "json.hpp"
#include <atomic>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <deque>
#include <mutex>
#include <thread>
#include <algorithm>
#include <stdexcept>
#include <fstream>
#include <cwctype>

namespace nc::minecraft {
using Json=nlohmann::json;
namespace {
constexpr std::size_t maxMessage=1920*1080*4+64;
std::uint32_t be32(const unsigned char* p){return (unsigned(p[0])<<24)|(unsigned(p[1])<<16)|(unsigned(p[2])<<8)|p[3];}
void put32(std::vector<unsigned char>& p,unsigned v){p.push_back(v>>24);p.push_back(v>>16);p.push_back(v>>8);p.push_back(v);}
bool receive(SOCKET s,void* data,std::size_t size){auto* p=static_cast<char*>(data);while(size){const int n=recv(s,p,int(size),0);if(n<=0)return false;p+=n;size-=n;}return true;}
bool transmit(SOCKET s,const std::vector<unsigned char>& data){std::size_t p=0;while(p<data.size()){const int n=send(s,reinterpret_cast<const char*>(data.data()+p),int(data.size()-p),
#ifdef _WIN32
0
#else
MSG_NOSIGNAL
#endif
);if(n<=0)return false;p+=n;}return true;}
std::vector<unsigned char> packet(unsigned char type,const std::string& text){std::vector<unsigned char> out;put32(out,unsigned(text.size()+1));out.push_back(type);out.insert(out.end(),text.begin(),text.end());return out;}
bool privateFile(const std::filesystem::path& path,const std::string& text){
#ifdef _WIN32
    HANDLE token=nullptr;if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))return false;
    DWORD bytes=0;GetTokenInformation(token,TokenUser,nullptr,0,&bytes);std::vector<unsigned char> buffer(bytes);
    const bool ok=GetTokenInformation(token,TokenUser,buffer.data(),bytes,&bytes)!=FALSE;CloseHandle(token);if(!ok)return false;
    LPWSTR sid=nullptr;if(!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid,&sid))return false;
    std::wstring sddl=L"D:P(A;;GA;;;";sddl+=sid;sddl+=L")";LocalFree(sid);PSECURITY_DESCRIPTOR sd=nullptr;
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(),SDDL_REVISION_1,&sd,nullptr))return false;
    SECURITY_ATTRIBUTES sa{sizeof(sa),sd,FALSE};
    // A fresh file receives an explicit owner-only DACL, never a permissive old ACL.
    DeleteFileW(path.c_str());HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,&sa,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);LocalFree(sd);
    if(file==INVALID_HANDLE_VALUE)return false;DWORD written=0;const bool result=WriteFile(file,text.data(),DWORD(text.size()),&written,nullptr)&&written==text.size();CloseHandle(file);return result;
#else
    // No permissive creation window, no following an attacker-supplied symlink.
    ::unlink(path.c_str());const int fd=::open(path.c_str(),O_CREAT|O_EXCL|O_WRONLY|O_CLOEXEC|O_NOFOLLOW,0600);
    if(fd<0)return false;std::size_t offset=0;
    while(offset<text.size()){const auto n=::write(fd,text.data()+offset,text.size()-offset);if(n<0&&errno==EINTR)continue;if(n<=0){::close(fd);return false;}offset+=std::size_t(n);}
    return ::close(fd)==0;
#endif
}
bool finiteNumber(const Json& j,const char* key,double& out,double limit){
    if(!j.contains(key)||!j[key].is_number())return false;const double n=j[key].get<double>();if(!std::isfinite(n)||std::abs(n)>limit)return false;out=n;return true;
}
std::wstring quotedArgument(const std::wstring& value){
    std::wstring out=L"\"";std::size_t slashes=0;
    for(auto c:value){if(c==L'\\'){++slashes;continue;}if(c==L'\"'){out.append(slashes*2+1,L'\\');out+=c;}else{out.append(slashes,L'\\');out+=c;}slashes=0;}
    out.append(slashes*2,L'\\');out+=L'\"';return out;
}
enum class LaunchResult {ready,manual,invalid};
LaunchResult launchConfiguredRuntime(const std::filesystem::path& config,const RuntimeProfile& profile){
    if(!std::filesystem::exists(config))return LaunchResult::ready;
    if(std::filesystem::file_size(config)>8192)return LaunchResult::invalid;
    std::ifstream file(config);Json j;file>>j;
    if(j.value("schema",1)!=1)return LaunchResult::invalid;
    const auto mode=j.value("mode",std::string("launcher"));
    if(mode=="attach"){
        const auto directory=std::filesystem::u8path(j.at("gameDirectory").get<std::string>());
        if(!directory.is_absolute()||!std::filesystem::is_directory(directory)||!std::filesystem::is_regular_file(directory/"mods"/profile.clientJar))return LaunchResult::invalid;
        return LaunchResult::manual;
    }
    if(mode!="launcher")return LaunchResult::invalid;
    const auto program=std::filesystem::u8path(j.at("program").get<std::string>());
    if(!program.is_absolute()||!std::filesystem::is_regular_file(program))return LaunchResult::invalid;
#ifdef _WIN32
    auto name=program.filename().wstring();std::transform(name.begin(),name.end(),name.begin(),[](wchar_t c){return wchar_t(towlower(c));});
    if(name!=L"prismlauncher.exe"&&name!=L"multimc.exe")return LaunchResult::invalid;
    std::wstring command=quotedArgument(program.wstring());auto args=j.at("arguments").get<std::vector<std::string>>();if(args.size()>16)return LaunchResult::invalid;
    for(const auto& arg:args){if(arg.size()>1024||arg.find('\0')!=std::string::npos)return LaunchResult::invalid;command+=L" "+quotedArgument(std::filesystem::u8path(arg).wstring());}
    STARTUPINFOW startup{};startup.cb=sizeof(startup);PROCESS_INFORMATION process{};
    if(!CreateProcessW(program.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,program.parent_path().c_str(),&startup,&process))return LaunchResult::invalid;
    CloseHandle(process.hThread);CloseHandle(process.hProcess);return LaunchResult::ready;
#else
    const auto name=program.filename().string();if(name!="prismlauncher"&&name!="PrismLauncher"&&name!="multimc"&&name!="MultiMC")return LaunchResult::invalid;
    auto args=j.at("arguments").get<std::vector<std::string>>();if(args.size()>16)return LaunchResult::invalid;
    std::vector<std::string> values{program.string()};for(const auto& arg:args){if(arg.size()>1024||arg.find('\0')!=std::string::npos)return LaunchResult::invalid;values.push_back(arg);}
    std::vector<char*> argv;for(auto& value:values)argv.push_back(value.data());argv.push_back(nullptr);
    pid_t pid=0;if(posix_spawn(&pid,program.c_str(),nullptr,nullptr,argv.data(),environ)!=0)return LaunchResult::invalid;
    std::thread([pid]{int status;while(waitpid(pid,&status,0)<0&&errno==EINTR){}}).detach();return LaunchResult::ready;
#endif
}
}
struct BridgeSession::Impl {
    mutable std::mutex mutex;
    std::mutex commandMutex;
    std::condition_variable commandReady;
    Snapshot state;
    std::optional<Frame> frame;
    std::deque<std::vector<unsigned char>> commands;
    std::deque<std::pair<std::uint64_t,std::chrono::steady_clock::time_point>> inputTimes,frameInputTimes;
    std::uint64_t inputId=0;
    std::thread worker;
    std::atomic<bool> stop{false};
    std::atomic<SOCKET> listener{INVALID_SOCKET},peer{INVALID_SOCKET};
    std::filesystem::path endpoint,profileEndpoint;
    std::string token;
    RuntimeProfile profile;
    bool wsa=false;
    void error(const char* why){std::lock_guard<std::mutex> lock(mutex);state.attached=state.playing=state.companion=false;state.capabilities=0;state.reason=why;state.phase="waiting_runtime";frame.reset();}
    void run(){
        while(!stop){
            SOCKET s=accept(listener.load(),nullptr,nullptr);if(s==INVALID_SOCKET)break;peer=s;
#ifdef _WIN32
            DWORD timeout=2500;
#else
            timeval timeout{2,500000};
#endif
            setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout));setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout));
            int yes=1;setsockopt(s,IPPROTO_TCP,TCP_NODELAY,reinterpret_cast<const char*>(&yes),sizeof(yes));
            bool authenticated=false,fault=false;std::uint64_t sequence=0;
            std::atomic<bool> connectionClosed{false},writeFailed{false};
            std::thread sender;
            try{while(!stop){
                std::array<unsigned char,4> head{};if(!receive(s,head.data(),head.size()))break;
                const auto length=be32(head.data());if(!length||length>maxMessage)throw std::runtime_error("ipc_size_limit");
                std::vector<unsigned char> data(length);if(!receive(s,data.data(),data.size()))break;
                const auto type=data[0];
                if(!authenticated){
                    if(type!=1||length>4096)throw std::runtime_error("ipc_hello_required");
                    const auto hello=Json::parse(data.begin()+1,data.end());
                    if(hello.value("protocol",0)!=1||hello.value("token",std::string{})!=token||!profile.accepts(hello))throw std::runtime_error("runtime_profile_mismatch");
                    authenticated=true;{std::lock_guard<std::mutex> lock(mutex);++state.generation;state.sequence=0;state.attached=true;state.phase="runtime_attached";state.reason.clear();state.minecraftVersion=profile.minecraft;state.loaderId=profile.loader;state.loaderVersion=hello.value("loaderVersion",hello.value("neoforge",std::string{}));}
                    sender=std::thread([&,s]{
                        while(!stop&&!connectionClosed){
                            std::deque<std::vector<unsigned char>> pending;
                            {std::unique_lock<std::mutex> lock(commandMutex);commandReady.wait(lock,[&]{return stop||connectionClosed||!commands.empty();});
                            if(stop||connectionClosed)break;pending.swap(commands);}
                            for(const auto& command:pending)if(!transmit(s,command)){writeFailed=true;connectionClosed=true;shutdown(s,SD_BOTH);commandReady.notify_all();return;}
                        }
                    });
                }else if(type==2){
                    if(length>32768)throw std::runtime_error("snapshot_limit");const auto j=Json::parse(data.begin()+1,data.end());
                    Snapshot next;{std::lock_guard<std::mutex> lock(mutex);next=state;}
                    const auto seq=j.at("sequence").get<std::uint64_t>();if(seq<=next.sequence)throw std::runtime_error("stale_snapshot");next.sequence=seq;
                    next.playing=j.value("playing",false);next.screen=j.value("screen",true);next.phase=next.playing?"play":"runtime_menu";
                    next.screenId=j.value("screen_id",std::string{});if(next.screenId.size()>256)throw std::runtime_error("screen_id_limit");
                    next.dimension=j.value("dimension",std::string{});if(next.dimension.size()>256)throw std::runtime_error("dimension_limit");
                    if(!finiteNumber(j,"x",next.x,3.1e7)||!finiteNumber(j,"y",next.y,3.1e7)||!finiteNumber(j,"z",next.z,3.1e7)||!finiteNumber(j,"vx",next.vx,1000)||!finiteNumber(j,"vy",next.vy,1000)||!finiteNumber(j,"vz",next.vz,1000)||!finiteNumber(j,"yaw",next.yaw,1e9)||!finiteNumber(j,"pitch",next.pitch,90)||!finiteNumber(j,"health",next.health,1e6))throw std::runtime_error("invalid_snapshot");
                    next.companion=j.value("companion",false);next.ultrakill=j.value("ultrakill",false);next.capabilities=j.value("capabilities",0u);if(!next.companion){next.capabilities=0;next.ultrakill=false;}
                    next.abilityReason=j.value("ability_reason",std::string{});if(next.abilityReason.size()>64||next.capabilities>127)throw std::runtime_error("invalid_capabilities");
                    next.stamina=j.value("stamina",3.);if(!std::isfinite(next.stamina)||next.stamina<0||next.stamina>3)throw std::runtime_error("invalid_stamina");
                    next.action=j.value("action",std::string{});next.actionSequence=j.value("action_sequence",std::uint64_t{});next.actionWeapon=j.value("action_weapon",0u);next.ground=j.value("ground",false);next.offhand=j.value("offhand",false);
                    if(next.action.size()>24||next.actionWeapon>3)throw std::runtime_error("invalid_action");
                    next.eyeHeight=j.value("eye_height",1.62);
                    if(!std::isfinite(next.eyeHeight)||next.eyeHeight<.1||next.eyeHeight>4)throw std::runtime_error("invalid_hud_state");
                    {std::lock_guard<std::mutex> lock(mutex);next.inputUploadMs=state.inputUploadMs;state=std::move(next);}
                }else if(type==3||type==6){
                    const unsigned header=type==6?21:13;
                    if(length<header)throw std::runtime_error("frame_header");Frame next;next.width=be32(&data[1]);next.height=be32(&data[5]);next.sequence=be32(&data[9]);
                    if(!next.width||!next.height||next.width>1920||next.height>1080||length!=header+std::size_t(next.width)*next.height*4||next.sequence<=sequence)throw std::runtime_error("invalid_frame");sequence=next.sequence;next.receivedAt=std::chrono::steady_clock::now();
                    if(type==6){
                        next.inputId=(std::uint64_t(be32(&data[13]))<<32)|be32(&data[17]);
                        std::lock_guard<std::mutex> lock(commandMutex);
                        if(next.inputId>inputId)throw std::runtime_error("invalid_frame_input");
                        // Keep this separate from delivery ACKs: an applied command
                        // is not evidence that its resulting picture has arrived.
                        while(!frameInputTimes.empty()&&frameInputTimes.front().first<=next.inputId){
                            if(frameInputTimes.front().first==next.inputId)next.inputFrameMs=std::chrono::duration<double,std::milli>(next.receivedAt-frameInputTimes.front().second).count();
                            frameInputTimes.pop_front();
                        }
                    }
                    next.rgba.assign(data.begin()+header,data.end());
                    {std::lock_guard<std::mutex> lock(mutex);++state.frames;state.bytes+=data.size();state.frameWidth=next.width;state.frameHeight=next.height;if(next.inputFrameMs>0)state.inputFrameMs=next.inputFrameMs;frame=std::move(next);}
                }else if(type==4){if(length!=1)throw std::runtime_error("heartbeat_size");}
                else if(type==5){
                    if(length>256)throw std::runtime_error("input_ack_limit");
                    const auto id=Json::parse(data.begin()+1,data.end()).at("id").get<std::uint64_t>();
                    double elapsed=0;{std::lock_guard<std::mutex> lock(commandMutex);
                        if(id>inputId)throw std::runtime_error("invalid_input_ack");
                        while(!inputTimes.empty()&&inputTimes.front().first<=id){if(inputTimes.front().first==id)elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-inputTimes.front().second).count();inputTimes.pop_front();}}
                    if(elapsed>0){std::lock_guard<std::mutex> lock(mutex);state.inputAckMs=elapsed;}
                }
                else throw std::runtime_error("unknown_ipc_message");
                // Replies no longer wait for another frame/snapshot from Java.
                {std::lock_guard<std::mutex> lock(commandMutex);if(commands.size()>=512)throw std::runtime_error("runtime_write_backpressure");commands.push_back(packet(18,"{\"renderInputAck\":true}"));}commandReady.notify_one();
            }}catch(const Json::exception&){fault=true;error("invalid_ipc_json");}
            catch(const std::exception& e){fault=true;error(e.what());}
            connectionClosed=true;commandReady.notify_all();shutdown(s,SD_BOTH);if(sender.joinable())sender.join();
            if(writeFailed&&!stop&&!fault){fault=true;error("runtime_write_failed");}
            if(peer.exchange(INVALID_SOCKET)==s){shutdown(s,SD_BOTH);closesocket(s);}if(!stop&&!fault)error("runtime_disconnected");
            {std::lock_guard<std::mutex> lock(commandMutex);commands.clear();inputTimes.clear();frameInputTimes.clear();}
        }
    }
};
BridgeSession::BridgeSession():impl_(std::make_unique<Impl>()){}
BridgeSession::~BridgeSession(){close();}
bool BridgeSession::open(const std::filesystem::path& endpoint){
    close();auto& p=*impl_;p.profile=RuntimeProfile{};
    const auto policyFile=endpoint.parent_path()/"launcher.json";
    try{
        if(std::filesystem::is_regular_file(policyFile)&&std::filesystem::file_size(policyFile)<=8192){
            Json config;std::ifstream file(policyFile);file>>config;
            if(config.contains("runtime"))p.profile=RuntimeProfile::parse(config.at("runtime"));
        }
    }catch(...){std::lock_guard<std::mutex> lock(p.mutex);p.state.reason="runtime_profile_invalid";return false;}

    std::array<unsigned char,32> secret{};
#ifdef _WIN32
    WSADATA data{};if(WSAStartup(MAKEWORD(2,2),&data))return false;p.wsa=true;
    if(BCryptGenRandom(nullptr,secret.data(),ULONG(secret.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)!=0){close();return false;}
#else
    std::size_t randomBytes=0;while(randomBytes<secret.size()){auto n=getrandom(secret.data()+randomBytes,secret.size()-randomBytes,0);if(n<0&&errno==EINTR)continue;if(n<=0)return false;randomBytes+=std::size_t(n);}
#endif
    static const char* hex="0123456789abcdef";p.token.clear();for(auto b:secret){p.token+=hex[b>>4];p.token+=hex[b&15];}
    SOCKET s=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);p.listener=s;
#ifdef _WIN32
    int exclusive=1;setsockopt(s,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&exclusive),sizeof(exclusive));
#else
    if(s!=INVALID_SOCKET)fcntl(s,F_SETFD,FD_CLOEXEC);
#endif
    sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);addr.sin_port=0;
    if(s==INVALID_SOCKET||bind(s,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))||listen(s,1)){close();return false;}
#ifdef _WIN32
    int bytes=sizeof(addr);
#else
    socklen_t bytes=sizeof(addr);
#endif
    getsockname(s,reinterpret_cast<sockaddr*>(&addr),&bytes);p.endpoint=endpoint;std::filesystem::create_directories(endpoint.parent_path());
    Json j={{"protocol",1},{"host","127.0.0.1"},{"port",ntohs(addr.sin_port)},{"token",p.token},{"minecraft","1.21.1"},{"neoforgeMin","21.1.238"},{"neoforgeMaxExclusive","21.2"}};
    j["runtime"]=p.profile.describe();j["minecraft"]=p.profile.minecraft;
    if(p.profile.loader=="neoforge"&&p.profile.exact.empty()){j["neoforgeMin"]=p.profile.minimum;j["neoforgeMaxExclusive"]=p.profile.maximum;}
    else{j.erase("neoforgeMin");j.erase("neoforgeMaxExclusive");}
    if(!privateFile(endpoint,j.dump())){close();return false;}
    // A profile-local rendezvous also works when a launcher's Java process sees a
    // different AppData view. It contains the same short-lived loopback secret.
    const auto launcher=endpoint.parent_path()/"launcher.json";
    if(std::filesystem::is_regular_file(launcher)&&std::filesystem::file_size(launcher)<=8192){
        try{
            std::ifstream file(launcher);Json config;file>>config;
            if(config.value("schema",1)==1&&config.value("mode",std::string{})=="attach"){
                const auto directory=std::filesystem::u8path(config.at("gameDirectory").get<std::string>());
                if(directory.is_absolute()&&std::filesystem::is_directory(directory)&&std::filesystem::is_regular_file(directory/"mods"/p.profile.clientJar)){
                    p.profileEndpoint=directory/"config"/"nocontent-bridge-endpoint.json";
                    std::filesystem::create_directories(p.profileEndpoint.parent_path());
                    if(!privateFile(p.profileEndpoint,j.dump())){close();return false;}
                }
            }
        }catch(const Json::exception&){} // The normal launcher diagnostic reports malformed settings.
    }
    {std::lock_guard<std::mutex> lock(p.mutex);const auto generation=p.state.generation+1;p.state={};p.state.generation=generation;p.state.listening=true;p.state.phase="waiting_runtime";}
    p.stop=false;p.worker=std::thread([&p]{
        const auto listener=p.listener.load();if(p.stop||listener==INVALID_SOCKET)return;
        fd_set sockets;FD_ZERO(&sockets);FD_SET(listener,&sockets);timeval wait{1,0};
        const int existing=select(int(listener)+1,&sockets,nullptr,nullptr,&wait);
        if(!p.stop&&existing==0)try{const auto result=launchConfiguredRuntime(p.endpoint.parent_path()/"launcher.json",p.profile);if(result!=LaunchResult::ready){std::lock_guard<std::mutex> lock(p.mutex);p.state.reason=result==LaunchResult::manual?"start_selected_profile":"launcher_configuration_failed";}}catch(...){std::lock_guard<std::mutex> lock(p.mutex);p.state.reason="launcher_configuration_failed";}
        if(!p.stop)p.run();
    });return true;
}
void BridgeSession::close(){
    auto& p=*impl_;p.stop=true;p.commandReady.notify_all();const auto l=p.listener.exchange(INVALID_SOCKET);if(l!=INVALID_SOCKET){shutdown(l,SD_BOTH);closesocket(l);}
    const auto s=p.peer.load();if(s!=INVALID_SOCKET)shutdown(s,SD_BOTH);if(p.worker.joinable())p.worker.join();
#ifdef _WIN32
    if(p.wsa){WSACleanup();p.wsa=false;}
#endif
    if(!p.endpoint.empty()){std::error_code ec;std::filesystem::remove(p.endpoint,ec);p.endpoint.clear();}
    if(!p.profileEndpoint.empty()){std::error_code ec;std::filesystem::remove(p.profileEndpoint,ec);p.profileEndpoint.clear();}
    {std::lock_guard<std::mutex> lock(p.mutex);auto g=p.state.generation;p.state={};p.state.generation=g;p.frame.reset();}
    {std::lock_guard<std::mutex> lock(p.commandMutex);p.commands.clear();p.inputTimes.clear();p.frameInputTimes.clear();}p.token.clear();
}
Snapshot BridgeSession::snapshot() const{std::lock_guard<std::mutex> lock(impl_->mutex);return impl_->state;}
std::optional<Frame> BridgeSession::takeFrame(){std::lock_guard<std::mutex> lock(impl_->mutex);auto out=std::move(impl_->frame);impl_->frame.reset();return out;}
void BridgeSession::markFrameUploaded(const Frame& frame){
    if(frame.inputFrameMs<=0)return;
    const double elapsed=frame.inputFrameMs+std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-frame.receivedAt).count();
    std::lock_guard<std::mutex> lock(impl_->mutex);impl_->state.inputUploadMs=elapsed;
}
bool BridgeSession::command(const std::string& kind,const std::string& value,double a,double b){
    if(!snapshot().attached||kind.size()>24||value.size()>512||value.find('\0')!=std::string::npos||!std::isfinite(a)||!std::isfinite(b)||std::abs(a)>1e6||std::abs(b)>1e6)return false;
    static const std::array<const char*,13> allowed={"key","mouse","button","scroll","char","connect","disconnect","focus","companion","ultrakill","attack","zoom","video"};
    if(std::find_if(allowed.begin(),allowed.end(),[&](const char* n){return kind==n;})==allowed.end())return false;
    std::unique_lock<std::mutex> lock(impl_->commandMutex);
    if(impl_->commands.size()>=256){lock.unlock();close();return false;}
    const auto id=++impl_->inputId;
    impl_->commands.push_back(packet(16,Json{{"kind",kind},{"value",value},{"a",a},{"b",b},{"id",id}}.dump()));
    const auto now=std::chrono::steady_clock::now();
    impl_->inputTimes.emplace_back(id,now);if(impl_->inputTimes.size()>512)impl_->inputTimes.pop_front();
    impl_->frameInputTimes.emplace_back(id,now);if(impl_->frameInputTimes.size()>512)impl_->frameInputTimes.pop_front();
    lock.unlock();impl_->commandReady.notify_one();return true;
}
}

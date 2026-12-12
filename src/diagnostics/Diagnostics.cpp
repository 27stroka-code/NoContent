#include "Diagnostics.h"
#include "Platform.h"
#include "Report.h"
#include "mods/ModRegistry.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace nc::diagnostics {
namespace {
using Clock=std::chrono::steady_clock;
constexpr unsigned maxEvents=512,maxReports=24,historySize=160;
constexpr std::size_t segmentBytes=1024*1024;
constexpr const char* levels[]{"TRACE","DEBUG","INFO","WARN","ERROR","FATAL"};
struct Event {
    Level level;
    std::string subsystem,operation,message,mod,object,code;
    std::string file,function,source;
    int line=0;
    std::uint64_t id{};
    std::int64_t timestamp{},elapsed{};
};
struct Report {
    Event event;
    std::string status,title,cause,possible,action,file,stack,source,function,dependency;
    int line=0;
    bool confirmed=false,retired=false,game=true,notify=false;
};
struct Seen {
    Event sample;
    unsigned repeat=0;
};
struct State {
    Options options;
    std::filesystem::path session;
    std::string id;
    Clock::time_point started;
    std::atomic<unsigned> minimum{99},lost{0};
    std::atomic<std::uint64_t> sequence{0};
    std::atomic<bool> available{false};
    bool stopping=false,contextDirty=false;
    std::mutex lock;
    std::condition_variable wake;
    std::thread worker;
    std::deque<Event> queue;
    std::deque<Report> reports;
    std::deque<Json> history;
    Json metadata=Json::object(),runtime=Json::object();
    std::unordered_map<std::string,Seen> seen;
    std::ofstream stream;
    std::size_t bytes=0;
    unsigned reportsWritten=0;
};
State& state(){static State value;return value;}
std::string bounded(std::string_view view,unsigned limit=2048){return std::string(view.substr(0,limit));}
Event event(Level level,std::string_view subsystem,std::string_view operation,std::string_view message,
            std::string_view owner,std::string_view object,std::string_view code,CodeLocation location={}){
    auto& s=state();
    return {level,bounded(subsystem,32),bounded(operation,80),bounded(message),bounded(owner,100),
            bounded(object,240),bounded(code,40),bounded(location.file,512),bounded(location.function,80),
            bounded(location.excerpt,1280),location.line,++s.sequence,nowMs(),
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-s.started).count()};
}
void removeOld(const std::filesystem::path& root,const std::string& current){
    std::error_code error;
    std::vector<std::filesystem::path> histories;
    for(const auto& entry:std::filesystem::directory_iterator(root,error)){
        const auto name=entry.path().filename().string();
        if(name==current||name.rfind("session-",0)!=0||name.find_first_not_of("session-0123456789")!=std::string::npos)continue;
        if(std::filesystem::is_regular_file(entry.path()/"complete",error))histories.push_back(entry.path());
    }
    std::sort(histories.begin(),histories.end(),std::greater<>());
    for(std::size_t i=11;i<histories.size();++i){
        const auto path=std::filesystem::canonical(histories[i],error);
        if(error||path.parent_path()!=root)continue;
        // Session files are flat. Never traverse an unexpected directory or junction.
        for(const auto& item:std::filesystem::directory_iterator(path,error)){
            const auto status=item.symlink_status(error);
            if(!error&&std::filesystem::is_regular_file(status))std::filesystem::remove(item.path(),error);
        }
        std::filesystem::remove(path,error);
    }
}
Json convert(const Event& e,unsigned repeat=0){
    Json data{{"utc",utc(e.timestamp)},{"elapsed_ms",e.elapsed},{"level",levels[unsigned(e.level)]},
              {"subsystem",scrub(e.subsystem)},{"operation",scrub(e.operation)},{"mod_id",scrub(e.mod)},
              {"message",scrub(e.message)}};
    if(!e.file.empty())data["file"]=scrub(e.file);
    if(e.line>0)data["line"]=e.line;
    if(!e.function.empty())data["function"]=scrub(e.function);
    if(!e.source.empty())data["source_excerpt"]=scrub(e.source);
    if(!e.object.empty())data["object"]=scrub(e.object);
    if(!e.code.empty())data["code"]=e.code;
    if(e.code=="NC-PHY-001"||e.code=="NC-MAT-001"||e.code=="NC-LUA-004"||e.code=="NC-UI-001")data["status"]="OPERATION_REJECTED";
    if(repeat)data["repeat"]=repeat;
    return data;
}
void writeEvent(State& s,const Event& e,unsigned repeat=0){
    const auto data=convert(e,repeat);
    auto line=data.dump(-1,' ',false,Json::error_handler_t::replace);
    if(s.bytes+line.size()+1>segmentBytes){
        s.stream.close();
        std::error_code error;
        std::filesystem::remove(s.session/"events-previous.jsonl",error);
        std::filesystem::rename(s.session/"events.jsonl",s.session/"events-previous.jsonl",error);
        s.stream.open(s.session/"events.jsonl",std::ios::binary|std::ios::trunc);
        s.bytes=0;
    }
    s.stream<<line<<'\n';
    s.bytes+=line.size()+1;
    if(s.history.size()==historySize)s.history.pop_front();
    s.history.push_back(data);
    if(s.options.debug&&!s.options.quiet){
        auto text=data.at("utc").get<std::string>()+" "+levels[unsigned(e.level)]+" ["+e.subsystem+"] "+e.operation;
        if(!e.mod.empty())text+=" ["+data.at("mod_id").get<std::string>()+"]";
        if(!e.message.empty())text+=" "+data.at("message").get<std::string>();
        if(!e.file.empty())text+=" ("+scrub(e.file)+":"+std::to_string(e.line)+")";
        if(!e.object.empty()&&e.line>0)text+=" | "+scrub(e.object);
        if(repeat)text+=" ("+std::to_string(repeat)+" repeats)";
        consoleLine(e.level,text);
    }
}
void consume(State& s,Event e){
    auto tag=e.subsystem+"\x1f"+e.operation+"\x1f"+e.mod+"\x1f"+e.code+"\x1f"+e.message
        +"\x1f"+e.file+":"+std::to_string(e.line)+"\x1f"+(e.line>0?e.object:std::string{});
    auto it=s.seen.find(tag);
    if(it!=s.seen.end()&&it->second.sample.elapsed/1000==e.elapsed/1000){
        ++it->second.repeat;
        return;
    }
    if(it!=s.seen.end()){
        if(it->second.repeat)writeEvent(s,it->second.sample,it->second.repeat);
        it->second={e,0};
    }else if(s.seen.size()<maxEvents)s.seen.emplace(std::move(tag),Seen{e,0});
    writeEvent(s,e);
}
void flushRepeats(State& s,bool final){
    const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-s.started).count();
    for(auto i=s.seen.begin();i!=s.seen.end();){
        if(final||i->second.sample.elapsed/1000<now/1000){
            if(i->second.repeat)writeEvent(s,i->second.sample,i->second.repeat);
            i=s.seen.erase(i);
        }else ++i;
    }
}
Json affected(const Json& manifest,std::string_view owner,std::string_view related){
    Json members=Json::array();
    for(const auto id:{owner,related}){
        if(id.empty()||(id==related&&related==owner&&!members.empty()))continue;
        auto item=manifest.value(std::string(id),Json::object());
        item["id"]=scrub(id);
        Json installed=Json::object();
        for(const char* key:{"required","optional"}){
            if(!item.contains(key))continue;
            for(const auto& dep:item[key])
                if(dep.is_string())installed[dep.get<std::string>()]=manifest.contains(dep.get<std::string>())
                    ?manifest[dep.get<std::string>()].value("version","not recorded"): "not available";
        }
        item["installed_dependency_versions"]=std::move(installed);
        members.push_back(std::move(item));
    }
    return members;
}
void emitReport(State& s,const Report& r,const Json& environment,const Json& manifests){
    if(s.reportsWritten>=maxReports&&r.game)return;
    ++s.reportsWritten;
    auto env=environment;env["session_elapsed_ms"]=r.event.elapsed;
    const auto id=s.id+"-"+std::to_string(r.event.id);
    auto cause=r.confirmed?scrub(r.cause):"Not established";
    Json timeline(s.history);
    sortTimeline(timeline);
    Json report{{"schema",1},{"session_id",s.id},{"report_id",id},{"utc",utc(r.event.timestamp)},
        {"environment",env},{"mods",affected(manifests,r.event.mod,r.dependency)},{"timeline",std::move(timeline)},
        {"location",{{"file",scrub(r.file)},{"line",r.line},{"function",scrub(r.function)},
            {"traceback",r.stack.empty()?"Unavailable":scrub(r.stack)},{"source_excerpt",r.source.empty()?"Unavailable":scrub(r.source)}}},
        {"classification",{{"code",r.event.code},{"title",r.title},{"severity",levels[unsigned(r.event.level)]},
            {"status",r.status},{"cause",cause},{"cause_detail",scrub(r.cause)},
            {"possible_cause",scrub(r.possible)},{"action",r.action},{"docs","diagnostics/"+r.event.code}}},
        {"result",{{"status",r.status},{"game_continues",r.game},{"mod_disabled",r.retired},{"restart_required",!r.game}}}};
    auto path=s.session/("report-"+std::to_string(r.event.id));
    writeReport(path,report);
    if(r.notify){path+=".txt";openReport(s.options,path);}
    if(s.options.debug&&!s.options.quiet)consoleLine(r.event.level,"Report "+id+" | "+r.status);
}
void writer(State& s){
    try{
        const auto session=s.session;
        s.stream.open(session/"events.jsonl",std::ios::binary|std::ios::trunc);
        Json metadata=Json::object(),runtime=Json::object();
        for(;;){
            std::deque<Event> events;
            std::deque<Report> reports;
            bool done=false,contextChanged=false;
            {
                std::unique_lock<std::mutex> lock(s.lock);
                s.wake.wait_for(lock,std::chrono::milliseconds(160),[&]{return s.stopping||!s.queue.empty()||!s.reports.empty()||s.contextDirty;});
                events.swap(s.queue);reports.swap(s.reports);done=s.stopping;
                if(s.contextDirty){runtime=s.runtime;metadata=s.metadata;contextChanged=true;s.contextDirty=false;}
            }
            if(contextChanged)writeJson(session/"context.json",{{"session_id",s.id},{"environment",runtime},{"started_ms",runtime.value("started_ms",nowMs())}});
            for(auto& e:events)consume(s,std::move(e));
            auto lost=s.lost.exchange(0);
            if(lost)writeEvent(s,event(Level::warn,"DIAG","queue_overflow",std::to_string(lost),{},{},"NC-CORE-005"));
            flushRepeats(s,done);
            for(const auto& r:reports){writeEvent(s,r.event);emitReport(s,r,runtime,metadata);}
            s.stream.flush();
            if(done)break;
        }
        std::ofstream(session/"complete")<<"orderly exit\n";
    }catch(...){s.minimum=99;}
}
void queueReport(Report r){
    auto& s=state();
    if(!s.available)return;
    std::lock_guard<std::mutex> lock(s.lock);
    if(s.reports.size()>=maxReports){
        ++s.lost;
        if(r.game)return;
        s.reports.pop_front();
    }
    s.reports.push_back(std::move(r));
    s.wake.notify_one();
}
}
void start(Options options) noexcept{
    try{
        auto& s=state();
        if(s.available)return;
        s.options=std::move(options);
        s.started=Clock::now();
        const auto now=nowMs();
        s.id="session-"+std::to_string(now)+"-"+std::to_string(processId());
        std::filesystem::create_directories(s.options.root);
        s.options.root=std::filesystem::canonical(s.options.root);
        s.session=s.options.root/s.id;
        std::filesystem::create_directory(s.session);
        s.runtime={{"backend",s.options.backend},{"process_role",s.options.role},{"started_ms",now},{"ready",false}};
        s.contextDirty=true;
        std::ofstream(s.options.root/("latest-"+s.options.role+".txt"))<<s.id<<'\n';
        removeOld(s.options.root,s.id);
        // Register the regex destructors first. The exit handler must join the
        // writer before any filter that it can still use is destroyed.
        (void)scrub({});
        std::atexit(stop);
        s.worker=std::thread([&s]{writer(s);});
        s.available=true;
        s.minimum=unsigned(s.options.trace?Level::trace:s.options.debug?Level::debug:Level::info);
        armWatcher(s.options,s.session);
        log(Level::info,"CORE","process_started",s.options.backend);
    }catch(...){}
}
void stop() noexcept{
    auto& s=state();
    if(!s.available.exchange(false))return;
    s.minimum=99;
    {
        std::lock_guard<std::mutex> lock(s.lock);
        s.stopping=true;
    }
    s.wake.notify_one();
    if(s.worker.joinable())s.worker.join();
}
bool enabled(Level level) noexcept{return state().minimum.load(std::memory_order_relaxed)<=unsigned(level);}
bool tracing() noexcept{return enabled(Level::trace);}
bool debugging() noexcept{return enabled(Level::debug);}
bool dumping() noexcept{return state().available&&state().options.dump;}
void log(Level level,std::string_view subsystem,std::string_view operation,std::string_view message,
         std::string_view mod,std::string_view object,std::string_view code,CodeLocation location) noexcept{
    if(!enabled(level))return;
    try{
        auto& s=state();
        std::unique_lock<std::mutex> lock(s.lock,std::try_to_lock);
        if(!lock||s.queue.size()>=maxEvents){++s.lost;return;}
        s.queue.push_back(event(level,subsystem,operation,message,mod,object,code,location));
        if(s.queue.size()==1)s.wake.notify_one();
    }catch(...){}
}
void environment(std::string_view key,std::string_view value) noexcept{
    auto& s=state();
    if(!s.available)return;
    try{
        auto data=scrub(value);
        std::lock_guard<std::mutex> lock(s.lock);
        s.runtime[bounded(key,64)]=std::move(data);s.contextDirty=true;
        s.wake.notify_one();
    }catch(...){}
}
void ready() noexcept{
    auto& s=state();
    if(!s.available)return;
    try{
        std::lock_guard<std::mutex> lock(s.lock);
        s.runtime["ready"]=true;s.contextDirty=true;
        s.wake.notify_one();
    }catch(...){}
    log(Level::info,"CORE","engine_ready");
}
void manifest(const ModManifest& mod,unsigned order) noexcept{
    auto& s=state();
    if(!s.available)return;
    try{
        Json data{{"name",scrub(mod.name)},{"author",scrub(mod.author)},{"version",scrub(mod.version)},
            {"path",scrub(mod.source)},{"api_version",mod.apiVersion},{"required",mod.dependencies},
            {"optional",mod.optionalDependencies},{"conflicts",mod.conflicts}};
        if(order)data["load_order"]=order;
        std::lock_guard<std::mutex> lock(s.lock);
        if(s.metadata.size()<512||s.metadata.contains(mod.id)){
            s.metadata[mod.id]=std::move(data);s.contextDirty=true;s.wake.notify_one();
        }
    }catch(...){}
}
void modFailure(const ModDiagnostic& d,bool retired,bool notify) noexcept{
    if(!state().available||d.stage=="test")return;
    try{
        const bool dependency=d.type=="dependency_error";
        const bool unsupported=d.message.find("unsupported_api_version")!=std::string::npos;
        const bool parse=d.type=="syntax_error";
        const bool resource=d.type=="resource_error";
        const bool invalidWorld=d.type=="world_bounds";
        const bool limited=d.type.find("_limit")!=std::string::npos;
        const bool allocation=d.type=="memory_limit"||d.type=="allocation_error";
        const bool runtime=retired&&!dependency&&d.stage!="entry"&&d.stage!="initialize"&&d.stage!="manual";
        const auto status=d.stage=="manual"?"MOD_DISABLED":runtime?"MOD_RUNTIME_FAILED":"MOD_LOAD_FAILED";
        const char* code=dependency?"NC-DEP-001":unsupported?"NC-DEP-003":allocation?"NC-MEM-001":
            resource?"NC-MOD-002":invalidWorld?"NC-PHY-003":parse?"NC-LUA-002":
            limited?"NC-LUA-003":runtime?"NC-LUA-001":"NC-MOD-001";
        const auto subsystem=dependency||unsupported?"DEP":allocation?"MEM":invalidWorld?"PHY":
            resource?"MOD":runtime||parse?"LUA":"MOD";
        auto e=event(Level::error,subsystem,d.stage,d.type+": "+d.message,d.modId,{},code,{d.file,d.function,d.sourceExcerpt,d.line});
        Report r{};
        r.event=std::move(e);r.status=status;r.title=dependency?"Required dependency unavailable":
            unsupported?"Unsupported mod API":resource?"Mod resource could not be loaded":
            invalidWorld?"Invalid world state for a mod-owned entity":runtime?"Mod execution stopped":"Mod did not load";
        r.cause=d.message;r.confirmed=true;r.action=dependency?"Install or enable a compatible required mod.":
            "Inspect the reported file and traceback, fix the mod, and start the session again.";
        r.file=d.file;r.function=d.function;r.stack=d.traceback;r.source=d.sourceExcerpt;r.line=d.line;
        if(dependency)r.dependency=d.cause;
        r.retired=retired;r.notify=notify&&d.stage!="manual";
        queueReport(std::move(r));
    }catch(...){}
}
void conflict(std::string_view first,std::string_view second) noexcept{
    if(!state().available)return;
    try{
        Report r{};
        r.event=event(Level::error,"DEP","resolve_mods","Declared conflict",first,second,"NC-DEP-002");
        r.status="DEPENDENCY_CONFLICT";r.title="Conflicting mods selected";r.confirmed=true;
        r.cause="The manifests declare that these mods cannot be enabled together.";
        r.dependency=bounded(second,64);r.action="Disable one of the listed mods.";
        queueReport(std::move(r));
    }catch(...){}
}
void rejected(std::string_view subsystem,std::string_view operation,std::string_view owner,
              std::string_view reason,std::string_view detail,CodeLocation location) noexcept{
    const char* code=subsystem=="PHY"?"NC-PHY-001":subsystem=="MAT"?"NC-MAT-001":"NC-LUA-004";
    log(Level::warn,subsystem,operation,reason,owner,detail,code,location);
}
void engineFailure(std::string_view reason,bool initialized,std::string_view code) noexcept{
    if(!state().available)return;
    try{
        Report r{};
        r.event=event(Level::fatal,code=="NC-GFX-001"?"GFX":code=="NC-MEM-002"?"MEM":"CORE","fatal_error","The engine stopped",{},{},
                      code.empty()?(initialized?"NC-CORE-003":"NC-CORE-001"):code);
        r.status=initialized?"ENGINE_CRASHED":"ENGINE_INITIALIZATION_FAILED";
        r.title=initialized?"Engine stopped after a fatal error":"Engine initialization failed";
        r.cause=bounded(reason);r.action="Check the preceding events and restart NoContent.";
        r.game=false;r.notify=true;
        queueReport(std::move(r));
    }catch(...){}
}
}

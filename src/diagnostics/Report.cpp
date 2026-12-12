#include "Report.h"
#include "Diagnostics.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <deque>
#include <fstream>
#include <regex>
#include <sstream>

namespace nc::diagnostics {
std::int64_t nowMs(){
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
std::string utc(std::int64_t ms){
    const std::time_t seconds=ms/1000;
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm,&seconds);
#else
    gmtime_r(&seconds,&tm);
#endif
    char date[40]{},suffix[8]{};
    std::strftime(date,sizeof(date),"%Y-%m-%dT%H:%M:%S",&tm);
    std::snprintf(suffix,sizeof(suffix),".%03dZ",int(ms%1000));
    return std::string(date)+suffix;
}
std::string scrub(std::string_view s){
    s=s.substr(0,4096);
    std::string result(s);
    for(auto& c:result)
        if((static_cast<unsigned char>(c)<32&&c!='\n'&&c!='\r'&&c!='\t')||c==127)c=' ';
    static const std::regex home(R"(([A-Za-z]:[/\\](?:Users|Documents and Settings)[/\\]|/(?:home|Users)/)[^/\\\r\n:]+)",std::regex::icase);
    static const std::regex credentials(R"((?:authorization|set-cookie|cookie|(?:api[-_ ]?)?(?:key|token)|secret|password|passwd|credential)[\"']?\s*[:=]\s*[^\r\n]*)",std::regex::icase);
    static const std::regex secrets(R"((?:Bearer\s+|sk-(?:proj-|svcacct-)?|gh[pousr]_|github_pat_|xox[baprs]-)[A-Za-z0-9_./+\-]{8,}|eyJ[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]+)",std::regex::icase);
    static const std::regex url(R"(\b(?:https?|ftp)://[^\s\"'<>]+)",std::regex::icase);
    result=std::regex_replace(result,home,"<user>");
    result=std::regex_replace(result,url,"<url>");
    result=std::regex_replace(result,credentials,"[redacted credential]");
    return std::regex_replace(result,secrets,"[redacted token]");
}
std::string excerpt(std::string_view source,int line){
    if(line<1||source.empty())return {};
    std::ostringstream out;
    int current=1;
    std::string code;
    auto emit=[&]{
        if(current>=line-2)
            out<<(current==line?"> ":"  ")<<current<<" | "<<scrub(code)<<'\n';
        code.clear();
        ++current;
    };
    auto append=[&](std::string_view text){
        if(current>=line-2&&code.size()<220)
            code.append(text.substr(0,220-code.size()));
    };
    for(std::size_t i=0;i<source.size()&&current<=line+2;){
        if(source[i]=='\n'){emit();++i;continue;}
        const bool comment=source.substr(i,2)=="--";
        const auto begin=i+(comment?2:0);
        auto open=begin+1;
        if(begin<source.size()&&source[begin]=='['){
            while(open<source.size()&&source[open]=='=')++open;
            if(open<source.size()&&source[open]=='['){
                append(comment?"--[[...]]":"[[...]]");
                const std::string close="]"+std::string(open-begin-1,'=')+"]";
                const auto end=source.find(close,open+1);
                const auto next=end==std::string_view::npos?source.size():end+close.size();
                while(i<next&&current<=line+2)if(source[i++]=='\n')emit();
                continue;
            }
        }
        if(comment){
            append("-- ...");
            const auto end=source.find('\n',begin);
            i=end==std::string_view::npos?source.size():end;
            continue;
        }
        if(source[i]=='"'||source[i]=='\''){
            const char quote=source[i++];
            append(quote=='"'?"\"...\"":"'...'");
            while(i<source.size()&&current<=line+2){
                const char ch=source[i++];
                if(ch==quote)break;
                if(ch=='\\'&&i<source.size()){if(source[i++]=='\n')emit();}
                else if(ch=='\n')emit();
            }
            continue;
        }
        if(source[i]!='\r')append(source.substr(i,1));
        ++i;
    }
    if(!code.empty()&&current<=line+2)emit();
    return out.str();
}
Json loadJson(const std::filesystem::path& path){
    std::error_code error;
    if(std::filesystem::file_size(path,error)>2*1024*1024||error)return Json::object();
    std::ifstream in(path,std::ios::binary);
    auto json=Json::parse(in,nullptr,false);
    return json.is_object()?std::move(json):Json::object();
}
Json loadTimeline(const std::filesystem::path& session,unsigned limit){
    std::deque<Json> tail;
    for(const char* file:{"events-previous.jsonl","events.jsonl"}){
        std::ifstream in(session/file);
        std::string line;
        while(std::getline(in,line)){
            auto event=Json::parse(line,nullptr,false);
            if(!event.is_object())continue;
            tail.push_back(std::move(event));
            if(tail.size()>limit)tail.pop_front();
        }
    }
    Json result(tail);
    sortTimeline(result);
    return result;
}
void sortTimeline(Json& timeline){
    std::stable_sort(timeline.begin(),timeline.end(),[](const Json& a,const Json& b){
        return a.value("elapsed_ms",0LL)<b.value("elapsed_ms",0LL);
    });
}
void writeJson(const std::filesystem::path& path,const Json& data){
    auto temp=path;temp+=".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    out<<data.dump(2,' ',false,Json::error_handler_t::replace)<<'\n';
    out.close();
    if(!out)return;
    std::error_code error;
    std::filesystem::rename(temp,path,error);
    if(error){
        std::filesystem::remove(path,error);
        std::filesystem::rename(temp,path,error);
    }
}
void writeReport(const std::filesystem::path& stem,const Json& report){
    auto json=stem;json+=".json";
    auto txt=stem;txt+=".txt";
    writeJson(json,report);
    std::ofstream out(txt,std::ios::binary|std::ios::trunc);
    if(!out)return;
    const auto format=[](const Json& value){return value.dump(2,' ',false,Json::error_handler_t::replace);};
    const auto print=[&](const Json& object){
        for(const auto& item:object.items()){
            if(item.value().is_string()&&(item.value()==""||item.value()=="Unavailable"))continue;
            if(item.key()=="line"&&item.value()==0)continue;
            out<<item.key()<<"  "<<(item.value().is_string()?item.value().get<std::string>():format(item.value()))<<'\n';
        }
    };
    out<<"NoContent Diagnostics  |  "<<report.value("report_id",std::string{})<<"\n";
    out<<"Session "<<report.value("session_id",std::string{})<<"  "<<report.value("utc",std::string{})<<"\n";
    out<<"\nWhat happened\n";print(report.at("classification"));
    out<<"\nWhere in code\n";print(report.at("location"));
    out<<"\nAffected mods and dependencies\n";print(report.at("mods"));
    out<<"\nFinal state\n";print(report.at("result"));
    out<<"\nRecent events\n";
    for(const auto& e:report.at("timeline")){
        out<<e.value("utc","")<<" +"<<e.value("elapsed_ms",0LL)<<"  "
           <<e.value("level","")<<' '<<e.value("subsystem","")<<' '<<e.value("mod_id","")
           <<"  "<<e.value("operation","")<<"  "<<e.value("message","");
        if(e.contains("object"))out<<"  ["<<e.at("object").get<std::string>()<<']';
        if(e.contains("repeat"))out<<"  x"<<e.at("repeat");
        if(e.contains("file"))out<<"  "<<e.value("file","")<<':'<<e.value("line",0);
        out<<'\n';
    }
    out<<"\nRuntime environment\n";print(report.at("environment"));
}
Json publicReport(const Json& report){
    Json result=report;
    result["public_export"]=true;
    auto& env=result.at("environment");
    for(const char* key:{"cpu","gpu","driver","video_memory_bytes","ram_bytes","profile","os_build"})env.erase(key);
    for(auto i=env.begin();i!=env.end();){
        if(i.key().rfind("gpu_inventory_",0)==0)i=env.erase(i);else ++i;
    }
    for(auto& mod:result.at("mods")){
        for(const char* key:{"path","author","name"})mod.erase(key);
    }
    auto& at=result.at("location");
    at.erase("source_excerpt");at.erase("native_address");
    at.erase("dump");at.erase("detail");
    const auto basename=[](std::string name){
        const auto sep=name.find_last_of("/\\");
        if(sep!=std::string::npos)name.erase(0,sep+1);
        return scrub(name);
    };
    if(const auto trace=at.find("traceback");trace!=at.end()&&trace->is_string()){
        static const std::regex frame(R"(([^\r\n:]+\.lua):([0-9]+):(?:[ \t]+in function '([A-Za-z0-9_.]{1,64})')?)");
        const auto stack=trace->get<std::string>();
        auto safe=Json::array();
        for(std::sregex_iterator i(stack.begin(),stack.end(),frame),end;i!=end&&safe.size()<24;++i)
            safe.push_back({{"file",basename((*i)[1].str())},{"line",(*i)[2].str()},{"function",(*i)[3].str()}});
        at.erase("traceback");
        at["lua_frames"]=std::move(safe);
    }
    if(const auto trace=at.find("native_stack");trace!=at.end()&&trace->is_array()){
        for(auto& frame:*trace){
            frame.erase("address");
            if(frame.contains("file"))frame["file"]=basename(frame.value("file",""));
        }
    }
    if(at.contains("file")&&at["file"].is_string()){
        at["file"]=basename(at["file"].get<std::string>());
    }
    auto& classification=result.at("classification");
    classification.erase("cause_detail");classification.erase("possible_cause");
    classification.erase("cause");
    auto& timeline=result.at("timeline");
    while(timeline.size()>24)timeline.erase(timeline.begin());
    for(auto& event:timeline){event.erase("message");event.erase("object");event.erase("thread");event.erase("file");event.erase("function");event.erase("source_excerpt");}
    return result;
}
}

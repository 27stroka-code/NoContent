#pragma once
#include "json.hpp"
#include <array>
#include <string>
#include <stdexcept>
#include <algorithm>

namespace nc::minecraft {
// Host policy supplied by the installed adapter profile, never by an IPC peer.
// Missing policy keeps the original NeoForge admission range for old installers.
struct RuntimeProfile {
    std::string minecraft="1.21.1",loader="neoforge",minimum="21.1.238",maximum="21.2",exact;
    std::string clientJar="nocontent-bridge-client-0.1.0.jar";
    using Version=std::array<unsigned,4>;
    static Version version(const std::string& s){
        if(s.empty()||s.size()>32)throw std::invalid_argument("runtime_version");
        Version v{};unsigned part=0,digits=0;
        for(char c:s){
            if(c=='.'){if(!digits||++part>=v.size())throw std::invalid_argument("runtime_version");digits=0;continue;}
            if(c<'0'||c>'9'||++digits>6)throw std::invalid_argument("runtime_version");
            v[part]=v[part]*10+unsigned(c-'0');
        }
        if(!digits)throw std::invalid_argument("runtime_version");return v;
    }
    static RuntimeProfile parse(const nlohmann::json& j){
        if(!j.is_object()||j.value("schema",0)!=1)throw std::invalid_argument("runtime_profile_schema");
        RuntimeProfile p;p.minecraft=j.at("minecraft").get<std::string>();version(p.minecraft);
        p.loader=j.at("loader").get<std::string>();
        if(p.loader.empty()||p.loader.size()>32||!std::all_of(p.loader.begin(),p.loader.end(),[](char c){return c>='a'&&c<='z'||c=='_'||c>='0'&&c<='9';}))throw std::invalid_argument("runtime_loader");
        p.clientJar=j.at("clientJar").get<std::string>();
        if(p.clientJar.size()<5||p.clientJar.size()>128||p.clientJar.substr(p.clientJar.size()-4)!=".jar"||p.clientJar==".jar"||p.clientJar.find("..")!=std::string::npos||!std::all_of(p.clientJar.begin(),p.clientJar.end(),[](char c){return c>='A'&&c<='Z'||c>='a'&&c<='z'||c>='0'&&c<='9'||c=='_'||c=='-'||c=='.';}))throw std::invalid_argument("runtime_adapter_jar");
        p.exact=j.value("loaderVersion",std::string{});
        if(!p.exact.empty()){version(p.exact);if(j.contains("loaderMin")||j.contains("loaderMaxExclusive"))throw std::invalid_argument("runtime_version_policy");p.minimum.clear();p.maximum.clear();}
        else {p.minimum=j.at("loaderMin").get<std::string>();p.maximum=j.at("loaderMaxExclusive").get<std::string>();if(version(p.minimum)>=version(p.maximum))throw std::invalid_argument("runtime_version_range");}
        return p;
    }
    bool accepts(const nlohmann::json& hello)const{
        try{
            if(hello.value("minecraft",std::string{})!=minecraft)return false;
            auto id=hello.value("loader",std::string{}),value=hello.value("loaderVersion",std::string{});
            if(id.empty()&&loader=="neoforge"){id="neoforge";value=hello.value("neoforge",std::string{});}
            if(id!=loader)return false;
            const auto parsed=version(value);
            return exact.empty()?parsed>=version(minimum)&&parsed<version(maximum):value==exact;
        }catch(...){return false;}
    }
    nlohmann::json describe()const{
        nlohmann::json j={{"schema",1},{"minecraft",minecraft},{"loader",loader},{"clientJar",clientJar}};
        if(exact.empty()){j["loaderMin"]=minimum;j["loaderMaxExclusive"]=maximum;}
        else j["loaderVersion"]=exact;
        return j;
    }
};
}

#pragma once
#include <map>
#include <string>
#include <variant>
#include <vector>
namespace nc {
using OptionValue=std::variant<bool,double,std::string>;
using ModOptions=std::map<std::string,OptionValue>;
using SessionModOptions=std::map<std::string,ModOptions>;
struct ModOption {
    std::string id,label,type;
    OptionValue defaultValue=false;
    double minimum=0,maximum=1;
    std::vector<std::string> choices;
    bool mapPublic=false;
};
struct MapOptionOverride {
    std::string preset, setting;
    OptionValue value;
};
struct MapOptionResolution {
    ModOptions values;
    std::map<std::string,std::string> sources;
    std::vector<std::pair<std::string,std::string>> rejected;
};
}

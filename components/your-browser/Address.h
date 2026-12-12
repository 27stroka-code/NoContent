#pragma once
#include <string>
#include <string_view>

namespace nc::browser {
inline std::string addressDestination(std::string_view input) {
    constexpr std::string_view whitespace=" \t\r\n";
    const auto first=input.find_first_not_of(whitespace);
    if(first==input.npos)return {};
    input=input.substr(first,input.find_last_not_of(whitespace)-first+1);

    const auto end=input.find_first_of("/?#");
    const auto authority=input.substr(0,end);
    const bool singleToken=input.find_first_of(whitespace)==input.npos;
    const auto colon=authority.find(':');
    if(colon!=input.npos&&input.substr(colon+1,2)=="//"&&
       authority.substr(0,colon).find_first_of(whitespace)==input.npos)return std::string(input);
    if(singleToken&&colon!=input.npos){
        const auto port=authority.substr(colon+1);
        const bool bareHostPort=!port.empty()&&port.find_first_not_of("0123456789")==port.npos&&
            authority.substr(0,colon).find('.')!=authority.npos;
        if(!bareHostPort)return std::string(input);
    }
    if(singleToken&&(authority.find('.')!=authority.npos||authority=="localhost"))
        return "https://"+std::string(input);

    constexpr char hex[]="0123456789ABCDEF";
    std::string url="https://www.google.com/search?q=";
    for(unsigned char ch:input){
        if((ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||
           ch=='-'||ch=='_'||ch=='.'||ch=='~'){
            url+=char(ch);
        }else{
            url+='%';
            url+=hex[ch>>4];
            url+=hex[ch&15];
        }
    }
    return url;
}
}

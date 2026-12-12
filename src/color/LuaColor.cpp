#include "LuaColor.h"
#include "lua.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <stdexcept>
#include <string_view>
namespace nc::color {
namespace {
void field(lua_State*L,int t,const char*k){t=lua_absindex(L,t);lua_pushstring(L,k);lua_rawget(L,t);}
double number(lua_State*L,int i){if(lua_type(L,i)!=LUA_TNUMBER||!std::isfinite(lua_tonumber(L,i)))throw std::invalid_argument("color_requires_finite_number");return lua_tonumber(L,i);}
std::string string(lua_State*L,int i){size_t n=0;auto*s=lua_type(L,i)==LUA_TSTRING?lua_tolstring(L,i,&n):nullptr;if(!s||n>32||std::memchr(s,0,n))throw std::invalid_argument("invalid_color_string");return {s,n};}
enum { Hex,RGB,RGBA,SRGB,Linear,HSV,HSL,Lab,LCH,Temperature,ToSRGB,ToLinear,ToHSV,ToHSL,ToLab,ToLCH,Mix,Lerp,Clamp,Premultiply,Unpremultiply };
int call(lua_State*L){
    const int op=int(lua_tointeger(L,lua_upvalueindex(1))),n=lua_gettop(L);Color out;char error[128]={};
    try{
        auto color=[&](int i){Color c;if(!read(L,i,c))throw std::invalid_argument("invalid_tagged_color");return c;};
        auto arity=[&](int a,int b){if(n<a||n>b)throw std::invalid_argument("invalid_color_arguments");};
        if(op==Hex){arity(1,1);out=hex(string(L,1));}
        else if(op==Temperature){arity(1,1);out=temperature({number(L,1)});}
        else if(op>=ToSRGB&&op<=ToLCH){arity(1,1);const Space targets[]={Space::srgb,Space::linear,Space::hsv,Space::hsl,Space::oklab,Space::oklch};out=convert(color(1),targets[op-ToSRGB]);}
        else if(op==Mix||op==Lerp){arity(3,op==Mix?6:3);Space s=op==Lerp?Space::linear:n>=4?space(string(L,4)):Space::linear;HuePath h=n>=5?huePath(string(L,5)):HuePath::shortest;bool p=false;if(n==6){auto mode=string(L,6);if(mode!="straight"&&mode!="premultiplied")throw std::invalid_argument("invalid_alpha_interpolation");p=mode=="premultiplied";}out=mix(color(1),color(2),number(L,3),s,h,p);}
        else if(op==Clamp||op==Premultiply||op==Unpremultiply){arity(1,1);out=op==Clamp?clamp(color(1)):op==Premultiply?premultiply(color(1)):unpremultiply(color(1));}
        else{
            arity(op==RGBA?4:3,4);double a=n==4?number(L,4):1;
            double x=number(L,1),y=number(L,2),z=number(L,3);
            if(op==RGB||op==RGBA){if(std::min({x,y,z})<0||std::max({x,y,z})>255||(op==RGBA&&(a<0||a>255)))throw std::invalid_argument("rgb_bytes_range_0_255");x/=255;y/=255;z/=255;if(op==RGBA)a/=255;else if(n!=3)throw std::invalid_argument("rgb_requires_three_arguments");}
            Space s=op==RGB||op==RGBA||op==SRGB?Space::srgb:op==Linear?Space::linear:op==HSV?Space::hsv:op==HSL?Space::hsl:op==Lab?Space::oklab:Space::oklch;
            if(s==Space::hsv||s==Space::hsl)x=std::fmod(std::fmod(x,360)+360,360);if(s==Space::oklch)z=std::fmod(std::fmod(z,360)+360,360);
            out={s,x,y,z,a};
        }
        validate(out);
    }catch(const std::exception&e){std::snprintf(error,sizeof(error),"%s",e.what());}catch(...){std::snprintf(error,sizeof(error),"color_internal_error");}
    if(error[0]){lua_pushnil(L);lua_pushstring(L,error);return 2;}push(L,out);return 1;
}
const char helpers[]=R"lua(
local C=...
function C.channels(color,space)
 if space~=nil and type(space)~='string'then return nil,'invalid_color_space'end
 local convert=C['to_'..(space or 'linear')]
 if not convert then return nil,'invalid_color_space'end
 local value,err=convert(color);if not value then return nil,err end
 return value.x,value.y,value.z,value.alpha
end
local function finite(x)return type(x)=='number' and x==x and math.abs(x)<math.huge end
local function validKeys(t,names)
 if type(t)~='table'then return false end
 for k in pairs(t)do if not names[k]then return false end end;return true
end
function C.gradient(spec)
 if not validKeys(spec,{space=true,stops=true,hue=true,alpha=true})then return nil,'invalid_gradient_spec' end
 local stops=rawget(spec,'stops');local space=rawget(spec,'space')or'oklab';local hue=rawget(spec,'hue')or'shortest';local alpha=rawget(spec,'alpha')or'straight'
 if type(stops)~='table'or #stops<1 or #stops>1024 then return nil,'gradient_stop_limit_1_1024'end
 local copy={}
 for k in pairs(stops)do if type(k)~='number'or k%1~=0 or k<1 or k>#stops then return nil,'invalid_stop_array'end end
 for i=1,#stops do
  local stop=rawget(stops,i)
  if type(stop)~='table'or not finite(rawget(stop,1))or stop[1]<0 or stop[1]>1 or rawlen(stop)~=2 then return nil,'invalid_gradient_stop'end
  local color=rawget(stop,2);if type(color)=='string'then local err;color,err=C.hex(color);if not color then return nil,err end end
  local value,err=C.mix(color,color,0,space,hue,alpha);if not value then return nil,err end
  copy[i]={stop[1],value,i}
 end
 table.sort(copy,function(a,b)return a[1]==b[1]and a[3]<b[3]or a[1]<b[1]end)
 return {sample=function(_,t)
  if not finite(t)then return nil,'nonfinite_sample'end
  local lo,hi=1,#copy+1
  while lo<hi do local mid=(lo+hi)//2;if mid<=#copy and copy[mid][1]<=t then lo=mid+1 else hi=mid end end
  if lo==1 then return C.mix(copy[1][2],copy[1][2],0,space,hue,alpha)end
  if lo>#copy then return C.mix(copy[#copy][2],copy[#copy][2],0,space,hue,alpha)end
  local a,b=copy[lo-1],copy[lo];return C.mix(a[2],b[2],(t-a[1])/(b[1]-a[1]),space,hue,alpha)
 end}
end
function C.animation(spec)
 if not validKeys(spec,{colors=true,duration=true,loop=true,ping_pong=true,interpolation=true,hue=true,alpha=true})then return nil,'invalid_animation_spec'end
 local colors=rawget(spec,'colors');local duration=rawget(spec,'duration')
 if type(colors)~='table'or #colors<1 or #colors>1024 or not finite(duration)or duration<=0 or duration>1e9 then return nil,'invalid_animation_spec'end
 local loop=rawget(spec,'loop');local ping=rawget(spec,'ping_pong')
 if (loop~=nil and type(loop)~='boolean')or(ping~=nil and type(ping)~='boolean')then return nil,'invalid_animation_flags'end
 local stops={};for i=1,#colors do stops[i]={(i-1)/math.max(1,#colors-1),rawget(colors,i)}end
 local g,err=C.gradient{space=rawget(spec,'interpolation')or'oklab',hue=rawget(spec,'hue'),alpha=rawget(spec,'alpha'),stops=stops}
 if not g then return nil,err end
 return {sample=function(_,elapsed)
  if not finite(elapsed)or elapsed<0 then return nil,'invalid_elapsed_time'end
  local f=elapsed/duration;if not finite(f)then return nil,'invalid_elapsed_time'end
  if loop then f=f%(ping and 2 or 1)else f=math.min(f,ping and 2 or 1)end
  if ping and f>1 then f=2-f end;return g:sample(f)
 end}
end
return C
)lua";
int load(lua_State*L){
    if(lua_type(L,2)!=LUA_TSTRING||lua_rawlen(L,2)!=5||std::strcmp(lua_tostring(L,2),"color")) {lua_pushnil(L);return 1;}
    lua_createtable(L,0,24);
    const char*names[]={"hex","rgb","rgba","srgb","linear","hsv","hsl","oklab","oklch","temperature","to_srgb","to_linear","to_hsv","to_hsl","to_oklab","to_oklch","mix","lerp","clamp","premultiply","unpremultiply"};
    for(int op=Hex;op<=Unpremultiply;++op){lua_pushinteger(L,op);lua_pushcclosure(L,call,1);lua_setfield(L,-2,names[op]);}
    lua_pushinteger(L,0);lua_setfield(L,-2,"experimental_version");
    if(luaL_loadbufferx(L,helpers,sizeof(helpers)-1,"ColorAPI/v0","t")!=LUA_OK)return lua_error(L);
    lua_pushvalue(L,-2);lua_call(L,1,1);lua_remove(L,-2);
    lua_pushliteral(L,"color");lua_pushvalue(L,-2);lua_rawset(L,1);return 1;
}
}
bool tagged(lua_State*L,int index){if(lua_type(L,index)!=LUA_TTABLE)return false;field(L,index,"space");bool out=!lua_isnil(L,-1);lua_pop(L,1);return out;}
bool read(lua_State*L,int index,Color&c){
    if(lua_type(L,index)!=LUA_TTABLE)return false;index=lua_absindex(L,index);bool ok=true;
    lua_pushnil(L);while(lua_next(L,index)){size_t n=0;const char*k=lua_type(L,-2)==LUA_TSTRING?lua_tolstring(L,-2,&n):nullptr;bool known=false;if(k)for(auto name:{"space","x","y","z","alpha","premultiplied"})known|=std::string_view(k,n)==name;ok=ok&&known;lua_pop(L,1);}
    field(L,index,"space");try{c.space=space(string(L,-1));}catch(...){ok=false;}lua_pop(L,1);
    for(auto p:{std::pair<const char*,double*>{"x",&c.x},{"y",&c.y},{"z",&c.z},{"alpha",&c.alpha}}){field(L,index,p.first);if(lua_type(L,-1)!=LUA_TNUMBER)ok=false;else *p.second=lua_tonumber(L,-1);lua_pop(L,1);}
    field(L,index,"premultiplied");if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1))ok=false;c.premultiplied=lua_toboolean(L,-1)!=0;lua_pop(L,1);
    try{validate(c);}catch(...){ok=false;}return ok;
}
void push(lua_State*L,Color c){
    lua_createtable(L,0,6);lua_pushstring(L,name(c.space));lua_setfield(L,-2,"space");
    for(auto p:{std::pair<const char*,double>{"x",c.x},{"y",c.y},{"z",c.z},{"alpha",c.alpha}}){lua_pushnumber(L,p.second);lua_setfield(L,-2,p.first);}
    lua_pushboolean(L,c.premultiplied);lua_setfield(L,-2,"premultiplied");
}
void installLazy(lua_State*L){lua_createtable(L,0,1);lua_pushcfunction(L,load);lua_setfield(L,-2,"__index");lua_setmetatable(L,-2);}
}

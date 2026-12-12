#pragma once
#include "MaterialRegistry.h"
struct lua_State;
namespace nc::materials {
// Caller owns all storage across Lua allocations (Lua may longjmp on OOM).
const char* readDefinition(lua_State*,int,Definition&,std::string* detail=nullptr);
const char* readOverrides(lua_State*,int,Overrides&,bool patch=false);
const char* readResources(Definition&,const std::shared_ptr<const ModFileSystem>&,const std::string& surface);
void pushDefinition(lua_State*,const Definition&);
}

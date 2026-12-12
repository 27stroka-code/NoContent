#pragma once
#include "client/ClientBridge.h"
#include <iostream>
#include <stdexcept>
namespace nc {
// Used only by explicit native QA runs, on isolated test sessions.
inline void verifyLightingToolsNative(ClientBridge&client){
    auto&ws=client.workspace();
    auto check=[](bool b,const char*m){if(!b)throw std::runtime_error(m);};
    auto point=[&](double x,double y){ws.move(x,y);ws.button(0,true);ws.button(0,false);client.pumpEvents();};
    check(ws.active(),"lighting_tool_workspace_inactive");point(20,24);
    for(std::size_t i=0;i<ws.tools().size();++i)if(ws.tools()[i].owner=="lighting_tools"){const auto r=ws.iconRect(i);point(r.x+12,r.y+12);break;}
    auto click=[&](const char*id){const auto*w=ws.window("lighting_tools","lights");const auto*c=ws.widget("lighting_tools","lights",id);check(w&&w->open&&c,"lighting_tool_native_widget_missing");point(w->rect.x+c->rect.x+12,w->rect.y+32+c->rect.y+12);};
    click("create");click("field_intensity");check(ws.inputFocused(),"lighting_tool_numeric_input_focus_missing");
    for(int i=0;i<3;++i)ws.key(259,true);for(char c:std::string("187"))ws.text(c);client.pumpEvents();click("apply");
    check(client.isEnabled("lighting_tools"),"lighting_tool_disabled_in_native_ui");
    const auto*field=ws.widget("lighting_tools","lights","field_intensity");check(field&&field->text=="187","lighting_tool_native_edit_failed");
    std::cout<<"[LIGHTING_TOOLS_SMOKE] actual_mod_dock_window_input_lamp_edit=PASS\n";
}
}

#pragma once
#include "client/ClientBridge.h"
#include <fstream>
#include <cstdlib>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace nc {
// Exercises the installed Lua mod through public input, not a duplicate test UI.
inline void verifyTerminalScenario(ClientBridge& client,const std::filesystem::path& session,const std::function<void(double,double)>& nativeClick={}){
    auto require=[](bool ok,const char* message){if(!ok)throw std::runtime_error(std::string("terminal_ui: ")+message);};
    auto& ws=client.workspace();ws.viewport(1280,720);ws.setActive(true);
    auto pump=[&]{client.pumpEvents();client.update(0);require(client.isEnabled("terminal"),"mod disabled");};
    auto pointClick=[&](double x,double y){if(nativeClick)nativeClick(x,y);else{ws.move(x,y);ws.button(0,true);ws.button(0,false);}};
    auto click=[&](const char* window,const char* id){
        auto w=ws.window("terminal",window);auto c=ws.widget("terminal",window,id);require(w&&c&&w->open,"missing open widget");
        const auto x=w->rect.x+c->rect.x+12,y=w->rect.y+32+c->rect.y+12;pointClick(x,y);pump();
    };
    auto type=[&](const std::string& text){for(unsigned char c:text){ws.text(c);pump();}};
    // Real dock icon opens the registered mod window.
    pointClick(20,24);
    for(std::size_t i=0;i<ws.tools().size();++i)if(ws.tools()[i].owner=="terminal"){auto r=ws.iconRect(i);pointClick(r.x+15,r.y+15);break;}pump();
    require(ws.window("terminal","files")->open,"dock did not open Terminal");
    click("files","mkdir");click("dialog","name");type("scripts");click("dialog","choice1");
    require(std::filesystem::is_directory(session/"terminal/scripts"),"directory absent on disk");
    click("files","entry1");click("files","open");
    require(ws.widget("terminal","files","path")->text=="session~/terminal/scripts","folder navigation");
    click("files","newfile");click("dialog","choice1");
    const auto source=session/"terminal/scripts/scenario.cpp";
    require(std::filesystem::is_regular_file(source),"source absent on disk");
    click("files","source");require(ws.inputFocused(),"editor focus");type("int main() {");ws.key(257,true);pump();type("return 7;");ws.key(257,true);pump();type("}");
    require(ws.widget("terminal","files","file_title")->text.find('*')!=std::string::npos,"unsaved indicator");
#ifdef _WIN32
    if(std::getenv("NC_TERMINAL_CLIPBOARD_CHECK")){
        const std::string expected=u8"Тест\nLine Ω";
        const auto original=ws.widget("terminal","files","source")->text;
        ws.key(65,true,2);ws.key(86,true,2);pump();
        require(ws.widget("terminal","files","source")->text==expected,"paste external Unicode with selection");
        ws.key(65,true,2);ws.key(67,true,2);pump();
        require(ws.widget("terminal","files","source")->text==expected,"copy edited source");
        ws.key(88,true,2);pump();
        require(ws.widget("terminal","files","source")->text.empty(),"cut Unicode selection");
        ws.key(86,true,2);pump();
        require(ws.widget("terminal","files","source")->text==expected,"paste after cut");
        for(int i=0;i<3;++i){ws.key(90,true,2);pump();}
        require(ws.widget("terminal","files","source")->text==original,"clipboard undo");
        std::cout<<"[TERMINAL] external_unicode_multiline_clipboard_copy_cut_paste=PASS\n";
    }
#endif

    ws.key(83,true,2);pump();
    {std::ifstream f(source);std::string text((std::istreambuf_iterator<char>(f)),{});require(text.find("\n    return 7;")!=std::string::npos,"multiline indentation/save");}
    {std::ofstream f(source,std::ios::binary|std::ios::trunc);f<<"// external edit\nint external = 42;\n";}
    click("files","refresh");require(ws.widget("terminal","files","source")->text.find("external = 42")!=std::string::npos,"external refresh did not update editor");
    {std::ofstream f(session/"terminal/scripts/added.hpp",std::ios::binary);f<<"#pragma once\n";}
    click("files","refresh");require(ws.widget("terminal","files","item_count")->text.find("2 items")!=std::string::npos,"external file not listed");
    // Conflict must preserve both the buffer and external disk version.
    click("files","source");ws.key(269,true,2);type("// unsaved");
    {std::ofstream f(source,std::ios::binary|std::ios::trunc);f<<"// newer external\n";}
    click("files","save");require(ws.widget("terminal","files","status")->text.find("changed outside")!=std::string::npos,"conflict not reported");
    {std::ifstream f(source);std::string text((std::istreambuf_iterator<char>(f)),{});require(text=="// newer external\n","external data overwritten");}
    click("files","reload");click("dialog","choice2");require(ws.widget("terminal","files","source")->text=="// newer external\n","explicit discard/reload");
    // Select actual first row (added.hpp), rename it, then cancel/confirm delete.
    click("files","entry1");click("files","rename");click("dialog","name");for(int i=0;i<9;++i){ws.key(259,true);pump();}type("renamed.hpp");click("dialog","choice1");
    require(std::filesystem::exists(session/"terminal/scripts/renamed.hpp"),"rename not on disk");
    click("files","entry1");click("files","delete");require(std::filesystem::exists(session/"terminal/scripts/renamed.hpp"),"delete lacks confirmation");click("dialog","cancel");require(std::filesystem::exists(session/"terminal/scripts/renamed.hpp"),"cancel deleted file");
    click("files","delete");click("dialog","choice1");require(!std::filesystem::exists(session/"terminal/scripts/renamed.hpp"),"delete confirmation failed");
    click("files","back");require(ws.widget("terminal","files","path")->text=="session~/terminal","history back");click("files","forward");require(ws.widget("terminal","files","path")->text=="session~/terminal/scripts","history forward");
    ws.openWindow("terminal","files",false);ws.openWindow("terminal","files",true);pump();require(std::filesystem::exists(source),"close/open lost files");
    auto w=ws.window("terminal","files");const auto before=w->rect.w;ws.move(w->rect.x+w->rect.w-4,w->rect.y+w->rect.h-4);ws.button(0,true);ws.move(ws.mouseX()-100,ws.mouseY()-60);ws.button(0,false);pump();require(ws.window("terminal","files")->rect.w<before,"resize did not reflow");
    click("files","entry1");click("files","source");ws.key(269,true,2);type("\n// C++ editor acceptance test.");ws.key(257,true);pump();type("struct Scenario {");ws.key(257,true);pump();type("static constexpr int value = 42;");ws.key(257,true);pump();type("};");ws.key(83,true,2);pump();
    click("files","mkdir");click("dialog","name");type("effects");click("dialog","choice1");click("files","entry1");click("files","rename");click("dialog","name");for(int i=0;i<7;++i){ws.key(259,true);pump();}type("assets");click("dialog","choice1");require(std::filesystem::is_directory(session/"terminal/scripts/assets"),"directory rename");
    {std::ofstream f(session/"terminal/scripts/assets/nested.hpp");f<<"// nested";}
    click("files","entry1");click("files","delete");require(std::filesystem::exists(session/"terminal/scripts/assets/nested.hpp"),"directory removed before confirmation");click("dialog","choice1");require(!std::filesystem::exists(session/"terminal/scripts/assets"),"recursive directory delete");
    for(int i=0;i<30;++i){std::ofstream f(session/("terminal/scripts/test_"+std::to_string(i)+".hpp"));f<<"// external list test";}
    click("files","refresh");const auto first=ws.widget("terminal","files","entry1")->text;
    auto listWindow=ws.window("terminal","files");auto row=ws.widget("terminal","files","entry1");ws.move(listWindow->rect.x+row->rect.x+12,listWindow->rect.y+32+row->rect.y+12);ws.scroll(0,-5);pump();require(ws.widget("terminal","files","entry1")->text!=first,"file list scroll");
    for(int i=0;i<30;++i)std::filesystem::remove(session/("terminal/scripts/test_"+std::to_string(i)+".hpp"));click("files","refresh");
    click("files","source");ws.key(269,true,2);type(" ");const auto unsaved=ws.widget("terminal","files","source")->text;ws.openWindow("terminal","files",false);ws.openWindow("terminal","files",true);pump();require(ws.widget("terminal","files","source")->text==unsaved&&ws.widget("terminal","files","file_title")->text.find('*')!=std::string::npos,"close/open discarded unsaved buffer");click("files","save");
    const auto editorBefore=*ws.widget("terminal","files","source");
    const auto authored=ws.widget("terminal","files","minimap");
    require(authored&&authored->target=="source"&&authored->background==0x0e1119,"SVG minimap style");
    require(ws.widget("terminal","files","output")->background==0x131823,"SVG output style");
    for(int vertical=-1;vertical<=1;++vertical)for(int horizontal=-1;horizontal<=1;++horizontal){
        if(!horizontal&&!vertical)continue;
        const auto original=ws.window("terminal","files")->rect;
        const auto x=original.x+(horizontal<0?2:horizontal>0?original.w-2:original.w*.5);
        const auto y=original.y+(vertical<0?2:vertical>0?original.h-2:original.h*.5);
        ws.move(x,y);ws.button(0,true);ws.move(x+horizontal*6,y+vertical*6);ws.button(0,false);pump();
        const auto actual=ws.window("terminal","files")->rect;
        require(actual.w>original.w||!horizontal,"horizontal resize");
        require(actual.h>original.h||!vertical,"vertical resize");
        require(actual.x+actual.w==original.x+original.w||horizontal!=-1,"left anchor");
        require(actual.y+actual.h==original.y+original.h||vertical!=-1,"top anchor");
    }
    require(ws.widget("terminal","files","source")->rect.w>editorBefore.rect.w,"editor did not reflow");
    require(ws.widget("terminal","files","source")->text==editorBefore.text,"resize changed source");
    click("files","source");ws.key(269,true,2);
    for(int i=0;i<60;++i){ws.key(257,true);pump();type("// line");}
    auto map=ws.widget("terminal","files","minimap")->rect;
    auto window=ws.window("terminal","files")->rect;
    pointClick(window.x+map.x+8,window.y+32+map.y+5);pump();
    require(ws.widget("terminal","files","source")->editor.firstLine<5,"minimap did not scroll to beginning");
    pointClick(window.x+map.x+8,window.y+32+map.y+map.h-5);pump();
    require(ws.widget("terminal","files","source")->editor.firstLine>30,"minimap did not scroll to end");
    click("files","source");ws.key(269,true,2);ws.key(257,true);pump();
    const auto beforeCommand=ws.widget("terminal","files","source")->text;
    type("+entity");ws.key(257,true);pump();
    require(ws.widget("terminal","files","source")->text==beforeCommand,"directive leaked into source");
    if(ws.terminalScreen()){
        require(ws.widget("terminal","files","source")->text==beforeCommand,"physical mode lost buffer");
        type("+entity");ws.key(257,true);pump();
        require(!ws.terminalScreen(),"return from physical mode");
    }else require(ws.widget("terminal","files","status")->text.find("open space")!=std::string::npos,"physical placement status");
    click("files","save");
    // Use the platform-independent window chrome with a real Terminal window.
    auto current=ws.window("terminal","files")->rect;
    const auto chrome=[&](double x,double y){ws.move(x,y);ws.button(0,true);ws.button(0,false);pump();};
    chrome(current.x+current.w-47,current.y+17);
    auto* maximized=ws.window("terminal","files");
    require(maximized->maximized&&maximized->rect.w>=current.w,"maximize did not expand window");
    chrome(maximized->rect.x+maximized->rect.w-47,maximized->rect.y+17);
    auto restored=ws.window("terminal","files")->rect;
    require(restored.x==current.x&&restored.y==current.y&&restored.w==current.w&&restored.h==current.h,"restore lost window geometry");
    ws.move(restored.x+135,restored.y+16);ws.button(0,true);
    ws.move(ws.mouseX()+55,ws.mouseY());ws.button(0,false);pump();
    restored=ws.window("terminal","files")->rect;
    ws.move(restored.x+2,restored.y+restored.h-65);ws.button(0,true);
    ws.move(ws.mouseX()-25,ws.mouseY());ws.flushPointer();pump();
    const auto wider=ws.window("terminal","files")->rect;
    require(wider.w>restored.w&&wider.x+wider.w==restored.x+restored.w,"left resize lost opposite edge");
    ws.button(0,false);pump();
    const bool motion=ws.motional();ws.key(77,true,6);
    require(ws.motional()!=motion,"reduced motion did not toggle");
    ws.key(77,true,6);
    require(ws.widget("terminal","files","runtime_status")!=nullptr,"missing runtime capability status");
    std::cout<<"[TERMINAL] svg_widgets_eight_resize_handles_minimap_directive_window_chrome=PASS\n";
    std::cout<<"[TERMINAL] dock_actual_disk_create_edit_save_external_refresh_conflict_rename_confirm_delete_history_resize=PASS\n";
    if(nativeClick)std::cout<<"[TERMINAL] engine_native_mouse_icon_window_file_buttons=PASS\n";
}

// Run against the actual in-game workflow and physics ticks. The environment
// switch is only used by builds packaged with the C++ compiler for this check.
class TerminalRuntimeCheck {
public:
    bool update(ClientBridge& client, World& world, const std::filesystem::path& session) {
        auto require=[](bool ok,const char* what){
            if(!ok)throw std::runtime_error(std::string("terminal_runtime: ")+what);
        };
        auto& ws=client.workspace();
        const auto source=session/"terminal/scripts/scenario.cpp";
        auto click=[&](const char* id){
            const auto* w=ws.window("terminal","files");
            const auto* c=ws.widget("terminal","files",id);
            require(w&&c&&w->open&&c->enabled,id);
            ws.move(w->rect.x+c->rect.x+10,w->rect.y+32+c->rect.y+12);
            ws.button(0,true);ws.button(0,false);client.pumpEvents();
        };
        auto write=[&](const char* text){
            std::ofstream file(source,std::ios::binary|std::ios::trunc);
            file<<text;
            require(bool(file),"write source");
            file.close();
            click("refresh");
            click("run");
        };
        const auto* status=ws.widget("terminal","files","runtime_status");
        require(status&&client.isEnabled("terminal"),"Terminal disabled");
        const auto label=status->text;
        const EntityMetadata* cube=nullptr;
        for(const auto& pair:world.entities())
            if(pair.second.prefabId=="terminal.scenario_cube")cube=&pair.second;
        if(stage_==0){
            write(R"cpp(#include "nc_scenario.h"
extern "C" void nc_fixed_update(double dt) {
    static nc::Handle cube;
    static double t;
    if (!cube) cube=nc::spawn("terminal.scenario_cube", 0, 1.0, -2);
    t+=dt;
    nc::move(cube, 0.5*t, 1.0, -2);
    nc::velocity(cube, 0, 0, 0);
}
)cpp");
            stage_=1;
        }else if(stage_==1){
            if(label.find("failed")!=std::string::npos){
                click("runtime_log");
                const auto* log=ws.widget("terminal","scenario_log","log");
                throw std::runtime_error("terminal_runtime: initial run failed: "+(log?log->text:label));
            }
            if(!cube||cube->position.x<.15||label.rfind("Running",0)!=0)return false;
            first_=cube->id;
            const auto extra=source.parent_path()/"unlisted.hpp";
            std::ofstream(extra,std::ios::binary)<<"inline constexpr int ignored = 7;\n";
            const auto include="#include \""+extra.generic_u8string()+"\"\n"
                "extern \"C\" void nc_fixed_update(double) {}\n";
            write(include.c_str());
            stage_=2;
        }else if(stage_==2&&label.rfind("Apply failed",0)==0){
            require(cube&&cube->id==first_,"previous scenario lost after build failed");
            click("runtime_log");
            const auto* log=ws.widget("terminal","scenario_log","log");
            require(log&&log->text.find("file not found")!=std::string::npos,"compiler input isolation or diagnostics failed");
            ws.openWindow("terminal","scenario_log",false);client.pumpEvents();
            write(R"cpp(extern "C" void nc_fixed_update(double) {
    for(;;) { __asm__ volatile(""); }
}
)cpp");
            stage_=3;
        }else if(stage_==3&&label.rfind("Apply failed",0)==0){
            require(cube&&cube->id==first_,"previous scenario lost after a runtime trap");
            click("runtime_log");
            const auto* log=ws.widget("terminal","scenario_log","log");
            require(log&&log->text.find("instruction")!=std::string::npos,"infinite loop was not interrupted");
            ws.openWindow("terminal","scenario_log",false);client.pumpEvents();
            write(R"cpp(#include "nc_scenario.h"
extern "C" void nc_fixed_update(double dt) {
    static nc::Handle cube;
    static double t;
    t += dt;
    if (!cube) cube=nc::spawn("terminal.scenario_cube", -2, 1.2, -2);
    nc::color(cube, 1.0, 0.35, 0.1);
    nc::move(cube, -2.0 + 0.3*t, 1.2, -2.0);
    nc::velocity(cube, 0, 0, 0);
}
)cpp");
            stage_=4;
        }else if(stage_==4&&label.rfind("Running",0)==0){
            require(cube&&cube->id!=first_&&cube->color[0]>.9,"live replacement did not change the world");
            const auto id=cube->id;
            const auto position=cube->position.x;
            ws.setActive(false);client.pumpEvents();
            x_=position;
            first_=id;
            stage_=5;
        }else if(stage_==5&&cube&&cube->position.x>x_+.08){
            require(cube->id==first_&&client.isScenarioEntity(cube->id),"active scenario changed when Q closed");
            ws.setActive(true);client.pumpEvents();
            std::cout<<"[SCENARIO] live_ticks hot_reload compiler_diagnostics instruction_limit closed_workspace=PASS\n";
            return true;
        }
        return false;
    }
    void verifyStop(ClientBridge& client, const World& world) const {
        auto& ws=client.workspace();
        const auto* w=ws.window("terminal","files");
        const auto* c=ws.widget("terminal","files","stop");
        if(!w||!c||!c->enabled)throw std::runtime_error("terminal_runtime: missing Stop button");
        ws.move(w->rect.x+c->rect.x+10,w->rect.y+32+c->rect.y+12);
        ws.button(0,true);ws.button(0,false);client.pumpEvents();
        if(world.entities().count(first_))throw std::runtime_error("terminal_runtime: Stop left the scenario cube");
        std::cout<<"[SCENARIO] stop_removes_runtime_objects=PASS\n";
    }
private:
    int stage_=0;
    EntityId first_=0;
    double x_=0;
};
}

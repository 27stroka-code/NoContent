#pragma once
#include "client/Workspace.h"
#include "NativeSessionMetrics.h"

namespace nc {
// Opt-in native QA only. Commands exercise the actual workspace, including pointer capture.
inline void visualCheck(Workspace& ws,const std::filesystem::path& root) {
    static bool created=false;
    static int sample=0;
    static NativeSessionMetrics metrics;
    if(sample){
        metrics.frame(0);
        if(!--sample)metrics.save(root/"visual-ms.txt");
    }
    const auto path=root/"visual-check.request";
    if(!std::filesystem::exists(path))return;
    std::string action;
    {std::ifstream input(path);input>>action;}
    if(action.empty())return;
    auto click=[&](double x,double y){ws.move(x,y);ws.button(0,true);ws.button(0,false);};
    if(action=="measure"){metrics={};sample=801;}
    if(action=="open"){
        if(!created){
            auto window=[&](std::string id,std::string title,WorkspaceRect r){
                WorkspaceWindow w;w.id=id;w.title=title;w.rect=r;
                ws.putWindow("studio",w);
                ws.putTool("studio",{id,title,title.substr(0,1),id,{}});
            };
            auto widget=[&](std::string id,std::string key,std::string kind,std::string text,WorkspaceRect r,std::string tone=""){
                WorkspaceWidget b;b.id=key;b.kind=kind;b.text=text;b.rect=r;b.tone=tone;
                ws.putWidget("studio",id,b);
            };
            window("objects","Objects",{112,96,310,280});
            widget("objects","label","label","IN THIS SESSION",{18,10,250,27},"muted");
            widget("objects","item","button","Wooden chair",{18,45,272,35});
            widget("objects","box","button","Storage box",{18,88,272,35});
            widget("objects","note","label","2 objects",{18,193,210,29},"muted");
            window("surface","Material",{382,165,350,236});
            widget("surface","label","label","Surface name",{20,18,285,26});
            widget("surface","name","input","Oak / unfinished",{20,49,310,35});
            widget("surface","note","label","Wooden chair",{20,94,260,26},"muted");
            widget("surface","cancel","button","Cancel",{134,145,86,36});
            widget("surface","apply","button","Apply",{230,145,100,36},"accent");
            created=true;
        }
        ws.setActive(true);
        for(auto id:{"objects","surface"})ws.openWindow("studio",id,true);
        click(500,260);
        if(!ws.expanded())click(20,25);
        ws.move(640,360);
    }
    if(action=="close")ws.setActive(false);
    if(action=="show")ws.setActive(true);
    if(action=="focus")click(160,115);
    if(action=="drag"){ws.move(165,115);ws.button(0,true);ws.move(235,162);}
    if(action=="release")ws.button(0,false);
    if(action=="minimize")click(655,180);
    if(action=="restore"){
        for(std::size_t i=0;i<ws.tools().size();++i)if(ws.tools()[i].spec.window=="surface"){
            const auto r=ws.iconRect(i);click(r.x+10,r.y+10);break;
        }
    }
    if(action=="maximize")click(682,180);
    if(action=="normal")click(ws.width()-48,16);
    if(action=="resize"){ws.move(731,400);ws.button(0,true);ws.move(790,440);ws.button(0,false);}
    if(action=="rapid")ws.setActive(!ws.active());
    std::filesystem::remove(path);
}
}

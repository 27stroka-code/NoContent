#pragma once
#include "client/ClientBridge.h"
#include "doriax/WorldView.h"
#include <chrono>
#include <thread>
#include <iostream>

namespace nc {
class MusicScenarioCheck {
public:
    bool update(ClientBridge& client, WorldView& view, const World& world) {
        auto& ws=client.workspace();
        auto audio=view.gameplayHost().scenarioMedia;
        if (stage_==0) {
            clickWidget(client,"files","newfile");
            clickWidget(client,"dialog","choice3");
            auto* text=ws.widget("terminal","files","source");
            require(text && text->text.find("struct MusicSequencer")!=std::string::npos, "could not load the C++ demo");
            clickWidget(client,"files","run");
            stage_=1;
        } else if (stage_==1) {
            auto* status=ws.widget("terminal","files","runtime_status");
            require(status,"no status");
            if (status->text.find("failed")!=std::string::npos) {
                clickWidget(client,"files","runtime_log");
                auto* diag=ws.widget("terminal","scenario_log","log");
                throw std::runtime_error("music_scenario: "+(diag?diag->text:status->text));
            }
            for (const auto& pair:world.entities())
                if (pair.second.prefabId=="terminal.music_panel") entity_=pair.first;
            if (!entity_ || status->text.rfind("Running",0)!=0) return false;
            require(audio.position(entity_)<0,"clip autoplayed");
            ws.openWindow("terminal","files",false);
            client.pumpEvents();
            clickPanel(ws);
            stage_=2;
        } else if (stage_==2) {
            require(world.entities().count(entity_)!=0,"panel removed before audio start");
            const auto before=audio.position(entity_);
            if (before<.15) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(270));
            require(audio.position(entity_)>=before+.12,"audio stalled during a long frame");
            clickPanel(ws);
            stage_=3;
        } else if (stage_==3 && audio.position(entity_)<0) {
            clickPanel(ws);
            stage_=4;
        } else if (stage_==4) {
            const auto time=audio.position(entity_);
            if (time<.035) return false;
            require(time<.3,"clip did not restart at the beginning");
            stage_=5;
        } else if (stage_==5 && audio.position(entity_)>=.26) {
            std::cout<<"[MUSIC] real_world_ray click_starts_and_stops audio_clock_during_slow_frame restart=PASS\n";
            return true;
        }
        return false;
    }

    bool finish(ClientBridge& client,WorldView& view,const World& world) {
        auto audio=view.gameplayHost().scenarioMedia;
        auto& ws=client.workspace();
        if (stage_==5) {
            if (audio.position(entity_)>=0) return false;
            clickPanel(ws);
            stage_=6;
            return false;
        }
        if (audio.position(entity_)<=0) return false;
        ws.openWindow("terminal","files",true);
        client.pumpEvents();
        clickWidget(client,"files","stop");
        require(!world.entities().count(entity_)&&audio.position(entity_)<0,"Stop left the panel or voice active");
        std::cout<<"[MUSIC] natural_end no_loop cleanup_while_playing=PASS\n";
        return true;
    }

private:
    static void require(bool value,const char* reason) {
        if (!value) throw std::runtime_error(std::string("music_scenario: ")+reason);
    }
    static void clickWidget(ClientBridge& client,const char* ownerWindow,const char* key) {
        auto& ws=client.workspace();
        auto* window=ws.window("terminal",ownerWindow);
        auto* widget=ws.widget("terminal",ownerWindow,key);
        require(window&&window->open&&widget&&widget->enabled,key);
        ws.move(window->rect.x+widget->rect.x+12,window->rect.y+32+widget->rect.y+12);
        ws.button(0,true);ws.button(0,false);client.pumpEvents();
    }
    void clickPanel(Workspace& ws) const {
        require(ws.active(),"Q Workspace is closed");
        ws.move(ws.width()*.5,ws.height()*.5);
        require(ws.cursorHit().entity==entity_,"center ray did not reach the panel");
        ws.button(0,true);ws.button(0,false);
    }
    int stage_=0;
    EntityId entity_=0;
};
}

#include "Launcher.h"
#include "server/WorldMetrics.h"
#include "gi/HardwareGI.h"
#include "GLPlatform.h"
#include <gtk/gtk.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <signal.h>
#include <functional>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <thread>
#include "stb_image_write.h"
extern char** environ;
namespace nc {
namespace {
volatile sig_atomic_t presentRequested=0;
void presentSignal(int){presentRequested=1;}
bool gtkReady(){static const bool ready=gtk_init_check(nullptr,nullptr);return ready;}
void installTheme(){static bool installed=false;if(installed)return;installed=true;auto css=gtk_css_provider_new();gtk_css_provider_load_from_data(css,"window, dialog {background:#181b1d;color:#eeeeee;} button, entry, spinbutton, combobox button {background:#24282b;color:#eeeeee;border-color:#373c40;} button {padding:10px;} button:hover {background:#333a3f;} label {color:#eeeeee;}",-1,nullptr);gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),GTK_STYLE_PROVIDER(css),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);g_object_unref(css);}
using Action=std::function<void()>;
std::function<void(GtkWidget*)> qaDialog;
void clicked(GtkWidget*,gpointer p){try{(*static_cast<Action*>(p))();}catch(const std::exception& e){reportError("NoContent",e.what());}}
void connect(GtkWidget* widget,Action action){g_signal_connect_data(widget,"clicked",G_CALLBACK(clicked),new Action(std::move(action)),[](gpointer p,GClosure*){delete static_cast<Action*>(p);},GConnectFlags(0));}
GtkWidget* box(GtkWidget* container,int spacing=10){auto b=gtk_box_new(GTK_ORIENTATION_VERTICAL,spacing);gtk_container_set_border_width(GTK_CONTAINER(b),16);gtk_container_add(GTK_CONTAINER(container),b);return b;}
void add(GtkWidget* b,GtkWidget* w){gtk_box_pack_start(GTK_BOX(b),w,FALSE,FALSE,0);}
GtkWidget* label(GtkWidget* b,const std::string& s){auto w=gtk_label_new(s.c_str());gtk_label_set_xalign(GTK_LABEL(w),0);add(b,w);return w;}
GtkWidget* button(GtkWidget* b,const char* title,Action action){auto w=gtk_button_new_with_label(title);add(b,w);connect(w,std::move(action));return w;}
GtkWidget* combo(GtkWidget* b,const char* title,const std::vector<std::string>& values,int selected){label(b,title);auto w=gtk_combo_box_text_new();for(auto& v:values)gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w),v.c_str());gtk_combo_box_set_active(GTK_COMBO_BOX(w),selected);add(b,w);return w;}
GtkWidget* spin(GtkWidget* b,const char* title,double value,double min,double max,double step=1){label(b,title);auto w=gtk_spin_button_new_with_range(min,max,step);gtk_spin_button_set_value(GTK_SPIN_BUTTON(w),value);add(b,w);return w;}
GtkWidget* check(GtkWidget* b,const char* title,bool value){auto w=gtk_check_button_new_with_label(title);gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w),value);add(b,w);return w;}
bool checked(GtkWidget* w){return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w));}
GtkWidget* dialog(GtkWindow* parent,const char* title,int w,int h){auto d=gtk_dialog_new_with_buttons(title,parent,GTK_DIALOG_MODAL,"Cancel",GTK_RESPONSE_CANCEL,"Apply",GTK_RESPONSE_OK,nullptr);auto display=gdk_display_get_default();auto monitor=gdk_display_get_primary_monitor(display);if(!monitor&&gdk_display_get_n_monitors(display)>0)monitor=gdk_display_get_monitor(display,0);if(monitor){GdkRectangle work;gdk_monitor_get_workarea(monitor,&work);w=std::min(w,std::max(300,work.width-32));h=std::min(h,std::max(240,work.height-48));}gtk_window_set_default_size(GTK_WINDOW(d),w,h);
    if(qaDialog)g_timeout_add(150,[](gpointer p)->gboolean{qaDialog(GTK_WIDGET(p));return G_SOURCE_REMOVE;},d);
    return d;}
GtkWidget* scrollBox(GtkWidget* d){auto sc=gtk_scrolled_window_new(nullptr,nullptr);gtk_widget_set_vexpand(sc,TRUE);gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))),sc,TRUE,TRUE,0);return box(sc);}
void applyDialog(GtkWidget* d,const Action& apply){
    gtk_widget_show_all(d);
    while(gtk_dialog_run(GTK_DIALOG(d))==GTK_RESPONSE_OK){try{apply();break;}catch(const std::exception& e){reportError("NoContent",e.what());}}
    gtk_widget_destroy(d);
}
bool spawn(const std::filesystem::path& program,std::vector<std::string> args){
    args.insert(args.begin(),program.string());std::vector<char*> argv;for(auto& arg:args)argv.push_back(arg.data());argv.push_back(nullptr);pid_t pid=0;
    if(posix_spawnp(&pid,program.c_str(),nullptr,nullptr,argv.data(),environ)!=0)return false;
    std::thread([pid]{int status;while(waitpid(pid,&status,0)<0&&errno==EINTR){}}).detach();return true;
}
void modOptions(GtkWindow* parent,const ModManifest& mod,ModOptions& values){
    try{values=validatedOptions(mod,values);}catch(const std::exception&){values=validatedOptions(mod);}
    auto d=dialog(parent,mod.name.c_str(),440,480);auto b=scrollBox(d);std::vector<GtkWidget*> fields;
    for(const auto& spec:mod.settings){auto it=values.find(spec.id);const auto& v=it==values.end()?spec.defaultValue:it->second;GtkWidget* field;
        if(std::holds_alternative<bool>(v))field=check(b,spec.label.c_str(),std::get<bool>(v));
        else if(std::holds_alternative<double>(v))field=spin(b,spec.label.c_str(),std::get<double>(v),spec.minimum,spec.maximum,.1);
        else{auto it=std::find(spec.choices.begin(),spec.choices.end(),std::get<std::string>(v));field=combo(b,spec.label.c_str(),spec.choices,int(it-spec.choices.begin()));}fields.push_back(field);
    }
    applyDialog(d,[&]{auto next=values;for(std::size_t i=0;i<fields.size();++i){const auto& spec=mod.settings[i];if(GTK_IS_TOGGLE_BUTTON(fields[i]))next[spec.id]=checked(fields[i]);else if(GTK_IS_SPIN_BUTTON(fields[i]))next[spec.id]=gtk_spin_button_get_value(GTK_SPIN_BUTTON(fields[i]));else next[spec.id]=spec.choices.at(gtk_combo_box_get_active(GTK_COMBO_BOX(fields[i])));}values=validatedOptions(mod,next);});
}
struct Menu {
    SessionStore& store;GameSettings& settings;ModRegistry catalog;std::filesystem::path mods,exe;GtkWidget* window=nullptr;std::vector<std::pair<GtkWidget*,std::pair<const char*,const char*>>> mainButtons;
    const char* tr(const char* en,const char* ru)const{return settings.language=="ru"?ru:en;}
    void setup(const Session* original=nullptr){
        catalog=ModRegistry::load(mods);
        Session s=original?*original:Session{};if(!original){s.name=tr("My session","Моя сессия");auto profile=store.modProfile();s.mods=profile.enabled;s.modOptions=profile.options;if(!profile.configured)for(const auto& mod:catalog.ordered)s.mods.push_back(mod.id);}
        auto d=dialog(GTK_WINDOW(window),tr("Session","Сессия"),520,400);auto b=scrollBox(d);label(b,tr("Session name","Название сессии"));auto name=gtk_entry_new();gtk_entry_set_text(GTK_ENTRY(name),s.name.c_str());add(b,name);
        std::vector<std::string> warnings;const auto presets=SessionStore::presets(catalog,warnings);std::vector<std::string> worlds{tr("Concrete room (16x16x5)","Бетонная комната (16×16×5)"),tr("Custom dimensions","Свои размеры")};int worldIndex=s.worldType=="custom"?1:0;
        for(auto& p:presets){if(s.worldPreset==p.id)worldIndex=int(worlds.size());worlds.push_back(std::string(tr("Mod: ","Моды: "))+p.title);}
        auto type=combo(b,tr("World","Мир"),worlds,worldIndex);auto x=spin(b,"X / m",s.room.x,4,128);auto y=spin(b,"Y / m",s.room.y,3,s.worldType=="mod"?128:32);auto z=spin(b,"Z / m",s.room.z,4,128);auto ceiling=check(b,tr("Ceiling","Потолок"),s.room.ceiling);
        if(original){gtk_widget_set_sensitive(name,FALSE);for(auto w:{type,x,y,z,ceiling})gtk_widget_set_sensitive(w,FALSE);}
        label(b,tr("Active mods","Активные моды"));std::vector<std::pair<std::string,GtkWidget*>> enabled;
        for(const auto& mod:catalog.ordered){auto w=check(b,mod.name.c_str(),std::find(s.mods.begin(),s.mods.end(),mod.id)!=s.mods.end());enabled.push_back({mod.id,w});if(!mod.settings.empty())button(b,(mod.name+" · options").c_str(),[&,mod]{modOptions(GTK_WINDOW(d),mod,s.modOptions[mod.id]);});}
        auto save=combo(b,tr("Autosave / minutes","Автосохранение / минуты"),{"5","10","30"},s.autosaveMinutes==30?2:s.autosaveMinutes==10?1:0);
        gtk_widget_show_all(d);bool done=false;while(!done&&gtk_dialog_run(GTK_DIALOG(d))==GTK_RESPONSE_OK){try{
            if(original&&store.inUse(s.id))throw std::runtime_error("Close the running session before editing it");
            s.name=gtk_entry_get_text(GTK_ENTRY(name));if(!original){int index=gtk_combo_box_get_active(GTK_COMBO_BOX(type));s.worldType=index==0?"standard":index==1?"custom":"mod";s.room=index==0?RoomOptions{}:index==1?RoomOptions{gtk_spin_button_get_value(GTK_SPIN_BUTTON(x)),gtk_spin_button_get_value(GTK_SPIN_BUTTON(y)),gtk_spin_button_get_value(GTK_SPIN_BUTTON(z)),checked(ceiling)}:presets.at(index-2).room;if(index>=2)s.worldPreset=presets.at(index-2).id;}
            s.mods.clear();for(auto& item:enabled)if(checked(item.second))s.mods.push_back(item.first);if(s.worldType=="mod")for(auto& p:presets)if(p.id==s.worldPreset)s.mods.push_back(p.owner);s.mods=SessionStore::resolveMods(catalog,s.mods);for(const auto& mod:catalog.ordered)if(std::find(s.mods.begin(),s.mods.end(),mod.id)!=s.mods.end())s.modOptions[mod.id]=validatedOptions(mod,s.modOptions[mod.id]);
            const int index=gtk_combo_box_get_active(GTK_COMBO_BOX(save));s.autosaveMinutes=index==2?30:index==1?10:5;store.save(s);if(!original){store.saveSettings(settings);if(!launchExecutable(backendExecutable(exe,settings.backend),s.id))throw std::runtime_error("Could not launch session");}done=true;
        }catch(const std::exception& e){reportError("NoContent",e.what());}}
        gtk_widget_destroy(d);
    }
    void sessions(){
        auto d=dialog(GTK_WINDOW(window),tr("Sessions","Сессии"),890,540);auto b=scrollBox(d);std::vector<std::string> warnings;
        for(const auto& s:store.list(&warnings)){label(b,s.name+" · "+s.updated);auto file=store.directory(s.id)/"preview.png";if(std::filesystem::exists(file)){GError* err=nullptr;auto p=gdk_pixbuf_new_from_file_at_scale(file.c_str(),256,144,TRUE,&err);if(p){add(b,gtk_image_new_from_pixbuf(p));g_object_unref(p);}if(err)g_error_free(err);}
            button(b,tr("Play","Играть"),[&,s]{if(!launchExecutable(backendExecutable(exe,settings.backend),s.id))throw std::runtime_error("Could not launch session");});button(b,tr("Session settings","Параметры сессии"),[&,s]{setup(&s);});
            button(b,tr("Delete session…","Удалить сессию…"),[&,s]{auto q=gtk_message_dialog_new(GTK_WINDOW(d),GTK_DIALOG_MODAL,GTK_MESSAGE_QUESTION,GTK_BUTTONS_YES_NO,"Delete %s?",s.name.c_str());if(gtk_dialog_run(GTK_DIALOG(q))==GTK_RESPONSE_YES)store.erase(s.id);gtk_widget_destroy(q);});
        }
        for(auto& warning:warnings)label(b,warning);gtk_widget_show_all(d);gtk_dialog_run(GTK_DIALOG(d));gtk_widget_destroy(d);
    }
    void modManager(){
        catalog=ModRegistry::load(mods);
        auto d=dialog(GTK_WINDOW(window),tr("Mods","Моды"),440,540);auto b=scrollBox(d);auto profile=store.modProfile();if(!profile.configured)for(const auto& mod:catalog.ordered)profile.enabled.push_back(mod.id);std::vector<std::pair<std::string,GtkWidget*>> enabled;
        button(b,tr("Open mods folder","Открыть папку mods"),[&]{std::filesystem::create_directories(mods);if(!spawn("xdg-open",{mods.string()}))throw std::runtime_error("Install xdg-utils to open folders");});
        auto workshop=button(b,"Steam Workshop (unavailable)",[]{});gtk_widget_set_sensitive(workshop,FALSE);
        for(const auto& mod:catalog.ordered){enabled.push_back({mod.id,check(b,mod.name.c_str(),std::find(profile.enabled.begin(),profile.enabled.end(),mod.id)!=profile.enabled.end())});if(!mod.settings.empty())button(b,(mod.name+" · options").c_str(),[&,mod]{modOptions(GTK_WINDOW(d),mod,profile.options[mod.id]);});}
        applyDialog(d,[&]{profile.enabled.clear();for(auto& item:enabled)if(checked(item.second))profile.enabled.push_back(item.first);profile.enabled=SessionStore::resolveMods(catalog,profile.enabled);for(const auto& mod:catalog.ordered)if(std::find(profile.enabled.begin(),profile.enabled.end(),mod.id)!=profile.enabled.end())profile.options[mod.id]=validatedOptions(mod,profile.options[mod.id]);profile.configured=true;store.saveModProfile(profile);});
    }
    void prefs(){
        auto d=dialog(GTK_WINDOW(window),tr("Settings","Настройки"),640,800);auto b=scrollBox(d);
        auto preset=combo(b,tr("Graphics preset","Графический пресет"),{"Auto","Modern","Legacy / Potato PC","Low","Medium","High","Ultra"},std::max(0,graphicsPresetIndex(settings.graphicsPreset)));
        auto volume=spin(b,tr("Volume","Громкость"),settings.volume,0,100);auto lang=combo(b,"Language / Язык",{"English","Русский"},settings.language=="ru"?1:0);auto sensitivity=spin(b,tr("Mouse sensitivity","Чувствительность мыши"),settings.sensitivity,.1,5,.05);
        auto width=spin(b,tr("Width","Ширина"),settings.width,640,7680);auto height=spin(b,tr("Height","Высота"),settings.height,360,4320);auto fullscreen=check(b,tr("Fullscreen","Полный экран"),settings.fullscreen);auto vsync=check(b,"VSync",settings.vsync);auto taa=check(b,"TAA",settings.taa);
        auto ssaa=check(b,tr("Supersampling (SSAA)","Суперсэмплинг (SSAA)"),settings.supersampling);
        const auto& p=settings.performance;
        auto options=[&](const char* title,const auto& values,int current,const char* zero,const char* suffix=""){
            std::vector<std::string> names;
            int selected=0;
            for(int value:values){
                if(value==current)selected=int(names.size());
                names.push_back(value?std::to_string(value)+suffix:zero);
            }
            return combo(b,title,names,selected);
        };
        std::vector<std::string> chunks{tr("Auto (map)","Авто (карта)")};
        for(int i=1;i<=metrics::maxRenderRadiusChunks;++i)chunks.push_back(std::to_string(i));
        auto distance=combo(b,tr("Draw distance (chunks)","Дальность прорисовки (чанки)"),chunks,std::max(0,p.renderDistanceChunks));
        auto scale=options(tr("Render resolution","Разрешение 3D-сцены"),renderScales,p.renderScale,"","%");
        auto cap=options(tr("FPS limit","Лимит FPS"),frameLimits,p.frameLimit,tr("Unlimited","Без лимита"));
        auto shadows=options(tr("Shadow resolution","Разрешение теней"),shadowResolutions,p.shadowResolution,tr("Auto (preset)","Авто (пресет)"));
        auto reflections=combo(b,tr("Reflections","Отражения"),{tr("Auto (preset)","Авто (пресет)"),tr("Off","Выкл."),tr("Low","Низкие"),tr("Medium","Средние"),tr("High","Высокие"),"Ultra"},p.reflections+1);
        auto showFps=check(b,tr("Show FPS in game","Показывать FPS в игре"),p.showFps);
        auto gi=combo(b,"World GI",{"Off","Low","Medium","High","Ultra"},settings.worldGI);auto smooth=combo(b,tr("GI smoothing","Сглаживание GI"),{"Off","Low","Medium","High"},settings.giSmoothing);label(b,tr("OpenGL. Changes apply to the next session.","OpenGL. Изменения применятся к следующей сессии."));
        label(b,tr("Rays per light / GI point (1-8000; RT accumulates)","Лучей от источника / на точку GI (1–8000; RT: накопление)"));auto rays=gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL,1,8000,1);gtk_range_set_value(GTK_RANGE(rays),settings.giLightRays);add(b,rays);
        const auto rt=nc::gi::hardwareRTSupport();auto cpu=gtk_radio_button_new_with_label(nullptr,"CPU");auto gpu=gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(cpu),"GPU (RT)");add(b,cpu);add(b,gpu);gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(rt.available&&settings.giExecution=="gpu_rt"?gpu:cpu),TRUE);gtk_widget_set_sensitive(gpu,rt.available);
        auto status=label(b,"");gtk_label_set_line_wrap(GTK_LABEL(status),TRUE);auto updateRT=[=]{std::string text;if(gtk_combo_box_get_active(GTK_COMBO_BOX(preset))==2)text=tr("GI is off in Legacy / Potato.","В Legacy / Potato GI отключён.");else if(gtk_range_get_value(GTK_RANGE(rays))>=500&&!checked(gpu))text=tr("500+ rays: use GPU (RT); CPU GI may update slowly.","От 500 лучей рекомендуется GPU (RT); на CPU обновление света может быть медленным.");if(!rt.available)text+=" GPU RT: "+rt.reason;else if(text.empty())text="RT: "+rt.device;gtk_label_set_text(GTK_LABEL(status),text.c_str());};
        for(auto control:{rays,cpu,gpu})g_signal_connect_data(control,control==rays?"value-changed":"toggled",G_CALLBACK(clicked),new Action(updateRT),[](gpointer p,GClosure*){delete static_cast<Action*>(p);},GConnectFlags(0));updateRT();
        auto setLegacyControls=[=]{const bool legacy=gtk_combo_box_get_active(GTK_COMBO_BOX(preset))==2;if(legacy){gtk_spin_button_set_value(GTK_SPIN_BUTTON(width),1280);gtk_spin_button_set_value(GTK_SPIN_BUTTON(height),720);gtk_combo_box_set_active(GTK_COMBO_BOX(gi),0);gtk_combo_box_set_active(GTK_COMBO_BOX(smooth),0);}gtk_widget_set_sensitive(taa,!legacy);gtk_widget_set_sensitive(gi,!legacy);gtk_widget_set_sensitive(smooth,!legacy);gtk_widget_set_sensitive(rays,!legacy);gtk_widget_set_sensitive(gpu,!legacy&&rt.available);if(legacy)gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(cpu),TRUE);updateRT();};
        auto changePreset=[=]{
            const auto& profile=graphicsPresets[gtk_combo_box_get_active(GTK_COMBO_BOX(preset))];
            if(profile.gi>=0){
                gtk_combo_box_set_active(GTK_COMBO_BOX(gi),profile.gi);
                gtk_combo_box_set_active(GTK_COMBO_BOX(smooth),profile.smoothing);
                gtk_range_set_value(GTK_RANGE(rays),profile.lightRays);
                gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(taa),profile.taa);
            }
            setLegacyControls();
        };
        g_signal_connect_data(preset,"changed",G_CALLBACK(clicked),new Action(changePreset),[](gpointer p,GClosure*){delete static_cast<Action*>(p);},GConnectFlags(0));
        setLegacyControls();
        applyDialog(d,[&]{
            auto next=settings;
            const auto selected=[](GtkWidget* widget){return gtk_combo_box_get_active(GTK_COMBO_BOX(widget));};
            const int drawDistance=selected(distance);
            next.performance={drawDistance>0?drawDistance:-1,renderScales[selected(scale)],frameLimits[selected(cap)],
                shadowResolutions[selected(shadows)],selected(reflections)-1,checked(showFps)};
            const int profile=selected(preset);
            next.supersampling=checked(ssaa);
            next.taa=checked(taa)&&profile!=2;next.giLightRays=int(gtk_range_get_value(GTK_RANGE(rays)));next.giExecution=checked(gpu)?"gpu_rt":"cpu";next.graphicsPreset=graphicsPresets[profile].id;next.backend="gl";next.volume=gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(volume));next.language=selected(lang)?"ru":"en";next.sensitivity=gtk_spin_button_get_value(GTK_SPIN_BUTTON(sensitivity));next.width=gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(width));next.height=gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(height));next.fullscreen=checked(fullscreen);next.vsync=checked(vsync);next.worldGI=selected(gi);next.giSmoothing=selected(smooth);if(profile==2)next.worldGI=next.giSmoothing=0;
            store.saveSettings(next);settings=next;for(auto& item:mainButtons)gtk_button_set_label(GTK_BUTTON(item.first),tr(item.second.first,item.second.second));
        });
    }
};
}
void reportError(const char* title,const char* message){std::cerr<<"["<<title<<"] "<<message<<'\n';if(!gtkReady())return;auto d=gtk_message_dialog_new(nullptr,GTK_DIALOG_MODAL,GTK_MESSAGE_ERROR,GTK_BUTTONS_CLOSE,"%s: %s",title,message);gtk_dialog_run(GTK_DIALOG(d));gtk_widget_destroy(d);}
std::filesystem::path backendExecutable(const std::filesystem::path& exe,const std::string& backend){if(backend=="gl")return exe;auto root=packageRoot(exe.parent_path());auto candidate=(root.empty()?exe.parent_path():root)/"renderers/vulkan/NoContent";return std::filesystem::exists(candidate)?candidate:exe;}
bool launchExecutable(const std::filesystem::path& exe,const std::string& id,bool handoff){std::vector<std::string> args;if(!id.empty()){args={"--session",id,"--launcher-pid",std::to_string(getpid())};if(handoff)args.push_back("--session-smoke");}return spawn(exe,args);}
bool focusLauncher(std::uint32_t pid){
    if(pid<=1||pid!=std::uint32_t(getppid()))return false;
    std::error_code error;const auto parent=std::filesystem::read_symlink("/proc/"+std::to_string(pid)+"/exe",error);if(error)return false;
    const auto self=std::filesystem::read_symlink("/proc/self/exe",error);return !error&&parent==self&&kill(pid,SIGUSR1)==0;
}
std::optional<Session> runLauncher(SessionStore& store,GameSettings& settings,const ModRegistry& catalog,const std::filesystem::path& mods,const std::filesystem::path& exe){
    if(!gtkReady())throw std::runtime_error("A graphical Linux desktop is required (DISPLAY/XWayland). Use core tests for headless validation.");
    Menu menu{store,settings,catalog,mods,exe};menu.window=gtk_window_new(GTK_WINDOW_TOPLEVEL);gtk_window_set_title(GTK_WINDOW(menu.window),"NoContent");gtk_window_set_default_size(GTK_WINDOW(menu.window),300,400);
    installTheme();
    auto b=box(menu.window);auto title=label(b,"NoContent");auto attrs=pango_attr_list_new();pango_attr_list_insert(attrs,pango_attr_size_new(28*PANGO_SCALE));gtk_label_set_attributes(GTK_LABEL(title),attrs);pango_attr_list_unref(attrs);label(b,"There is nothing here.");
    auto mainButton=[&](const char* en,const char* ru,Action action){auto w=button(b,menu.tr(en,ru),std::move(action));menu.mainButtons.push_back({w,{en,ru}});};
    mainButton("CONTINUE","ПРОДОЛЖИТЬ",[&]{menu.setup();});mainButton("SESSIONS","СЕССИИ",[&]{menu.sessions();});mainButton("MODS","МОДЫ",[&]{menu.modManager();});mainButton("SETTINGS","НАСТРОЙКИ",[&]{menu.prefs();});mainButton("EXIT","ВЫХОД",[&]{gtk_widget_destroy(menu.window);});
    g_signal_connect(menu.window,"destroy",G_CALLBACK(gtk_main_quit),nullptr);struct sigaction action{};action.sa_handler=presentSignal;sigemptyset(&action.sa_mask);sigaction(SIGUSR1,&action,nullptr);
    auto timer=g_timeout_add(100,[](gpointer p)->gboolean{if(presentRequested){presentRequested=0;gtk_window_present(GTK_WINDOW(p));}return TRUE;},menu.window);
    gtk_widget_show_all(menu.window);gtk_main();g_source_remove(timer);return {};
}
PauseChoice showPause(const GameSettings&,std::optional<PauseChoice> test){if(test)return *test;if(!gtkReady())return PauseChoice::resume;auto d=gtk_dialog_new_with_buttons("NoContent",nullptr,GTK_DIALOG_MODAL,"Resume",1,"Main menu",2,"Exit",3,nullptr);gtk_widget_show_all(d);int response=gtk_dialog_run(GTK_DIALOG(d));gtk_widget_destroy(d);return response==2?PauseChoice::menu:response==3?PauseChoice::exit:PauseChoice::resume;}
bool captureSessionPreview(const std::filesystem::path& file){
    const auto [w,h]=nc::glDrawableSize();if(w<=0||h<=0||w>7680||h>4320)return false;
    using Bind=void(APIENTRY*)(GLenum,GLuint);auto bind=reinterpret_cast<Bind>(glProc("glBindFramebuffer"));if(!bind)return false;
    GLint previous=0,framebuffer=0;glGetIntegerv(GL_READ_BUFFER,&previous);glGetIntegerv(0x8CAA,&framebuffer);bind(0x8CA8,0);glReadBuffer(GL_FRONT);std::vector<unsigned char> pixels(std::size_t(w)*h*4);glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());auto nonempty=[&]{for(std::size_t i=0;i<pixels.size();i+=4)if(pixels[i]||pixels[i+1]||pixels[i+2])return true;return false;};if(!nonempty()){glReadBuffer(GL_BACK);glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());}bind(0x8CA8,GLuint(framebuffer));glReadBuffer(previous);if(!nonempty())return false;stbi_flip_vertically_on_write(1);bool ok=stbi_write_png(file.c_str(),int(w),int(h),4,pixels.data(),int(w)*4)!=0;stbi_flip_vertically_on_write(0);return ok;
}
void verifyLauncher(SessionStore&,const ModRegistry& catalog,const std::filesystem::path& mods,const std::filesystem::path& exe,const std::filesystem::path& output){
    if(!gtkReady())throw std::runtime_error("GTK initialization failed");
    installTheme();std::filesystem::create_directories(output);SessionStore isolated(output/"userdata");GameSettings settings;Menu menu{isolated,settings,catalog,mods,exe};
    menu.window=gtk_window_new(GTK_WINDOW_TOPLEVEL);gtk_window_set_title(GTK_WINDOW(menu.window),"NoContent QA");gtk_widget_show(menu.window);
    auto controls=[](GtkWidget* root,GType type){std::vector<GtkWidget*> result;std::function<void(GtkWidget*)> visit=[&](GtkWidget* w){if(g_type_check_instance_is_a(reinterpret_cast<GTypeInstance*>(w),type))result.push_back(w);if(GTK_IS_CONTAINER(w)){auto children=gtk_container_get_children(GTK_CONTAINER(w));for(auto it=children;it;it=it->next)visit(GTK_WIDGET(it->data));g_list_free(children);}};visit(root);return result;};
    auto capture=[&](GtkWidget* d,const char* name){GtkAllocation allocation;gtk_widget_get_allocation(d,&allocation);gtk_widget_size_allocate(d,&allocation);gtk_container_check_resize(GTK_CONTAINER(d));auto surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,gtk_widget_get_allocated_width(d),gtk_widget_get_allocated_height(d));auto cr=cairo_create(surface);gtk_widget_draw(d,cr);cairo_surface_write_to_png(surface,(output/name).c_str());cairo_destroy(cr);cairo_surface_destroy(surface);};
    qaDialog=[&](GtkWidget* d){capture(d,"create-session.png");gtk_dialog_response(GTK_DIALOG(d),GTK_RESPONSE_CANCEL);};menu.setup();
    Session session;session.name="Linux launcher QA";isolated.save(session);
    qaDialog=[&](GtkWidget* d){auto c=controls(d,GTK_TYPE_COMBO_BOX);gtk_combo_box_set_active(GTK_COMBO_BOX(c.back()),1);capture(d,"edit-session.png");gtk_dialog_response(GTK_DIALOG(d),GTK_RESPONSE_OK);};menu.setup(&session);
    if(isolated.read(session.id).autosaveMinutes!=10)throw std::runtime_error("Session controls did not persist");
    qaDialog=[&](GtkWidget* d){capture(d,"sessions.png");gtk_dialog_response(GTK_DIALOG(d),GTK_RESPONSE_CANCEL);};menu.sessions();
    qaDialog=[&](GtkWidget* d){capture(d,"mods.png");gtk_dialog_response(GTK_DIALOG(d),GTK_RESPONSE_OK);};menu.modManager();if(!isolated.modProfile().configured)throw std::runtime_error("Mod profile did not persist");
    for(const auto& mod:catalog.ordered)if(!mod.settings.empty()){auto values=validatedOptions(mod);qaDialog=[&](GtkWidget* d){capture(d,"mod-options.png");gtk_dialog_response(GTK_DIALOG(d),GTK_RESPONSE_OK);};modOptions(GTK_WINDOW(menu.window),mod,values);validatedOptions(mod,values);break;}
    qaDialog=[&](GtkWidget* d){auto c=controls(d,GTK_TYPE_COMBO_BOX),spins=controls(d,GTK_TYPE_SPIN_BUTTON);gtk_combo_box_set_active(GTK_COMBO_BOX(c.at(0)),2);gtk_combo_box_set_active(GTK_COMBO_BOX(c.at(1)),1);gtk_spin_button_set_value(GTK_SPIN_BUTTON(spins.at(0)),23);gtk_spin_button_set_value(GTK_SPIN_BUTTON(spins.at(1)),1.75);capture(d,"settings.png");gtk_dialog_response(GTK_DIALOG(d),GTK_RESPONSE_OK);};menu.prefs();
    const auto saved=isolated.settings();if(saved.volume!=23||saved.sensitivity!=1.75||saved.language!="ru"||saved.graphicsPreset!="legacy"||saved.worldGI!=0||saved.width!=1280)throw std::runtime_error("Settings controls did not persist");
    qaDialog={};gtk_widget_destroy(menu.window);isolated.erase(session.id);std::ofstream(output/"linux-launcher.txt")<<"Real GTK session create/cancel, edit/autosave, list, mod profile/options, Legacy/language/audio/sensitivity settings OK\n";
}
}

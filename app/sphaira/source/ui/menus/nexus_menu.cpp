#include <map>
#include <set>
#include <dirent.h>
#include "nexus/carpetas_recientes.hpp"
#include "nexus/localize.hpp"
#include "nexus/package.hpp"
#include "nexus/linked_game_folder.hpp"
#include "nexus/routing_backup.hpp"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/nexus_temas.hpp"
#include "nexus_traduccion.hpp"
#include "nexus/lifecycle.hpp"
#include "nexus_insignia.hpp"
#include "ui/nexus_iconos_bacan.hpp"
#include "ui/nexus_confirmar.hpp"
#include "ui/menus/nexus_menu.hpp"
#include "ui/menus/manager_tools_menu.hpp"
#include "ui/menus/extended_tools_menu.hpp"
#include "ui/menus/estante_menu.hpp"
#include "ui/nvg_util.hpp"
#include "ui/nexus_layout.hpp"
#include "ui/nexus_library.hpp"
#include "ui/nexus_dialog.hpp"
#include "ui/nexus_icons.hpp"
#include "ui/nexus_violet.hpp"
#include "ui/sidebar.hpp"
#include "ui/option_box.hpp"
#include "ui/progress_box.hpp"
#include "app.hpp"
#include "title_info.hpp"
#include "image.hpp"
#include "nexus/update.hpp"
#include "nexus/update_restart.hpp"
#include "nexus/lifecycle.hpp"
#include "nexus/vsd_policy.hpp"
#include "nexus/homebrew.hpp"
#include "nexus/port_transfer.hpp"
#include "nexus/port_catalog.hpp"
#include "swkbd.hpp"
#include "nexus/home_badges.hpp"
#include "nexus/completion.hpp"
#include "nexus/dump.hpp"
#include "nexus/index_recovery.hpp"
#include "nexus/recovery_ui.hpp"
#include "nexus/usb_health.hpp"
#include "nexus/usb_import.hpp"
#include "nexus/usb_import_scan.hpp"
#include "nexus/usb_ticket_prepare.hpp"
#include "nexus/usb_library_startup.hpp"
#include "utils/devoptab.hpp"
#include "nexus/badge_pixels.hpp"
#include "nexus/watchdog.h"
#include "nro.hpp"
#include "utils/utils.hpp"
#include "utils/thread.hpp"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace sphaira::ui::menu::nexusmenu {
using nexus::Target;
namespace view=nexusview;
class InstallSourcesSidebar final:public Sidebar {
    const std::function<void(Sidebar&)> populate;
    bool focused_once{};
public:
    explicit InstallSourcesSidebar(std::function<void(Sidebar&)> fill)
        :Sidebar("Install games","Where are your install files?",Sidebar::Side::RIGHT),populate(std::move(fill)){populate(*this);}
    void OnFocusGained() noexcept override {
        // Settings can be saved while this list remains beneath a child menu.
        // Rebuild on return, after its old row callbacks have finished.
        if(focused_once){ClearEntries();populate(*this);}
        focused_once=true;Sidebar::OnFocusGained();
    }
};
struct IconPainter {
    NVGcontext* vg;
    void Path(std::initializer_list<view::Point> points,bool close) {
        nvgBeginPath(vg);bool first=true;
        for(auto p:points){if(first)nvgMoveTo(vg,p.x,p.y);else nvgLineTo(vg,p.x,p.y);first=false;}
        if(close)nvgClosePath(vg);
        nvgStroke(vg);
    }
    void Rect(float x,float y,float w,float h,float radius) {
        nvgBeginPath(vg);nvgRoundedRect(vg,x,y,w,h,radius);nvgStroke(vg);
    }
    void Circle(float x,float y,float radius) {
        nvgBeginPath(vg);nvgCircle(vg,x,y,radius);nvgStroke(vg);
    }
    // Nexus Bacán: punto relleno y arco (grados, sentido horario).
    void Dot(float x,float y,float radius) {
        nvgSave(vg);nvgBeginPath(vg);nvgCircle(vg,x,y,radius);
        nvgFillColor(vg,color);nvgFill(vg);nvgRestore(vg);
    }
    void Arc(float cx,float cy,float r,float a0,float a1) {
        nvgBeginPath(vg);nvgArc(vg,cx,cy,r,nvgDegToRad(a0),nvgDegToRad(a1),NVG_CW);nvgStroke(vg);
    }
    NVGcolor color{};
};
static void MenuIcon(NVGcontext* vg,view::MenuIcon icon,float x,float y,float size,NVGcolor colour) {
    nvgSave(vg);nvgTranslate(vg,x,y);nvgScale(vg,size/96,size/96);
    nvgStrokeColor(vg,colour);nvgStrokeWidth(vg,4.6f);nvgLineCap(vg,NVG_ROUND);nvgLineJoin(vg,NVG_ROUND);
    IconPainter painter{vg};painter.color=colour;view::PaintIconBacan(painter,icon);nvgRestore(vg);
}
// Guía de la primera vez: una sola pantalla con lo que hace falta saber.
static void BoundedLine(NVGcontext* vg,const Vec4& r,float size,const NVGcolor& colour,const std::string& text,bool right);
// Ícono dentro de un círculo del tema (Inicio en tablero).
static void IconoCirculo(NVGcontext* vg,view::MenuIcon ic,float x,float y,float d){
    nvgBeginPath(vg);nvgCircle(vg,x+d/2,y+d/2,d/2);nvgFillColor(vg,violet::Circle());nvgFill(vg);
    const float s=d*0.6f;MenuIcon(vg,ic,x+(d-s)/2,y+(d-s)/2,s,violet::CircleOn());
}
// Título de tarjeta en la negrita de OQB.
static void TituloTarjeta(NVGcontext* vg,const Vec4& r,float size,const NVGcolor& c,const std::string& t){
    nvgSave(vg);violet::Negrita(vg);BoundedLine(vg,r,size,c,t,false);nvgRestore(vg);
}
static constexpr const char* kGuiaVista="sdmc:/config/nexusmanager/guia-vista";
class PantallaBienvenida final : public Widget {
public:
    PantallaBienvenida(){
        SetPos(0,0,1280,720);
        SetAction(Button::A,Action{[this]{Cerrar();}});
        SetAction(Button::B,Action{[this]{Cerrar();}});
    }
    auto Draw(NVGcontext* vg,Theme* theme)->void override{
        gfx::drawRect(vg,0,0,1280,720,violet::Background());
        violet::Logo(vg,50,22,58);
        const auto fg=violet::Text(),muted=violet::Lilac();
        violet::Title(vg,54,112,34,fg,TR("TUS JUEGOS,"));
        violet::Title(vg,54+violet::TitleWidth(vg,34,TR("TUS JUEGOS, ")),112,34,violet::Accent(),TR("TAMBIÉN EN EL USB"));
        gfx::drawText(vg,54,160,19,muted,TR("Nexus hace dos cosas. Las dos están en Inicio:"));
        struct Paso{view::MenuIcon icono;const char* titulo;const char* texto;const char* etiqueta;NVGcolor color;};
        const Paso pasos[]={
            {view::MenuIcon::Sd,TR("Pasar juegos al USB"),TR("¿Se llena la SD? Pasa juegos al USB. Se copian, se comprueban y recién ahí se quitan de la SD."),TR("Libera la SD"),violet::Accent()},
            {view::MenuIcon::Usb,TR("NSP y XCI desde USB"),TR("Copia tus NSP o XCI al USB desde la PC y agrégalos al HOME. Se juegan sin necesidad de instalarlos."),"Direct Play",violet::Accent()},
            {view::MenuIcon::Usb,TR("Deja el USB conectado"),TR("Lo que está en el USB abre solo con el USB puesto. Si un juego no abre, revisa primero eso."),TR("Importante"),violet::Gold()},
        };
        const float w=(1172-2*16)/3.0f;
        for(int i=0;i<3;++i){
            const float x=54+i*(w+16),y=200;
            violet::Card(vg,{x,y,w,330},false);
            IconoCirculo(vg,pasos[i].icono,x+24,y+24,52);
            violet::Pill(vg,x+w-20,y+50,pasos[i].etiqueta,pasos[i].color);
            TituloTarjeta(vg,{x+24,y+96,w-48,36},22,fg,pasos[i].titulo);
            nvgSave(vg);nvgTextLineHeight(vg,1.35f);
            gfx::drawTextBox(vg,x+24,y+146,18,w-48,muted,pasos[i].texto);
            nvgRestore(vg);
        }
        gfx::drawText(vg,640,556,16,muted,TR("Puedes volver a verla en Ayuda y opciones › Ayuda."),NVG_ALIGN_CENTER|NVG_ALIGN_TOP);
        const auto a=std::string(gfx::getButton(Button::A))+"  "+TR("Empezar");
        nexusdialog::Button(vg,{490,596,300,56},a.c_str(),true);
        Widget::Draw(vg,theme);
    }
private:
    void Cerrar(){
        if(FILE* f=std::fopen(kGuiaVista,"wb")){std::fputs("1\n",f);std::fclose(f);}
        SetPop();
    }
};
// Espera de la revisión de la SD: la misma barra que la tarjeta, con cuántos juegos
// lleva. B vuelve a Inicio (la revisión sigue sola); al terminar se abre la lista.
class PantallaEspera final : public Widget {
public:
    using Avance=std::function<void(u32&,u32&)>;
    PantallaEspera(Avance avance,std::function<bool()> listo,std::function<void()> al_terminar)
    :m_avance(std::move(avance)),m_listo(std::move(listo)),m_fin(std::move(al_terminar)){
        SetPos(0,0,1280,720);
        SetAction(Button::B,Action{TR("Volver"),[this]{SetPop();}});
    }
    void Update(Controller* c,TouchInfo* t) override{
        Widget::Update(c,t);
        if(!m_hecho&&m_listo()){m_hecho=true;SetPop();if(m_fin)m_fin();}
    }
    auto Draw(NVGcontext* vg,Theme* theme)->void override{
        gfx::drawRect(vg,0,0,1280,720,violet::Background());
        violet::Logo(vg,50,22,58);
        const auto fg=violet::Text(),muted=violet::Lilac();
        MenuIcon(vg,view::MenuIcon::Sd,54,120,52,violet::AccentStrong());
        violet::TitleText(vg,124,132,30,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,TR("Pasar juegos al USB"));
        violet::Card(vg,{54,210,1172,230},false);
        BoundedLine(vg,{84,240,1112,34},26,fg,TR("Revisando qué juegos conviene mover…"),false);
        u32 h=0,n=0;m_avance(h,n);
        const float bx=84,bw=1112,by=300;
        violet::Shape(vg,{bx,by,bw,12},6);nvgFillColor(vg,violet::Track());nvgFill(vg);
        if(n){
            violet::Shape(vg,{bx,by,std::max(12.f,bw*std::clamp(float(h)/float(n),0.f,1.f)),12},6);nvgFillColor(vg,violet::Accent());nvgFill(vg);
            char t[64];std::snprintf(t,sizeof(t),TR("%u de %u juegos de la SD"),unsigned(std::min(h+1,n)),unsigned(n));
            BoundedLine(vg,{bx,by+26,bw,28},20,fg,t,false);
        }else{
            const float k=float((armGetSystemTick()/(armGetSystemTickFreq()/1000))%1600)/1600.f;
            const float seg=bw*0.25f,px=bx+(bw-seg)*(k<0.5f?k*2:2-k*2);
            violet::Shape(vg,{px,by,seg,12},6);nvgFillColor(vg,violet::Accent());nvgFill(vg);
            BoundedLine(vg,{bx,by+26,bw,28},20,fg,TR("Buscando los juegos de la SD…"),false);
        }
        BoundedLine(vg,{bx,by+66,bw,24},16,muted,TR("Solo se lee; todavía no se mueve nada. Cuando termine, se abre la lista sola."),false);
        gfx::drawText(vg,640,480,17,muted,TR("Si vuelves, la revisión sigue y la tarjeta de Inicio muestra su avance."),NVG_ALIGN_CENTER|NVG_ALIGN_TOP);
        Widget::Draw(vg,theme);
    }
private:
    Avance m_avance;std::function<bool()> m_listo;std::function<void()> m_fin;bool m_hecho{};
};
static std::string StorageLabel(const nexusapp::Game& game) {
    if(!game.homebrew_path.empty())return "USB app";
    if(!game.location_checked)return "Check storage with A";
    std::string label;
    const char* names[]={"SD","Internal","USB"};
    for(size_t i=0;i<3;++i)if(game.bytes[i]){if(!label.empty())label+=" + ";label+=names[i];}
    if(!game.forwarder_path.empty())return game.usb_forwarder?"USB port shortcut":"SD port shortcut";
    return label.empty()?"Unavailable":label;
}
// «Nexus Bacán 1.0.0» (sin el commit que trae APP_DISPLAY_VERSION).
static std::string VersionBacan(){const std::string v=APP_DISPLAY_VERSION;return "Nexus Bacán "+v.substr(0,v.find(' '));}
// Juegos de Ounce2NX: se instalan como NSP y cada uno usa la carpeta
// /switch/Ounce2NX/games/<juego>, cuyo game.ini dice su title_id.
static std::map<u64,std::string> g_ounce_carpeta;
// Se lee una vez; la revisión de la SD (otro hilo) también la consulta.
static const std::set<u64>& JuegosOunce(){
    static const std::set<u64> todos=[]{
    std::set<u64> ids;
    const std::string base="sdmc:/switch/Ounce2NX/games";
    if(DIR* d=opendir(base.c_str())){
        while(auto* e=readdir(d)){
            const std::string n=e->d_name;if(n=="."||n=="..")continue;
            if(FILE* f=std::fopen((base+"/"+n+"/game.ini").c_str(),"r")){
                char l[160];
                while(std::fgets(l,sizeof(l),f)){
                    const char* p=l;while(*p==' '||*p=='\t')++p;
                    if(std::strncmp(p,"title_id",8))continue;
                    if(const char* q=std::strchr(p,'=')){const u64 id=std::strtoull(q+1,nullptr,0);if(id){ids.insert(id);g_ounce_carpeta[id]="/switch/Ounce2NX/games/"+n;}}
                    break;
                }
                std::fclose(f);
            }
        }
        closedir(d);
    }
    return ids;
    }();
    return todos;
}
// Lo que pesa la carpeta de datos de un juego de Ounce2NX (se mide una vez).
static u64 PesoOunce(u64 id){
    // Lo piden la pantalla y la revisión de la SD (otro hilo).
    static std::map<u64,u64> cache;static Mutex m{};
    mutexLock(&m);ON_SCOPE_EXIT(mutexUnlock(&m));
    if(const auto it=cache.find(id);it!=cache.end())return it->second;
    u64 total=0;JuegosOunce();
    const auto c=g_ounce_carpeta.find(id);
    FsFileSystem* fs=fsdevGetDeviceFileSystem("sdmc");
    if(c!=g_ounce_carpeta.end()&&fs){
        std::vector<std::string> pend{c->second};std::vector<FsDirectoryEntry> lote(128);
        while(!pend.empty()){
            const auto dir=std::move(pend.back());pend.pop_back();
            char ruta[FS_MAX_PATH]{};std::snprintf(ruta,sizeof(ruta),"%s",dir.c_str());
            FsDir d{};if(R_FAILED(fsFsOpenDirectory(fs,ruta,FsDirOpenMode_ReadDirs|FsDirOpenMode_ReadFiles,&d)))continue;
            s64 n=0;
            while(R_SUCCEEDED(fsDirRead(&d,&n,lote.size(),lote.data()))&&n>0)
                for(s64 k=0;k<n;++k){if(lote[k].type==FsDirEntryType_Dir)pend.push_back(dir+"/"+lote[k].name);else total+=u64(std::max<s64>(0,lote[k].file_size));}
            fsDirClose(&d);
        }
    }
    cache[id]=total;return total;
}
static bool Protegido(const nexusapp::Game& game,std::string* motivo=nullptr){
    if(game.forwarder_path.empty()||game.usb_forwarder)return false;
    std::string m;const bool p=nexusapp::PortProtegido(game.forwarder_path,m);
    if(motivo)*motivo=m;return p;
}
// Los juegos tienen ID 0100...; los ports y apps empaquetados como juego suelen
// usar otros (05...). Desde el USB Atmosphère solo resuelve el ícono y el
// programa de IDs de juego: con otro ID el menú HOME se queda cargando.
using nexusapp::PrepararAlMover;using nexusapp::FijarPrepararAlMover;
static bool IdDeJuego(u64 id){
    // Juegos (01...) y ports o forwarders empaquetados como juego (05...): desde
    // Atmosphère 3daca208d el USB acepta los dos (Scarface abrió así, 13-nov-2026).
    return (id>=0x0100000000010000ULL&&id<=0x01FFFFFFFFFFFFFFULL)||(id>>56)==0x05;
}
static bool NoVaAlUsb(const nexusapp::Game& game){
    return game.forwarder_path.empty()&&game.homebrew_path.empty()&&!IdDeJuego(game.id)&&!game.bytes[static_cast<size_t>(Target::Usb)];
}
static std::string PrimaryLabel(const nexusapp::Game& game) {
    if(!game.homebrew_path.empty())return "App options";
    if(Protegido(game)||NoVaAlUsb(game))return TR("Se queda en la SD");
    if(game.faltan)return TR("Faltan archivos");
    // Mismos nombres en todo Nexus: «Pasar al USB» y «Pasar a la SD».
    if(!game.forwarder_path.empty())return game.usb_forwarder?TR("Pasar el port a la SD"):TR("Pasar el port al USB");
    const auto route=view::PrimaryRoute(game.bytes,game.location_checked);
    if(!route.available)return TR("Mover juego");
    return route.destination==Target::Usb?TR("Pasar al USB"):route.destination==Target::Sd?TR("Pasar a la SD"):TR("Pasar a la consola");
}
static void Text(NVGcontext* vg,float x,float y,float size,int align,const NVGcolor& colour,const char* str){
    gfx::drawText(vg,x,y,size,colour,str,align);
}
template<class Measure>
static std::string FitLineText(std::string_view text,float width,Measure measure){
    if(width<=0||text.empty())return {};
    if(measure(text)<=width)return std::string(text);
    constexpr std::string_view suffix="...";
    if(measure(suffix)>width)return {};
    // Search complete UTF-8 character boundaries, never cut inside a glyph.
    std::vector<size_t> ends{0};
    for(size_t i=1;i<=text.size();++i)if(i==text.size()||(static_cast<unsigned char>(text[i])&0xc0)!=0x80)ends.push_back(i);
    size_t first=0,last=ends.size()-1;
    while(first<last){const auto middle=(first+last+1)/2;const auto value=std::string(text.substr(0,ends[middle]))+std::string(suffix);
        if(measure(value)<=width)first=middle;else last=middle-1;}
    return std::string(text.substr(0,ends[first]))+std::string(suffix);
}
static void BoundedLine(NVGcontext* vg,const Vec4& r,float size,const NVGcolor& colour,const std::string& text,bool right=false){
    if(r.w<=0||r.h<=0)return;
    nvgSave(vg);nvgFontSize(vg,size);nvgTextAlign(vg,NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);
    const auto fitted=FitLineText(text,r.w,[&](std::string_view value){return nvgTextBounds(vg,0,0,value.data(),value.data()+value.size(),nullptr);});
    nvgIntersectScissor(vg,r.x,r.y,r.w,r.h);
    Text(vg,right?r.x+r.w:r.x,r.y+r.h/2,size,(right?NVG_ALIGN_RIGHT:NVG_ALIGN_LEFT)|NVG_ALIGN_MIDDLE,colour,fitted.c_str());
    nvgRestore(vg);
}
Menu::Menu(u32 flags):MenuBase("Nexus Manager",flags) {
    mutexInit(&det_mutex);
    sphaira::insignia::Precargar();
    SetTitleSubHeading(VersionBacan());
    CargarCierres();
    SetAction(Button::A,Action{"Open",[this]{Activate();}});
    SetAction(Button::B,Action{"Back",[this]{Back();}});
    SetAction(Button::X,Action{"Refresh",[this]{Refresh();}});
    SetAction(Button::SELECT,Action{"Help & options",[this]{Updates();}});
    SetAction(Button::LEFT,Action{[this]{if(page==Page::Installed)selected=selected>=view::PageSize?selected-view::PageSize:0;else if(page==Page::Home){panel_sel=-1;selected=view::HomeMove(selected,-1,0);}else if(selected)--selected;}});
    SetAction(Button::RIGHT,Action{[this]{if(page==Page::Home){panel_sel=-1;selected=view::HomeMove(selected,1,0);}else if(Count())selected=std::min(selected+(page==Page::Installed?view::PageSize:1),Count()-1);}});
    SetAction(Button::UP,Action{[this]{if(page==Page::Installed)selected=view::Vertical(selected,Count(),false);else if(page==Page::Home){panel_sel=-1;selected=view::HomeMove(selected,0,-1);}else if(page==Page::More)selected=view::MoreVertical(selected,false);else if(selected)--selected;}});
    SetAction(Button::DOWN,Action{[this]{if(page==Page::Installed)selected=view::Vertical(selected,Count(),true);else if(page==Page::Home){panel_sel=-1;selected=view::HomeMove(selected,0,1);}else if(page==Page::More)selected=view::MoreVertical(selected,true);else if(selected+1<Count())++selected;}});
    // «Un USB, varias consolas»: las pantallas de Juegos del USB y Llevar a otra
    // consola preguntan por los ports, que este menú conoce.
    nexusapp::g_ports_usb=[this]{AgregarPortsDelUsb();};
    nexusapp::g_ports_en_usb=[this]{
        std::vector<std::string> out;
        for(const auto& g:games)if(g.usb_forwarder){auto n=g.name;if(n.ends_with(" (USB)"))n.resize(n.size()-6);out.push_back(n);}
        return out;
    };
}
Menu::~Menu(){
    nexusapp::g_ports_usb=nullptr;nexusapp::g_ports_en_usb=nullptr;
    DetenerDetalles();
    for(const auto& [id,img]:sug_iconos)if(img>0)nvgDeleteImage(App::GetVg(),img);
    nexusapp::StopUsbLibraryStartupCheck();
    nexus::updates::StopStartupCheck();
    // Shutdown watchdog may close the whole process if this read never returns;
    // never abandon a worker that still owns this job/buffer.
    if(icon_thread_started){threadWaitForExit(&icon_thread);threadClose(&icon_thread);}
    for(const auto& [id,image]:icons)nvgDeleteImage(App::GetVg(),image);
    if(title_service_ready)title::Exit();
}
void Menu::ReadIconWorker(void* arg){
    auto& job=*static_cast<IconJob*>(arg);
    job.result=nexusapp::ReadHomebrewIcon(job.game,job.bytes);
    job.done.store(true);
}
void Menu::QueueIcon(const nexusapp::Game& game){
    if(icon_job || icon_checked.contains(game.CacheKey()))return;
    icon_checked.insert(game.CacheKey());
    icon_job=std::make_unique<IconJob>();icon_job->game=game;icon_job->started=armGetSystemTick();
    const auto rc=utils::CreateThread(&icon_thread,ReadIconWorker,icon_job.get(),64*1024);
    if(R_FAILED(rc)){icon_job.reset();return;}
    if(R_FAILED(threadStart(&icon_thread))){threadClose(&icon_thread);icon_job.reset();return;}
    icon_thread_started=true;
}
void Menu::PollIcon(){
    if(!icon_job)return;
    if(!icon_job->done.load()){
        if(!icon_job->warned && armGetSystemTick()-icon_job->started>=armNsToTicks(15ULL*1000*1000*1000)){
            icon_job->warned=true;App::Notify("USB icon read is busy. You can still use Back; keep the drive connected.");
        }
        return;
    }
    threadWaitForExit(&icon_thread);threadClose(&icon_thread);icon_thread_started=false;
    const auto key=icon_job->game.CacheKey();
    // A refreshed library or changed page must not receive a stale icon.
    if(page==Page::Installed && icon_checked.contains(key) && !icons.contains(key) && R_SUCCEEDED(icon_job->result)){
        auto img=ImageLoadIcon(icon_job->bytes);
        if(!img.data.empty()){
            if(img.w!=256 || img.h!=256)img=ImageResize(img.data,img.w,img.h,256,256);
            sphaira::insignia::Aplicar(img.data.data(),img.data.size(),256);
            const auto handle=nvgCreateImageRGBA(App::GetVg(),img.w,img.h,0,img.data.data());
            if(handle>0)icons[key]=handle;
        }
    }
    icon_job.reset();
}
size_t Menu::Count() const {
    if(page==Page::Mods)return mods.size();
    if(page==Page::ModFolders)return files.size();
    if(page==Page::Queue)return packages.Entries().size();
    if(page==Page::Results)return batch_result?batch_result->items.size():0;
    return page==Page::Home?view::HomeCount:page==Page::More?view::MoreCount:page==Page::Installed?vista.size():(page==Page::Files || page==Page::Homebrew)?files.size():placeholders.size();
}
void Menu::DetWorker(void* arg){
    auto* m=static_cast<Menu*>(arg);
    for(const auto id:m->det_ids){
        if(m->det_stop)break;
        // Igual que el lector de espacio: nada mientras la consola duerme o hay un traspaso.
        while(!m->det_stop && !nexus::lifecycle::CanPoll())svcSleepThread(200'000'000ULL);
        if(m->det_stop)break;
        nexusapp::Game g;
        if(R_SUCCEEDED(nexusapp::InspectGameQuiet(id,g))){
            mutexLock(&m->det_mutex);m->det_out.push_back(std::move(g));mutexUnlock(&m->det_mutex);
        }
        ++m->det_hechos;
    }
}
void Menu::IniciarDetalles(){
    DetenerDetalles();
    det_ids.clear();
    // Primero la página que se ve, después el resto.
    const auto agregar=[&](const nexusapp::Game& g){
        if(!g.homebrew_path.empty()||!g.id||det_cache.contains(g.id))return;
        if(std::find(det_ids.begin(),det_ids.end(),g.id)==det_ids.end())det_ids.push_back(g.id);
    };
    const auto inicio=view::PageStart(selected);
    for(size_t i=inicio;i<std::min(vista.size(),inicio+view::PageSize);++i)if(vista[i]!=kVarios)agregar(games[vista[i]]);
    for(const auto& g:games)agregar(g);
    if(det_ids.empty()){det_completo=true;return;}
    det_hechos=0;det_stop=false;
    if(R_FAILED(utils::CreateThread(&det_thread,DetWorker,this)))return;
    if(R_FAILED(threadStart(&det_thread))){threadClose(&det_thread);return;}
    det_running=true;
}
void Menu::DetenerDetalles(){
    DetenerSugerencia();
    if(!det_running)return;
    det_stop=true;
    threadWaitForExit(&det_thread);threadClose(&det_thread);
    det_running=false;
    RecogerDetalles();
}
// ---- Nexus Bacán, Inicio: sugerencia de qué juegos mover al USB ----
// Reglas (maqueta «Inicio que te dice qué hacer», 13-nov-2026): aparece con la SD
// bajo el 15 % libre y el USB conectado; propone los juegos más pesados de la SD
// que no se abrieron en 2 semanas, nunca el que está abierto, máximo 3 y solo
// los justos para volver a pasar el 25 %; lo que se desmarca no vuelve a salir.
static constexpr const char* kNoSugerir="sdmc:/config/nexusmanager/no-sugerir.txt";
// Última revisión de la SD: el Inicio propone al abrir y la revisión nueva la reemplaza al terminar.
static constexpr const char* kRevisionSd="sdmc:/config/nexusmanager/revision-sd.txt";
// Archivos y carpetas del USB ya agregados al HOME con Direct Play (rutas en minúsculas).
static constexpr const char* kDirectPlayAgregados="sdmc:/config/nexusmanager/directplay-agregados.txt";
static constexpr const char* kDirectPlayJuegos="sdmc:/config/nexusmanager/directplay-juegos.txt";
static std::string NombreLimpio(const std::string& n,bool archivo);
static std::set<u64> IdsEnConsola(){
    std::set<u64> ids;
    if(R_FAILED(nsInitialize()))return ids;
    std::array<NsApplicationRecord,64> rec{};s32 off=0,n=0;
    do{if(R_FAILED(nsListApplicationRecord(rec.data(),rec.size(),off,&n))||n<0)break;
        for(s32 i=0;i<n;++i)ids.insert(rec[i].application_id);off+=n;}while(n==s32(rec.size())&&off<16384);
    nsExit();return ids;
}
// Un juego de menos de 1 GB casi no libera nada: no se propone (sí se puede marcar).
static constexpr u64 kMinimoSugerido=1024ULL*1024*1024;
// Qué juegos están en la SD, cuánto ocupan y cuándo se abrieron. Se usa en
// segundo plano (Inicio) y con barra de progreso (Tus juegos › Mover varios).
void Menu::RevisarSd(const std::atomic_bool& stop,std::vector<SugJuego>& out,bool& registro_ok,ProgressBox* p,std::atomic<u32>* hechos,std::atomic<u32>* total){
    out.clear();registro_ok=false;
    std::vector<u64> ids;
    if(R_SUCCEEDED(nsInitialize())){
        std::array<NsApplicationRecord,64> rec{};s32 off=0,n=0;
        do{
            if(R_FAILED(nsListApplicationRecord(rec.data(),rec.size(),off,&n))||n<0)break;
            for(s32 i=0;i<n;++i){const u64 id=rec[i].application_id;
                // Juegos (01) y ports instalados como juego (05); los accesos y el homebrew se descartan abajo.
                if(((id>>56)!=0x01&&(id>>56)!=0x05)||std::find(ids.begin(),ids.end(),id)!=ids.end())continue;
                // Rápido: solo se revisa a fondo lo que tiene algo registrado en la SD
                // (lo del USB también figura así; lo de la consola sola, no).
                std::array<NsApplicationContentMetaStatus,16> st{};s32 k=0;bool sd=true;
                if(R_SUCCEEDED(nsListApplicationContentMetaStatus(id,0,st.data(),st.size(),&k))&&k>0&&k<=s32(st.size())){
                    sd=false;for(s32 j=0;j<k;++j)sd|=st[j].storageID==NcmStorageId_SdCard;
                }
                // Los accesos de ports (05) suelen ir en la consola, pero su carpeta está en la SD.
                if(sd||(id>>56)==0x05)ids.push_back(id);
            }
            off+=n;
        }while(n==s32(rec.size())&&!stop&&off<16384);
        nsExit();
    }
    if(total)*total=u32(ids.size());
    // Dos accesos a la misma carpeta (p. ej. campaña y multijugador): ninguno se
    // propone, porque mover uno dejaría al otro apuntando a la SD.
    std::map<std::string,int> carpetas_port;std::map<u64,std::vector<std::string>> port_carpetas;
    for(size_t i=0;i<ids.size();++i){
        if(stop||(p&&p->ShouldExit()))break;
        if(p){p->UpdateTransfer(i,ids.size());}
        if(hechos)*hechos=u32(i);
        // Igual que la revisión de Tus juegos: nada mientras la consola duerme o hay un traspaso.
        while(!stop&&!nexus::lifecycle::CanPoll())svcSleepThread(200'000'000ULL);
        if(stop)break;
        nexusapp::Game g;
        if(R_FAILED(nexusapp::InspectGameQuiet(ids[i],g))||!g.homebrew_path.empty())continue;
        // Ports: su acceso pesa nada; lo que cuenta es su carpeta en la SD.
        if(!g.forwarder_path.empty()){
            u64 b=0;std::vector<std::string> cs;if(!nexusapp::PortEnSdBytes(g,stop,b,&cs))continue;
            for(const auto& c:cs)++carpetas_port[nexus::files::Fold(c)];
            SugJuego j;j.id=ids[i];j.sd=b;j.port=true;out.push_back(j);port_carpetas[ids[i]]=std::move(cs);continue;
        }
        // Ounce2NX: se muestra como port con lo que pesa su carpeta, pero no se
        // propone ni se puede marcar: su programa solo lee de la SD.
        if(JuegosOunce().contains(ids[i])){
            if(!g.faltan){SugJuego j;j.id=ids[i];j.sd=g.bytes[size_t(Target::Sd)]+PesoOunce(ids[i]);j.port=true;if(j.sd)out.push_back(j);}
            continue;
        }
        if(g.faltan)continue;
        SugJuego j;j.id=ids[i];j.sd=g.bytes[size_t(Target::Sd)];
        j.fuera=g.bytes[size_t(Target::Internal)]||g.bytes[size_t(Target::Usb)]||g.usb_sin_conectar;
        if(j.sd)out.push_back(j);
    }
    std::erase_if(out,[&](const SugJuego& j){
        if(!j.port)return false;
        for(const auto& c:port_carpetas[j.id])if(carpetas_port[nexus::files::Fold(c)]>1)return true;
        return false;});
    // Cuándo se abrió cada uno, del registro de juego de la consola.
    if(!stop&&!out.empty()&&R_SUCCEEDED(pdmqryInitialize())){
        bool alguno=false;
        for(size_t i=0;i<out.size();i+=32){
            const size_t k=std::min<size_t>(32,out.size()-i);
            u64 q[32]{};PdmLastPlayTime t[32]{};s32 total=0;
            for(size_t j=0;j<k;++j)q[j]=out[i+j].id;
            if(R_FAILED(pdmqryQueryLastPlayTime(true,t,q,s32(k),&total)))continue;
            alguno=true;
            for(s32 j=0;j<total&&j<s32(k);++j)
                for(auto& o:out)if(o.id==t[j].application_id&&t[j].flag){o.minutos=t[j].last_played_minutes;o.minutos_ok=true;}
        }
        pdmqryExit();
        registro_ok=alguno;
    }
}
void Menu::SugWorker(void* arg){
    auto* m=static_cast<Menu*>(arg);
    {   // Primero el USB (es rápido): decide qué tarjeta va grande en Inicio.
        std::vector<DpUnidad> dp;u64 gen=0;size_t paq=0;bool ok=false;
        std::vector<DpEnUsb> en_usb;size_t ocultos=0;
        EscanearUsb(m->sug_stop,m->dp_agregados_hilo,dp,gen,paq,ok,&en_usb,&ocultos);
        std::set<u64> fuera;
        if(ok)for(const u64 id:m->dp_ids_hilo){
            if(m->sug_stop)break;
            nexusapp::Game g;if(R_SUCCEEDED(nexusapp::InspectGameQuiet(id,g))&&g.EnOtroUsb())fuera.insert(id);
        }
        // Los que no están instalados primero, después por nombre.
        std::stable_sort(en_usb.begin(),en_usb.end(),[](const DpEnUsb& a,const DpEnUsb& b){return a.instalado!=b.instalado?!a.instalado:nexus::files::Fold(a.nombre)<nexus::files::Fold(b.nombre);});
        // Una sola vez: lo agregado antes de guardar los IDs se reconoce por el nombre.
        std::set<u64> juegos;
        if(!m->dp_juegos_archivo&&!m->dp_agregados_hilo.empty()&&!m->sug_stop&&R_SUCCEEDED(nsInitialize())){
            const auto simple=[](std::string t){std::string o;for(char c:t){if(c>='A'&&c<='Z')c+=32;if((c>='a'&&c<='z')||(c>='0'&&c<='9'))o+=c;}return o;};
            std::vector<std::string> nombres;
            for(const auto& a:m->dp_agregados_hilo){const auto n=a.substr(a.find_last_of('/')+1);nombres.push_back(simple(NombreLimpio(n,n.find('.')!=n.npos)));}
            auto data=std::make_unique<NsApplicationControlData>();
            for(const u64 id:IdsEnConsola()){
                if(m->sug_stop)break;
                if((id>>56)!=1)continue;
                u64 size=0;
                if(R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage,id,data.get(),sizeof(*data),&size)))continue;
                NacpLanguageEntry* e=nullptr;if(R_FAILED(nacpGetLanguageEntry(&data->nacp,&e))||!e)continue;
                const auto t=simple(e->name);if(t.size()<4)continue;
                for(const auto& n:nombres)if(n.size()>=4&&(n==t||n.starts_with(t)||t.starts_with(n))){juegos.insert(id);break;}
            }
            nsExit();
        }
        // Los últimos jugados, para el panel de Tus juegos (rápido: solo el registro de juego).
        std::vector<std::pair<u64,u32>> jugados;
        if(!m->sug_stop&&R_SUCCEEDED(pdmqryInitialize())){
            std::vector<u64> ids;for(const u64 id:IdsEnConsola())if((id>>56)==0x01)ids.push_back(id);
            m->juegos_consola_out=ids.size();
            for(size_t i=0;i<ids.size()&&!m->sug_stop;i+=32){
                const size_t k=std::min<size_t>(32,ids.size()-i);
                PdmLastPlayTime t[32]{};s32 total=0;
                if(R_FAILED(pdmqryQueryLastPlayTime(true,t,ids.data()+i,s32(k),&total)))continue;
                for(s32 j=0;j<total&&j<s32(k);++j)if(t[j].flag)jugados.push_back({t[j].application_id,t[j].last_played_minutes});
            }
            pdmqryExit();
            std::sort(jugados.begin(),jugados.end(),[](const auto& a,const auto& b){return a.second<b.second;});
            // Solo juegos: fuera Nexus mismo y los accesos a apps (Bacán Shop, el Updater…).
            std::vector<std::pair<u64,u32>> solo;
            for(size_t i=0;i<jugados.size()&&solo.size()<4&&i<16&&!m->sug_stop;++i){
                const u64 id=jugados[i].first;
                if(id==m->sug_jugando)continue;
                nexusapp::Game g;
                if(R_SUCCEEDED(nexusapp::InspectGameQuiet(id,g))&&(!g.forwarder_path.empty()||!g.homebrew_path.empty()))continue;
                solo.push_back(jugados[i]);
            }
            jugados=std::move(solo);
        }
        // Instalaciones que quedaron a medias (SD, consola y USB) y qué hay en cada carpeta reciente.
        size_t medias=0;u64 medias_bytes=0;
        for(auto t:{Target::Sd,Target::Internal,Target::Usb}){
            if(m->sug_stop||(t==Target::Usb&&!ok))continue;
            std::vector<nexusapp::Placeholder> v;
            if(R_SUCCEEDED(nexusapp::ScanPlaceholders(nullptr,t,v)))for(const auto& x:v){++medias;medias_bytes+=u64(std::max<s64>(0,x.size));}
        }
        std::map<std::string,std::string> info;
        for(const auto& c:nexus::recientes::Cargar()){
            if(m->sug_stop||(c.usb&&!ok))continue;
            std::vector<nexusapp::Item> items;u64 g2=0;
            if(R_FAILED(nexusapp::ListFiles(c.usb,c.path,items,g2)))continue;
            size_t juegos=0,carpetas=0,archivos=0;
            for(const auto& e:items){
                if(e.name.starts_with('.'))continue;
                if(e.directory){++carpetas;continue;}
                ++archivos;
                if(nexus::batch::ValidEntry({e.name,e.path,e.size}))++juegos;
            }
            char t[64];
            if(juegos)std::snprintf(t,sizeof(t),juegos==1?TR("1 juego"):TR("%zu juegos"),juegos);
            else if(archivos)std::snprintf(t,sizeof(t),archivos==1?TR("1 archivo"):TR("%zu archivos"),archivos);
            else if(carpetas)std::snprintf(t,sizeof(t),carpetas==1?TR("1 carpeta"):TR("%zu carpetas"),carpetas);
            else std::snprintf(t,sizeof(t),"%s",TR("vacía"));
            info[std::string(c.usb?"U":"S")+c.path]=t;
        }
        mutexLock(&m->sug_mutex);m->medias_n_out=medias;m->medias_b_out=medias_bytes;m->ocultos_n_out=ocultos;m->carpetas_info_out=std::move(info);
        m->jugados_out=std::move(jugados);m->dp_juegos_out=std::move(juegos);m->dp_out=std::move(dp);m->dp_gen_out=gen;m->dp_paquetes_out=paq;m->dp_ok_out=ok;m->dp_fuera_out=std::move(fuera);m->dp_usb_out=std::move(en_usb);mutexUnlock(&m->sug_mutex);
        if(!m->sug_stop)m->dp_listo_hilo=true;
    }
    std::vector<SugJuego> out;bool registro=false;
    RevisarSd(m->sug_stop,out,registro,nullptr,&m->sug_hechos,&m->sug_total);
    m->sug_pdm_ok=registro;
    mutexLock(&m->sug_mutex);m->sug_out=std::move(out);mutexUnlock(&m->sug_mutex);
    if(!m->sug_stop)m->sug_listo_hilo=true;
}
void Menu::IniciarSugerencia(){
    if(sug_running)return;
    if(!sug_cargado){
        sug_cargado=true;
        if(FILE* f=std::fopen(kNoSugerir,"rb")){
            char l[48];while(std::fgets(l,sizeof(l),f)){const u64 id=std::strtoull(l,nullptr,16);if(id)sug_rechazados.insert(id);}
            std::fclose(f);
        }
        // Si Nexus se abrió encima de un juego (R al abrirlo), ese es el que se está jugando.
        u64 pid=0;if(R_SUCCEEDED(svcGetInfo(&pid,InfoType_ProgramId,CUR_PROCESS_HANDLE,0)))sug_jugando=pid;
        if(!sug_listo)if(FILE* f=std::fopen(kRevisionSd,"rb")){
            char l[96];std::vector<SugJuego> v;
            while(std::fgets(l,sizeof(l),f)){
                SugJuego j;unsigned long long id=0,sd=0;unsigned fuera=0,min=0,ok=0;
                if(std::sscanf(l,"%llx %llu %u %u %u",&id,&sd,&fuera,&min,&ok)==5&&id){j.id=id;j.sd=sd;j.fuera=fuera;j.minutos=min;j.minutos_ok=ok;v.push_back(j);}
            }
            std::fclose(f);
            if(!v.empty()){sug_juegos=std::move(v);sug_listo=true;}
        }
        if(FILE* f=std::fopen(kDirectPlayJuegos,"rb")){
            dp_juegos_archivo=true;
            char l[320];while(std::fgets(l,sizeof(l),f)){char* fin=nullptr;const u64 id=std::strtoull(l,&fin,16);if(!id)continue;dp_juegos.insert(id);
                char k[8]{};if(fin&&std::sscanf(fin," %7[^ \t\r\n]",k)==1)dp_tipo[id]=k;
                // Desde 1.5.0 la línea trae también el nombre, tras un tabulador.
                if(const char* t=std::strchr(l,'\t')){std::string n(t+1);while(!n.empty()&&(n.back()=='\n'||n.back()=='\r'))n.pop_back();if(!n.empty())dp_nombre[id]=n;}}
            std::fclose(f);
        }
        if(FILE* f=std::fopen(kDirectPlayAgregados,"rb")){
            char l[300];
            while(std::fgets(l,sizeof(l),f)){std::string t(l);while(!t.empty()&&(t.back()=='\n'||t.back()=='\r'))t.pop_back();if(!t.empty())dp_agregados.insert(t);}
            std::fclose(f);
        }
    }
    dp_agregados_hilo=dp_agregados;dp_ids_hilo.assign(dp_juegos.begin(),dp_juegos.end());dp_listo_hilo=false;
    sug_intentada=true;sug_stop=false;sug_listo_hilo=false;sug_hechos=0;sug_total=0;
    if(R_FAILED(utils::CreateThread(&sug_thread,SugWorker,this)))return;
    if(R_FAILED(threadStart(&sug_thread))){threadClose(&sug_thread);return;}
    sug_running=true;
}
void Menu::RecogerRevision(){
    if(!sug_running||!sug_listo_hilo)return;
    threadWaitForExit(&sug_thread);threadClose(&sug_thread);sug_running=false;
    mutexLock(&sug_mutex);sug_juegos=std::move(sug_out);mutexUnlock(&sug_mutex);
    sug_listo=true;
    GuardarRevisionSd();
    if(!title_service_ready&&R_SUCCEEDED(title::Init()))title_service_ready=true;
}
void Menu::GuardarRevisionSd() const{
    // Escribe a un temporal y lo cambia de nombre: un corte a mitad no deja el archivo roto.
    const std::string tmp=std::string(kRevisionSd)+".tmp";
    FILE* f=std::fopen(tmp.c_str(),"wb");if(!f)return;
    bool ok=true;
    for(const auto& j:sug_juegos)ok&=std::fprintf(f,"%016lX %lu %u %u %u\n",j.id,j.sd,unsigned(j.fuera),unsigned(j.minutos),unsigned(j.minutos_ok))>0;
    ok&=std::fclose(f)==0;
    if(!ok){std::remove(tmp.c_str());return;}
    std::remove(kRevisionSd);std::rename(tmp.c_str(),kRevisionSd);
}
void Menu::EsperarRevision(int orden){
    App::Push<PantallaEspera>([this](u32& h,u32& n){h=sug_hechos;n=sug_total;},
        [this]{return bool(sug_listo_hilo)||!sug_running;},
        [this,orden]{RecogerRevision();if(sug_listo)AbrirLiberar(orden);});
}
// Lo que dejó el hilo que mira el USB (los juegos de Direct Play, cuánto pesan y cuáles son de otro USB).
void Menu::RecogerDp(){
    dp_listo_hilo=false;
    mutexLock(&sug_mutex);
    if(!dp_juegos_out.empty()){auto j=std::move(dp_juegos_out);dp_juegos_out.clear();GuardarJuegosDp(j);}
    else if(!dp_juegos_archivo&&!dp_agregados.empty())GuardarJuegosDp({});
    jugados=std::move(jugados_out);jugados_out.clear();
    medias_n=medias_n_out;medias_b=medias_b_out;ocultos_n=ocultos_n_out;carpetas_info=std::move(carpetas_info_out);
    juegos_consola=juegos_consola_out;dp_fuera=std::move(dp_fuera_out);dp_fuera_out.clear();
    if(dp_ok_out){dp_nuevos=std::move(dp_out);dp_gen=dp_gen_out;dp_paquetes=dp_paquetes_out;dp_usb=std::move(dp_usb_out);}
    else{dp_nuevos.clear();dp_paquetes=0;dp_usb.clear();}
    mutexUnlock(&sug_mutex);
    dp_listo=true;actions_dirty=true;
    // Nombres y portadas desde ya: no esperan a que termine la revisión de la SD.
    if(!title_service_ready&&R_SUCCEEDED(title::Init()))title_service_ready=true;
}
void Menu::DetenerSugerencia(){
    if(!sug_running)return;
    sug_stop=true;
    threadWaitForExit(&sug_thread);threadClose(&sug_thread);
    sug_running=false;
    if(!sug_listo_hilo)sug_intentada=false;   // a medias: se vuelve a revisar al volver a Inicio
    else{mutexLock(&sug_mutex);sug_juegos=std::move(sug_out);mutexUnlock(&sug_mutex);sug_listo=true;}
}
Menu::Sugerencia Menu::CalcularSugerencia() const{
    Sugerencia s;const auto p=GetPolledData();
    if(!p.sd_valid||p.sd_total<=1){s.caso=-1;return s;}
    if(double(p.sd_free)/double(p.sd_total)>=0.15){s.caso=0;return s;}
    if(!sug_listo){s.caso=p.usb_state==1?3:2;return s;}
    std::vector<const SugJuego*> c;
    for(const auto& j:sug_juegos)
        if(j.sd>=kMinimoSugerido&&!j.fuera&&!JuegosOunce().contains(j.id)&&j.id!=sug_jugando&&!sug_rechazados.contains(j.id)&&(!j.minutos_ok||j.minutos>=14u*24*60))c.push_back(&j);
    std::sort(c.begin(),c.end(),[](const SugJuego* a,const SugJuego* b){return a->sd>b->sd;});
    for(const auto* j:c)s.candidatos.push_back(j->id);
    const double gb=1024.0*1024*1024;
    const double objetivo=0.25*double(p.sd_total)-double(p.sd_free);
    // Sin USB igual se proponen: los que más liberan, para pasarlos cuando lo conectes.
    if(p.usb_state!=1){
        s.caso=2;
        for(const auto* j:c){if(s.ids.size()>=3||double(s.bytes)>=objetivo)break;s.ids.push_back(j->id);s.bytes+=j->sd;}
        return s;
    }
    const double cabe=double(p.usb_free)-gb;   // 1 GB de margen en el USB
    for(const auto* j:c){
        if(s.ids.size()>=3||double(s.bytes)>=objetivo)break;
        if(double(s.bytes+j->sd)<=cabe){s.ids.push_back(j->id);s.bytes+=j->sd;}else s.por_usb=true;
    }
    if(s.ids.empty()){s.caso=c.empty()?4:5;return s;}
    s.caso=1;s.por_usb=s.por_usb&&double(s.bytes)<objetivo;
    return s;
}
std::string Menu::NombreSug(u64 id) const{
    if(title_service_ready)
        if(const auto* r=title::GetAsync(id);r&&r->status==title::NacpLoadStatus::Loaded&&r->lang.name[0])return r->lang.name;
    for(const auto& g:games)if(g.id==id&&!g.name.empty()&&g.name.size()!=16)return g.name;
    if(const auto it=dp_nombre.find(id);it!=dp_nombre.end())return it->second;
    if(dp_juegos.contains(id)){
        // Agregados antes de guardar nombres: si queda un solo archivo sin dueño, es este.
        const auto simple=[](const std::string& x){std::string o;for(char c:x){if(c>='A'&&c<='Z')c+=32;if((c>='a'&&c<='z')||(c>='0'&&c<='9'))o+=c;}return o;};
        std::vector<std::string> sueltos;size_t sin_nombre=0;
        std::vector<std::string> conocidos;
        for(const u64 o:dp_juegos){
            if(dp_nombre.contains(o)){conocidos.push_back(simple(dp_nombre.at(o)));continue;}
            std::string n;
            if(title_service_ready)if(const auto* r=title::GetAsync(o);r&&r->status==title::NacpLoadStatus::Loaded&&r->lang.name[0])n=r->lang.name;
            if(n.empty())++sin_nombre;else conocidos.push_back(simple(n));
        }
        for(const auto& a:dp_agregados){
            const auto hoja=a.substr(a.find_last_of('/')+1);
            if(hoja.find('.')==std::string::npos)continue;
            const auto limpio=NombreLimpio(hoja,true);const auto t=simple(limpio);
            if(t.size()<4)continue;
            bool duenio=false;for(const auto& k:conocidos)if(k.size()>=4&&(k==t||k.starts_with(t)||t.starts_with(k)))duenio=true;
            if(!duenio)sueltos.push_back(limpio);
        }
        if(sin_nombre==1&&sueltos.size()==1)return sueltos.front();
    }
    char t[17];std::snprintf(t,sizeof(t),"%016lX",id);return t;
}
int Menu::IconoSug(u64 id){
    if(const auto it=sug_iconos.find(id);it!=sug_iconos.end())return it->second;
    if(!title_service_ready)return 0;
    if(title_requested.insert(id).second)title::PushAsync(id);
    const auto* r=title::GetAsync(id);
    if(!r||(r->status!=title::NacpLoadStatus::Loaded&&r->status!=title::NacpLoadStatus::Error))return 0;
    int h=0;
    if(r->status==title::NacpLoadStatus::Loaded&&!r->icon.empty()){auto img=ImageLoadIcon(r->icon);if(!img.data.empty())h=nvgCreateImageRGBA(App::GetVg(),img.w,img.h,0,img.data.data());}
    // Su USB no está: el ícono que quedó guardado en la SD.
    if(h<=0){std::vector<u8> jpeg;if(nexusapp::IconoGuardado(id,jpeg)){const auto img=ImageLoadIcon(jpeg);if(!img.data.empty())h=nvgCreateImageRGBA(App::GetVg(),img.w,img.h,0,img.data.data());}}
    sug_iconos[id]=h;return h;
}
// Nombre para mostrar: mientras no carga, «Cargando…» en vez del número del juego.
std::string Menu::NombreVisible(u64 id) const{
    auto n=NombreSug(id);
    char t[17];std::snprintf(t,sizeof(t),"%016lX",id);
    if(n!=t)return n;
    if(!title_service_ready)return TR("Cargando…");
    const auto* r=title::GetAsync(id);
    if(!r||r->status!=title::NacpLoadStatus::Error)return TR("Cargando…");
    return n;
}
// Portada: el ícono real o, mientras carga (o si no tiene), un cuadro de color con sus iniciales.
void Menu::Portada(NVGcontext* vg,float x,float y,float s,u64 id,float radio){
    const int img=IconoSug(id);
    if(img>0){gfx::drawImage(vg,x,y,s,s,img,radio);return;}
    static const NVGcolor colores[]={nvgRGB(230,185,92),nvgRGB(126,200,140),nvgRGB(214,122,170),nvgRGB(104,150,220),nvgRGB(204,104,88),nvgRGB(84,172,170)};
    violet::Shape(vg,{x,y,s,s},radio);nvgFillColor(vg,colores[((id>>12)^(id>>24))%6]);nvgFill(vg);
    const auto n=NombreSug(id);
    char t[17];std::snprintf(t,sizeof(t),"%016lX",id);
    std::string ini;
    if(n!=t){
        bool nueva=true;
        for(const char ch:n){
            const bool alnum=(ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z')||(ch>='0'&&ch<='9');
            if(alnum&&nueva){ini+=char(ch>='a'&&ch<='z'?ch-32:ch);if(ini.size()==2)break;}
            nueva=!alnum&&ch!='\'';
        }
    }
    const auto oscuro=nvgRGB(24,20,32);
    if(ini.empty()){MenuIcon(vg,view::MenuIcon::Installed,x+s*0.3f,y+s*0.3f,s*0.4f,oscuro);return;}
    const float fs=std::max(14.f,s*0.3f);
    violet::Title(vg,x+s/2,y+s/2,fs,oscuro,ini.c_str(),NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
}
void Menu::AbrirLiberar(int orden){
    if(App::IsApplet()){Report(nexus::Unavailable,"Open Nexus Manager in full-memory mode (hold R while starting a game), not through Album.");return;}
    const auto sg=CalcularSugerencia();
    const auto p=GetPolledData();
    if(p.usb_state!=1){App::Push<OptionBox>(TR("Conecta el USB\n\nPara mover juegos hace falta el USB conectado. No se cambió nada."),TR("Entendido"),[](auto){});return;}
    // Todavía revisando: se espera con barra en vez de decir «no hay juegos».
    if(sug_running&&!sug_listo_hilo){EsperarRevision(orden);return;}
    RecogerRevision();
    if(!sug_listo){AbrirVarios();return;}
    const auto nombre=[this](u64 id){
        if(title_service_ready)if(const auto* r=title::Get(id);r&&r->lang.name[0])return std::string(r->lang.name);
        return NombreSug(id);
    };
    // Todos los juegos que están completos en la SD; los propuestos llegan marcados.
    std::vector<nexusapp::FilaLiberar> filas;
    for(const auto& j:sug_juegos){
        if(!j.sd||j.fuera)continue;
        const bool propuesto=sg.caso==1&&std::find(sg.ids.begin(),sg.ids.end(),j.id)!=sg.ids.end();
        nexusapp::FilaLiberar f{j.id,nombre(j.id),"",j.sd,propuesto,j.id!=sug_jugando,j.minutos,j.minutos_ok};
        if(!f.movible)f.motivo=TR("Lo estás jugando  ·  ciérralo para moverlo");
        else if(JuegosOunce().contains(j.id)){f.movible=false;f.motivo=TR("Port de Ounce2NX  ·  se queda en la SD");
            f.aviso=f.nombre+TR(" es un port de Ounce2NX\n\nSus datos están en la carpeta de Ounce2NX y su programa solo los busca en la SD. Por ahora no se puede pasar al USB.");}
        filas.push_back(std::move(f));
    }
    nexusapp::DisplayLiberarSd(std::move(filas),p.sd_free,p.usb_free,sug_pdm_ok,orden,[this](std::vector<u64> ids,std::vector<u64> rechazados){
        for(const u64 id:rechazados)sug_rechazados.insert(id);
        for(const u64 id:ids)sug_rechazados.erase(id);
        if(FILE* f=std::fopen(kNoSugerir,"wb")){for(const u64 id:sug_rechazados)std::fprintf(f,"%016lX\n",id);std::fclose(f);}
        MoverVarios(std::move(ids));
    });
}
// El ID del juego en el nombre del archivo o la carpeta ([0100…] es lo habitual).
static u64 IdEnNombre(std::string_view n){
    const auto hex=[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');};
    for(size_t i=0;i+16<=n.size();++i){
        if((i&&hex(n[i-1]))||(i+16<n.size()&&hex(n[i+16])))continue;
        bool ok=true;for(size_t k=0;k<16&&ok;++k)ok=hex(n[i+k]);
        if(!ok)continue;
        const u64 id=std::strtoull(std::string(n.substr(i,16)).c_str(),nullptr,16);
        if((id>>56)==1)return id;
    }
    return 0;
}
// «Juego [0100…][v0] (USA).nsp» → «Juego».
static std::string NombreLimpio(const std::string& n,bool archivo){
    std::string base=n;
    if(archivo){const auto d=base.find_last_of('.');if(d!=base.npos)base.resize(d);}
    std::string out;int prof=0;
    for(char c:base){
        if(c=='['||c=='(')++prof;
        else if((c==']'||c==')')&&prof)--prof;
        else if(!prof){const char x=c=='_'?' ':c;if(x==' '&&(out.empty()||out.back()==' '))continue;out+=x;}
    }
    while(!out.empty()&&out.back()==' ')out.pop_back();
    return out.empty()?base:out;
}
// Lo leído de cada paquete se guarda mientras Nexus esté abierto (ruta y tamaño
// iguales = mismo archivo). Solo lo usa el hilo de revisión.
static nexusapp::UsbPackageArtwork Artwork(u64 gen,const nexusapp::Item& e,const std::atomic_bool& stop){
    static std::map<std::string,nexusapp::UsbPackageArtwork> cache;
    const auto key=nexus::files::Fold(e.path)+"|"+std::to_string(e.size);
    if(const auto it=cache.find(key);it!=cache.end())return it->second;
    if(stop||!gen)return {};
    auto art=nexusapp::ReadUsbPackageArtwork(gen,e.path,&stop);
    if(stop)return art;
    if(cache.size()>256)cache.clear();
    return cache.emplace(key,std::move(art)).first->second;
}
void Menu::EscanearUsb(const std::atomic_bool& stop,const std::set<std::string>& agregados,std::vector<DpUnidad>& out,u64& gen,size_t& paquetes,bool& ok,std::vector<DpEnUsb>* lista,size_t* ocultos){
    ok=false;out.clear();gen=0;paquetes=0;if(lista)lista->clear();if(ocultos)*ocultos=0;
    std::map<std::string,size_t> grupo;   // clave del juego → su fila en «lista»
    std::set<u64> instalados;
    if(R_SUCCEEDED(nsInitialize())){
        std::array<NsApplicationRecord,64> rec{};s32 off=0,n=0;
        do{
            if(R_FAILED(nsListApplicationRecord(rec.data(),rec.size(),off,&n))||n<0)break;
            for(s32 i=0;i<n;++i)instalados.insert(rec[i].application_id);
            off+=n;
        }while(n==s32(rec.size())&&!stop&&off<16384);
        nsExit();
    }
    size_t lecturas=0;
    const auto listar=[&](const std::string& dir,std::vector<nexusapp::Item>& items)->bool{
        if(stop||++lecturas>48)return false;
        while(!stop&&!nexus::lifecycle::CanPoll())svcSleepThread(200'000'000ULL);
        return !stop&&R_SUCCEEDED(nexusapp::ListFiles(true,dir,items,gen));
    };
    // Solo NSP y XCI (los NSZ/XCZ hay que convertirlos: se eligen a mano en «Ver el USB»).
    const auto paquete=[](const nexusapp::Item& e){
        // «._Juego.xci» y otros ocultos son basura de macOS, no juegos.
        if(e.directory||!e.size||e.name.empty()||e.name.front()=='.'||nexus::package::SplitPart(e.name))return false;
        const auto k=nexus::package::Classify(e.name);
        return k==nexus::package::Kind::Nsp||k==nexus::package::Kind::Xci;
    };
    const auto base=[](u64 id){return id&~0x1FFFULL;};
    std::set<u64> vistos;
    // Cada juego es un archivo base; sus actualizaciones y DLC de la misma carpeta van con él.
    const auto revisar=[&](const std::vector<nexusapp::Item>& items){
        std::vector<const nexusapp::Item*> pkgs;
        for(const auto& e:items)if(paquete(e))pkgs.push_back(&e);
        paquetes+=pkgs.size();
        if(ocultos)for(const auto& e:items)if(!e.directory&&e.name.starts_with("._"))++*ocultos;
        if(lista)for(const auto* e:pkgs){
            // Por juego: el ID del nombre si lo trae; si no, el nombre limpio.
            const u64 id=IdEnNombre(e->name);
            const int tipo=!id||(id&0x1FFFULL)==0?0:(id&0xFFFULL)==0x800?1:2;
            const auto limpio=NombreLimpio(e->name,true);
            const auto clave=id?std::to_string(base(id)):"n:"+nexus::files::Fold(limpio);
            auto it=grupo.find(clave);
            if(it==grupo.end()){
                if(lista->size()>=64)continue;
                it=grupo.emplace(clave,lista->size()).first;
                DpEnUsb d;d.nombre=limpio;d.id=id?base(id):0;d.instalado=id&&instalados.contains(base(id));
                lista->push_back(std::move(d));
            }
            auto& d=(*lista)[it->second];
            d.bytes+=e->size;
            if(tipo==0){d.base=true;d.nombre=limpio;d.en_home=agregados.contains(nexus::files::Fold(e->path));d.ext=nexus::package::Classify(e->name)==nexus::package::Kind::Xci?"XCI":"NSP";}
            else if(tipo==1)++d.act;else ++d.dlc;
            if(d.ext.empty())d.ext=nexus::package::Classify(e->name)==nexus::package::Kind::Xci?"XCI":"NSP";
        }
        for(const auto* e:pkgs){
            if(out.size()>=64)return;
            const u64 id=IdEnNombre(e->name);
            if(id&&(id&0x1FFFULL))continue;          // actualización o DLC: va con su juego
            if(agregados.contains(nexus::files::Fold(e->path)))continue;
            if(id&&(instalados.contains(id)||!vistos.insert(id).second))continue;
            DpUnidad u{NombreLimpio(e->name,true),e->path,false,id,e->size,{},e->size};
            // Nombre, ícono e ID reales, leídos del control del paquete (el nombre del
            // archivo puede no traer el ID). Se guardan para no volver a leerlos.
            const auto art=Artwork(gen,*e,stop);
            if(art.application){
                const u64 aid=art.application;
                if(aid&0x1FFFULL)continue;            // es una actualización o DLC suelta
                if(instalados.contains(aid)||(!id&&!vistos.insert(aid).second))continue;
                u.id=aid;u.port=(aid>>56)!=0x01;
            }
            if(!art.name.empty())u.nombre=art.name;
            u.icono=art.icon;
            if(id)for(const auto* x:pkgs){const u64 xi=IdEnNombre(x->name);
                if(x!=e&&xi&&base(xi)==id&&(xi&0x1FFFULL)){u.extra.push_back(x->path);u.bytes+=x->size;}}
            out.push_back(std::move(u));
        }
    };
    std::function<void(const std::string&,int)> carpeta=[&](const std::string& dir,int prof){
        std::vector<nexusapp::Item> items;
        if(!listar(dir,items))return;
        revisar(items);
        if(prof<3)for(const auto& e:items)if(e.directory&&!nexus::linked_folder::Excluded(e.name))carpeta(e.path,prof+1);
    };
    std::vector<nexusapp::Item> raiz;
    if(!listar("/",raiz))return;
    revisar(raiz);
    for(const auto& e:raiz)if(e.directory&&!nexus::linked_folder::Excluded(e.name))carpeta(e.path,1);
    if(stop)return;
    ok=!stop;
}
void Menu::GuardarAgregados(const std::vector<std::string>& paths){
    for(const auto& p:paths){
        const auto f=nexus::files::Fold(p);
        dp_agregados.insert(f);
        std::erase_if(dp_nuevos,[&](const DpUnidad& u){return nexus::files::Fold(u.path)==f;});
    }
    if(FILE* f=std::fopen(kDirectPlayAgregados,"wb")){for(const auto& p:dp_agregados)std::fprintf(f,"%s\n",p.c_str());std::fclose(f);}
    actions_dirty=true;
}
static std::string TipoDeRuta(const std::string& p){
    const auto k=nexus::package::Classify(p);
    return k==nexus::package::Kind::Nsp||k==nexus::package::Kind::Nsz?"NSP":k==nexus::package::Kind::Xci||k==nexus::package::Kind::Xcz?"XCI":"";
}
std::string Menu::TipoDp(const nexusapp::Game& g){
    if(const auto it=dp_tipo.find(g.id);it!=dp_tipo.end()&&it->second!="-")return it->second;
    // Sin tipo guardado (agregados antes): se busca su archivo por el nombre del juego.
    const auto simple=[](const std::string& t){std::string o;for(char c:t){if(c>='A'&&c<='Z')c+=32;if((c>='a'&&c<='z')||(c>='0'&&c<='9'))o+=c;}return o;};
    const auto n=simple(g.name);std::string tipo;
    if(n.size()>=4)for(const auto& a:dp_agregados){
        const auto hoja=a.substr(a.find_last_of('/')+1);const auto t=simple(NombreLimpio(hoja,true));
        if(t.size()>=4&&(t==n||t.starts_with(n)||n.starts_with(t))){tipo=TipoDeRuta(a);if(!tipo.empty())break;}
    }
    if(!tipo.empty())dp_tipo[g.id]=tipo;
    return tipo;
}
void Menu::GuardarJuegosDp(const std::set<u64>& nuevos,const std::string& tipo,const std::map<u64,std::string>& nombres){
    dp_juegos.insert(nuevos.begin(),nuevos.end());dp_juegos_archivo=true;
    if(!tipo.empty())for(const u64 id:nuevos)dp_tipo[id]=tipo;
    for(const auto& [id,n]:nombres)if(!n.empty())dp_nombre[id]=n;
    if(FILE* f=std::fopen(kDirectPlayJuegos,"wb")){
        for(const u64 id:dp_juegos){
            const auto it=dp_tipo.find(id);const auto nm=dp_nombre.find(id);
            std::fprintf(f,"%016lX %s",id,it!=dp_tipo.end()&&!it->second.empty()?it->second.c_str():"-");
            if(nm!=dp_nombre.end())std::fprintf(f,"\t%s",nm->second.c_str());
            std::fprintf(f,"\n");
        }
        std::fclose(f);
    }
    actions_dirty=true;
}
size_t Menu::DpJugables() const{
    if(games.empty())return dp_juegos.size();
    size_t n=0;for(const auto& g:games)n+=dp_juegos.contains(g.id);return n;
}
void Menu::AdministrarUsb(){
    filtro=5;page=Page::Installed;selected=0;actions_dirty=true;Refresh();
}
void Menu::AbrirJugarUsb(){
    if(App::IsApplet()){Report(nexus::Unavailable,"Open Nexus Manager in full-memory mode to add games to HOME."_nx);return;}
    if(GetPolledData().usb_state!=1){
        App::Push<OptionBox>(TR("Conecta el USB\n\nLos NSP y XCI del USB se juegan sin instalarlos: Nexus los agrega al HOME y se quedan en el USB."),TR("Entendido"),[](auto){});
        return;
    }
    if(dp_nuevos.empty()&&dp_juegos.empty()){OpenDirectNsp();return;}
    if(dp_nuevos.empty()&&DpJugables()){AdministrarUsb();return;}
    auto sb=std::make_unique<Sidebar>(TR("NSP y XCI desde USB"),TR("Se abren desde el USB tal como están"),Sidebar::Side::RIGHT);
    if(!dp_juegos.empty())sb->Add<SidebarEntryCallback>(TR("Mis juegos desde USB"),[this]{AdministrarUsb();},true,
        TR("Los que ya están en el HOME: agrégales una actualización o DLC o revísalos."));
    if(dp_nuevos.empty()){
        sb->Add<SidebarEntryCallback>(TR("Elegir en el USB"),[this]{OpenDirectNsp();},true,
            TR("Abre las carpetas del USB para elegir archivos o la carpeta de un juego."));
        App::Push(std::move(sb));return;
    }
    char t[120];
    if(dp_nuevos.size()==1)std::snprintf(t,sizeof(t),"%s",TR("Agregar al HOME"));
    else std::snprintf(t,sizeof(t),TR("Agregar los %zu al HOME"),dp_nuevos.size());
    sb->Add<SidebarEntryCallback>(t,[this]{AgregarNuevosAlHome();},true,
        TR("Nexus le crea su acceso en el HOME, con su ícono, y el juego se abre directo desde su archivo en el USB."));
    sb->Add<SidebarEntryCallback>(TR("Elegir en el USB"),[this]{OpenDirectNsp();},true,
        TR("Abre las carpetas del USB para elegir archivos o la carpeta de un juego."));
    App::Push(std::move(sb));
}
// Lo que pesa en el USB un juego de Direct Play, con su actualización y DLC (0 si no se sabe).
u64 Menu::PesoDp(u64 id,const std::string& nombre) const{
    for(const auto& d:dp_usb)if(d.id==id)return d.bytes;
    // El archivo no trae el ID: por el nombre, y solo si coincide uno.
    const auto simple=[](const std::string& t){std::string o;for(char c:t){if(c>='A'&&c<='Z')c+=32;if((c>='a'&&c<='z')||(c>='0'&&c<='9'))o+=c;}return o;};
    const auto n=simple(nombre);u64 bytes=0;size_t hay=0;
    if(n.size()>=4)for(const auto& d:dp_usb){
        if(d.id)continue;
        if(simple(d.nombre)==n){bytes=d.bytes;++hay;}
    }
    return hay==1?bytes:0;
}
void Menu::AbrirEstante(){
    if(App::IsApplet()){Report(nexus::Unavailable,"Open Nexus Manager in full-memory mode (hold R while starting a game), not through Album.");return;}
    if(!title_service_ready&&R_SUCCEEDED(title::Init()))title_service_ready=true;
    // Los que se borraron en Configuración siguen en la lista guardada, pero ya no se abren.
    const auto en_consola=IdsEnConsola();
    const auto nombre=[this](u64 id){
        if(title_service_ready&&title_requested.insert(id).second)title::PushAsync(id);
        auto n=NombreSug(id);
        char t[17];std::snprintf(t,sizeof(t),"%016lX",id);
        if(n!=t)return n;
        const auto* r=title_service_ready?title::GetAsync(id):nullptr;
        return r&&r->status==title::NacpLoadStatus::Error?n:std::string{};
    };
    estantemenu::Datos d;
    for(const u64 id:dp_juegos){
        if(!en_consola.empty()&&!en_consola.contains(id))continue;
        nexusapp::Game g;g.id=id;g.name=nombre(id);
        d.juegos.push_back({id,g.name,TipoDp(g),PesoDp(id,g.name),dp_fuera.contains(id)});
    }
    if(d.juegos.empty()){App::Notify(TR("Tus juegos de Direct Play ya no están en el HOME."));return;}
    d.nombre=nombre;
    d.portada=[this](NVGcontext* vg,float x,float y,float s,u64 id,float radio){Portada(vg,x,y,s,id,radio);};
    d.imagen=[this](u64 id){return IconoSug(id);};
    // La revisión del USB puede terminar con el Estante ya abierto: trae el peso y si está en otro USB.
    d.al_dia=[this](std::vector<estante::Juego>& juegos,bool siempre){
        if(dp_listo_hilo)RecogerDp();else if(!siempre)return;
        for(auto& j:juegos){j.fuera=dp_fuera.contains(j.id);if(const u64 b=PesoDp(j.id,j.nombre))j.bytes=b;}
    };
    d.preparar=[this](u64 id)->estantemenu::Datos::Aviso{
        DetenerSugerencia();   // abrir el juego cierra Nexus: que no quede leyendo el USB
        nexusapp::Game g;
        if(R_FAILED(nexusapp::InspectGameQuiet(id,g))||g.ausentes.empty())return {};
        for(const auto& a:g.ausentes)nexus::Log("estante-falta-parte",0,a.id);
        if(!g.programa_presente){
            if(g.usb_sin_conectar&&!g.otro_usb)return {TR("Conecta el USB primero.")};
            if(g.EnOtroUsb())return {TR("No está en el USB conectado. Lo más probable es que esté en otro: conéctalo para jugarlo. Si lo borraste de ese USB, vuelve a instalarlo.")};
        }
        // Está a medias: la consola suele rechazarlo con un código que no explica nada.
        std::string partes;size_t dlc=0;
        const auto suma=[&](const std::string& t){partes+="\n· "+t;};
        for(const auto& a:g.ausentes){
            if(a.tipo==NcmContentMetaType_Application)suma(TR("El juego base"));
            else if(a.tipo==NcmContentMetaType_Patch)suma(TR("La actualización"));
            else ++dlc;
        }
        if(dlc)suma("DLC: "+std::to_string(dlc));
        return {std::string(TR("A este juego le faltan partes"))+"\n"+partes+"\n\n"+TR("Están registradas en la consola, pero sus archivos no están completos en el USB. Puede que la consola no lo abra. Para arreglarlo, vuelve a agregarlo con «NSP y XCI desde USB»."),true};
    };
    App::Push<estantemenu::Menu>(std::move(d));
}
void Menu::InstalarPortsUsb(const std::vector<nexus::batch::Entry>& ports,u64 gen){
    std::vector<nexus::batch::Entry> ok;
    for(const auto& e:ports)if(nexus::batch::ValidEntry(e))ok.push_back(e);
    if(ok.empty())return;
    usb_source=true;generation=gen;
    StartBatch(Target::Usb,ok);
}
void Menu::AgregarNuevosAlHome(){
    if(dp_nuevos.empty())return;
    // Los ports (ID que no es 0100…) no se abren sin instalar: van directo a instalarse al USB.
    std::vector<nexus::batch::Entry> ports;
    auto lista=std::make_shared<std::vector<DpUnidad>>();
    for(const auto& u:dp_nuevos){
        if(u.port)ports.push_back({u.path.substr(u.path.find_last_of('/')+1),u.path,u.tam});
        else lista->push_back(u);
    }
    const u64 gen=dp_gen;
    if(lista->empty()){
        std::string t=ports.size()==1?std::string(TR("Este es un port: no se abre sin instalar.")):
            std::to_string(ports.size())+TR(" son ports: no se abren sin instalar.");
        t+=TR("\n\nSe instalan al USB y se juegan igual desde ahí. El archivo original se conserva.");
        App::Push<OptionBox>(t,TR("Cancelar"),TR("Instalar al USB"),1,[this,ports,gen](auto r){
            if(r&&*r==1)InstalarPortsUsb(ports,gen);
        });
        return;
    }
    std::string pregunta=lista->size()==1?std::string(TR("¿Agregar este juego al HOME?")):
        std::string(TR("¿Agregar estos "))+std::to_string(lista->size())+TR(" juegos al HOME?");
    pregunta+=TR("\n\nSe quedan en el USB y se juegan desde ahí, sin instalar nada en la SD. No les cambies el nombre ni la carpeta, y deja el USB conectado para jugarlos.");
    if(!ports.empty())pregunta+=ports.size()==1?std::string(TR("\n\nEl port no se agrega: al terminar te ofrezco instalarlo al USB.")):
        std::string(TR("\n\nLos ports no se agregan: al terminar te ofrezco instalarlos al USB."));
    App::Push<OptionBox>(pregunta,TR("Cancelar"),TR("Agregar"),1,[this,lista,gen,ports](auto reply){
        if(!reply||*reply!=1)return;
        struct Res{std::vector<std::string> hechos;std::vector<std::string> fallos;std::set<u64> ids;std::vector<nexus::batch::Entry> ports;std::map<u64,std::string> nombres;};
        auto res=std::make_shared<Res>();res->ports=ports;
        DetenerSugerencia();
        App::Push<ProgressBox>(0,TR("Agregando al HOME"),lista->front().nombre,[lista,gen,res](ProgressBox* p)->Result{
            const auto antes=IdsEnConsola();
            struct Fin{std::set<u64> antes;std::shared_ptr<Res> res;~Fin(){for(const u64 id:IdsEnConsola())if(!antes.contains(id))res->ids.insert(id);}} fin{antes,res};
            for(size_t i=0;i<lista->size();++i){
                R_TRY(p->ShouldExitResult());
                const auto& u=(*lista)[i];
                char t[200];std::snprintf(t,sizeof(t),TR("Juego %zu de %zu  ·  %s"),i+1,lista->size(),u.nombre.c_str());
                p->SetTitle(t);
                std::string detalle;
                std::vector<std::string> paths{u.path};paths.insert(paths.end(),u.extra.begin(),u.extra.end());
                const Result rc=nexusapp::LinkUsbPackages(p,gen,paths,detalle,0,true);
                if(R_SUCCEEDED(rc)){res->hechos.insert(res->hechos.end(),paths.begin(),paths.end());if(u.id){res->ids.insert(u.id);res->nombres[u.id]=u.nombre;}}
                else{
                    if(p->ShouldExit())return rc;
                    if(detalle==TR(NEXUS_AVISO_PORT)){
                        // Un port: no se abre sin instalar. Se ofrece instalarlo al USB al terminar.
                        res->ports.push_back({u.path.substr(u.path.find_last_of('/')+1),u.path,u.tam});
                        res->fallos.push_back(u.nombre+": "+TR("parece un port; hay que instalarlo al USB para jugarlo."));
                    }else res->fallos.push_back(u.nombre+": "+(detalle.empty()?std::string(TR("probablemente el archivo está incompleto o es de otro formato")):detalle));
                }
            }
            return 0;
        },[this,res,gen](Result){
            GuardarAgregados(res->hechos);
            {   // Un solo tipo si todos los agregados son NSP o todos XCI; si no, se deduce por el nombre.
                std::set<std::string> tipos;for(const auto& h:res->hechos)tipos.insert(TipoDeRuta(h));
                GuardarJuegosDp(res->ids,tipos.size()==1?*tipos.begin():std::string(),res->nombres);
            }
            sug_intentada=false;refresh_pending=true;
            std::string t;
            if(!res->hechos.empty())t=std::to_string(res->hechos.size())+(res->hechos.size()==1?TR(" juego agregado al HOME."):TR(" juegos agregados al HOME."))+
                TR(" Se abren desde el USB: déjalo conectado.");
            if(!res->fallos.empty()){
                if(!t.empty())t+="\n\n";
                t+=TR("No se pudieron agregar:");
                for(const auto& f:res->fallos)t+="\n· "+f;
            }
            if(t.empty())t=TR("No se agregó nada.");
            if(std::any_of(res->ids.begin(),res->ids.end(),[](u64 id){return (id>>56)!=1;}))
                t+=TR("\n\nUno de ellos parece un port (su ID no es de un juego de Switch). Los ports enlazados probablemente se quedan cargando: si pasa, quítalo del HOME e instálalo con Instalar juegos > USB.");
            std::vector<nexus::batch::Entry> ports;
            for(const auto& e:res->ports)if(nexus::batch::ValidEntry(e))ports.push_back(e);
            if(!ports.empty()){
                t+=ports.size()==1?TR("\n\nEl port se puede instalar al USB y se juega igual desde ahí."):TR("\n\nLos ports se pueden instalar al USB y se juegan igual desde ahí.");
                App::Push<OptionBox>(t,TR("Cerrar"),TR("Instalar al USB"),1,[this,ports,gen](auto r){
                    if(r&&*r==1)InstalarPortsUsb(ports,gen);
                });
                return;
            }
            App::Push<OptionBox>(t,TR("Cerrar"),[](auto){});
        });
    });
}
static std::string ConBoton(Button b,const char* texto){return std::string(gfx::getButton(b))+"  "+texto;}
static void Destacar(NVGcontext* vg,const Vec4& r,const NVGcolor& c){
    violet::Shape(vg,r,violet::Radius);nvgStrokeColor(vg,c);nvgStrokeWidth(vg,2);nvgStroke(vg);
}
// ---- Inicio: paneles de Tus juegos, Instalar, Archivos y Más ----
static const char* const kMasNombres[]={"Pasar a la PC","Cartuchos","Apps homebrew","Respaldo de partidas","Mods","Ayuda y recuperación"};
static const char* const kMasTextos[]={"Por cable o Wi-Fi","Míralo o guarda una copia","Ábrelas o crea su acceso","Guarda o restaura","Activa o quita mods","Guías, reparar y temas"};
static const view::MenuIcon kMasIconos[]={view::MenuIcon::MorePc,view::MenuIcon::MoreCartridge,view::MenuIcon::Homebrew,view::MenuIcon::MoreSave,view::MenuIcon::Mods,view::MenuIcon::MoreHelp};
// Cuántas cosas se pueden elegir dentro del panel (con →) y cómo se recorren.
static int PanelCantidad(size_t fila){
    if(fila==3)return 3;
    if(fila==4){const auto n=nexus::recientes::Cargar().size();return n?int(n):3;}
    if(fila==5)return 6;
    return 0;
}
// La tarjeta del USB sin USB conectado: se ve apagada y → la salta.
bool Menu::PanelApagado(int i) const{
    if(GetPolledData().usb_state==1)return false;
    if(selected==3)return i==0;
    if(selected==4)return nexus::recientes::Cargar().empty()&&i==1;
    return false;
}
bool Menu::PanelNavegable() const{return selected==2?!jugados.empty():PanelCantidad(selected)>0;}
void Menu::PanelMover(int dx,int dy){
    const int n=selected==2?int(jugados.size()):PanelCantidad(selected);
    const bool lista=selected==4&&!nexus::recientes::Cargar().empty();
    if(selected==5){
        int col=panel_sel%2,fila=panel_sel/2;
        if(dx<0&&col==0){panel_sel=-1;actions_dirty=true;return;}
        col=std::clamp(col+dx,0,1);fila=std::clamp(fila+dy,0,2);panel_sel=fila*2+col;
    }else if(lista){
        if(dx<0){panel_sel=-1;actions_dirty=true;return;}
        panel_sel=std::clamp(panel_sel+dy,0,n-1);
    }else{
        if(dx<0&&panel_sel==0){panel_sel=-1;actions_dirty=true;return;}
        int nuevo=std::clamp(panel_sel+dx,0,n-1);
        if(PanelApagado(nuevo)){
            const int salto=nuevo+(dx?dx:1);
            if(salto>=0&&salto<n)nuevo=salto;
            else if(dx<0){panel_sel=-1;actions_dirty=true;return;}
            else nuevo=panel_sel;
        }
        panel_sel=nuevo;
    }
    actions_dirty=true;
}
void Menu::AbrirMas(size_t i){
    const auto antes=selected;
    page=Page::More;selected=i;ActivateMore();
    // Lo que abre otra pantalla deja el Inicio como estaba; Mods y Homebrew pasan por Más.
    if(page==Page::More){page=Page::Home;selected=antes;}
    actions_dirty=true;
}
void Menu::PanelAbrir(){
    const int i=panel_sel;
    if(selected==5){AbrirMas(size_t(std::clamp(i,0,5)));return;}
    if(selected==2){
        // Un juego de «Jugados hace poco»: abre Tus juegos con ese juego elegido.
        if(size_t(i)<jugados.size()){abrir_juego=jugados[i].first;filtro=0;}
        panel_sel=-1;page=Page::Installed;Refresh();
        return;
    }
    if(selected==3){
        if(i==0){if(GetPolledData().usb_state!=1){App::Notify(TR("Conecta el USB primero."));return;}panel_sel=-1;ChooseSource(true);}
        else if(i==1){panel_sel=-1;ChooseSource(false);}
        else{panel_sel=-1;Activate();}   // la red: el panel «Elegir de dónde» de siempre
        return;
    }
    if(selected==4){
        const auto lista=nexus::recientes::Cargar();
        if(!lista.empty()&&size_t(i)<lista.size()&&lista[i].usb&&GetPolledData().usb_state!=1){App::Notify(TR("Esa carpeta está en el USB: conéctalo primero."));return;}
        if(!lista.empty()){if(size_t(i)<lista.size())App::Push<managertools::Menu>(managertools::Mode::Files,lista[i].path,lista[i].usb);}
        else if(i==2)devoptab::DisplayNetworkLocations();
        else if(i==1&&GetPolledData().usb_state!=1)App::Notify(TR("Conecta el USB primero."));
        else App::Push<managertools::Menu>(managertools::Mode::Files,"/",i==1);
    }
}
static void PanelTitulo(NVGcontext* vg,float x,float y,const char* t){violet::TitleText(vg,x,y,20,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,violet::Text(),t);}
// Tarjetas de acceso en fila (ícono, nombre y una línea), elegibles con →.
struct Acceso{view::MenuIcon icono;std::string titulo,detalle;NVGcolor color;bool apagado=false;};
static void Accesos(NVGcontext* vg,float x,float y,float w,float h,const std::vector<Acceso>& v,int foco){
    const float gap=14,cw=(w-gap*(v.size()-1))/v.size();
    for(size_t i=0;i<v.size();++i){
        const Vec4 c{x+i*(cw+gap),y,cw,h};
        violet::Card(vg,c,foco==int(i),true);
        // Apagada (sin USB): a media luz, y → la salta.
        nvgSave(vg);if(v[i].apagado)nvgGlobalAlpha(vg,0.4f);
        IconoCirculo(vg,v[i].icono,c.x+18,c.y+18,48);
        TituloTarjeta(vg,{c.x+18,c.y+74,c.w-36,30},20,violet::Text(),v[i].titulo);
        nvgTextLineHeight(vg,1.3f);
        gfx::drawTextBox(vg,c.x+18,c.y+108,16,c.w-36,v[i].apagado?violet::Gold():violet::Lilac(),v[i].detalle.c_str());
        nvgRestore(vg);
    }
}
static void Cifra(NVGcontext* vg,const Vec4& c,const std::string& n,const char* txt,const NVGcolor& col){
    violet::Shape(vg,c,8);nvgStrokeColor(vg,violet::Line());nvgStrokeWidth(vg,1.5f);nvgStroke(vg);
    violet::Title(vg,c.x+14,c.y+10,20,col,n.c_str());
    BoundedLine(vg,{c.x+14,c.y+34,c.w-28,22},15,violet::Lilac(),txt);
}
void Menu::DibujarPanelTusJuegos(NVGcontext* vg,const Vec4& r){
    const auto fg=violet::Text(),muted=violet::Lilac();
    violet::Card(vg,r,false);Destacar(vg,r,violet::Accent());
    PanelTitulo(vg,r.x+28,r.y+26,TR("Jugados hace poco"));
    const float gap=14,tw=(r.w-56-gap*3)/4,is=std::min(tw,150.f);
    if(!dp_listo)BoundedLine(vg,{r.x+28,r.y+70,r.w-56,30},18,muted,TR("Revisando tus juegos…"));
    else if(jugados.empty())BoundedLine(vg,{r.x+28,r.y+70,r.w-56,30},18,muted,TR("Todavía no hay juegos jugados en esta consola."));
    for(size_t i=0;i<jugados.size();++i){
        const float x=r.x+28+i*(tw+gap),y=r.y+60;
        Portada(vg,x,y,is,jugados[i].first,10);
        if(panel_sel==int(i)){violet::Shape(vg,{x-4,y-4,is+8,is+8},13);nvgStrokeColor(vg,violet::Accent());nvgStrokeWidth(vg,3);nvgStroke(vg);}
        BoundedLine(vg,{x,y+is+6,tw,24},17,fg,NombreVisible(jugados[i].first));
        const u64 cuando=u64(std::time(nullptr))-u64(jugados[i].second)*60;
        BoundedLine(vg,{x,y+is+30,tw,20},15,muted,jugados[i].second<1?std::string(TR("Ahora")):nexusapp::diag::Hace(cuando));
    }
    // Cifras: lo que ya sabe el Inicio, sin cargar la lista completa.
    const float y=r.y+282,cw=(r.w-56-24)/3;
    size_t total=0;for(const auto& g:games)total+=Visible(g,1);   // igual que el filtro «Juegos»
    if(!total)total=juegos_consola;
    Cifra(vg,{r.x+28,y,cw,62},std::to_string(total),TR("juegos en la consola"),fg);
    Cifra(vg,{r.x+28+cw+12,y,cw,62},sug_listo?std::to_string(sug_juegos.size()):std::string("…"),TR("en la SD"),violet::AccentStrong());
    Cifra(vg,{r.x+28+2*(cw+12),y,cw,62},std::to_string(dp_juegos.size()),TR("se juegan desde el USB"),violet::Accent());
    const auto ver=ConBoton(Button::A,panel_sel>=0?TR("Ver este juego"):TR("Ver tus juegos"));
    nexusdialog::Button(vg,{r.x+28,r.y+r.h-58,260,42},ver.c_str(),true);
    if(panel_sel<0&&!jugados.empty())BoundedLine(vg,{r.x+304,r.y+r.h-58,r.w-332,42},16,muted,TR("→ para elegir uno"));
}
void Menu::DibujarTarjetaJuegos(NVGcontext* vg,const Vec4& r,bool focus){
    const auto fg=violet::Text(),muted=violet::Lilac();
    violet::Card(vg,r,focus);
    IconoCirculo(vg,view::MenuIcon::HomeLibrary,r.x+22,r.y+18,44);
    // Cifras arriba a la derecha: todo cuenta sobre «Juegos» (juegos y ports, sin apps),
    // así «en la SD» y «en el USB» son partes de ese total y nunca lo pasan.
    // La lista se arma al entrar a Tus juegos; mientras tanto, las últimas guardadas.
    // Solo se guardan con la revisión terminada: a medias contaba «0 en la SD». El archivo
    // cambió de nombre para no heredar esas cuentas.
    static constexpr const char* kCifras="sdmc:/config/nexusmanager/cifras-tus-juegos.txt";
    if(!games.empty()&&det_completo){
        size_t c[3]{};
        for(const auto& g:games)if(Visible(g,1)){++c[0];c[1]+=Visible(g,2);c[2]+=Visible(g,3);}
        if(c[0]!=cifras_tj[0]||c[1]!=cifras_tj[1]||c[2]!=cifras_tj[2]){
            for(int k=0;k<3;++k)cifras_tj[k]=c[k];
            if(FILE* f=std::fopen(kCifras,"wb")){std::fprintf(f,"%zu %zu %zu\n",c[0],c[1],c[2]);std::fclose(f);}
        }
        cifras_ok=true;
    }else if(!cifras_leidas){
        cifras_leidas=true;
        if(FILE* f=std::fopen(kCifras,"rb")){if(std::fscanf(f,"%zu %zu %zu",&cifras_tj[0],&cifras_tj[1],&cifras_tj[2])==3)cifras_ok=true;std::fclose(f);}
    }
    const std::string nums[]={std::to_string(cifras_tj[0]),std::to_string(cifras_tj[1]),std::to_string(cifras_tj[2])};
    const char* textos[]={TR("juegos"),TR("en la SD"),TR("en el USB")};
    const NVGcolor colores[]={fg,violet::AccentStrong(),violet::Accent()};
    float px=r.x+r.w-22;
    nvgSave(vg);
    for(int k=2;k>=0&&cifras_ok;--k){
        float b[4]{};
        nvgSave(vg);violet::Negrita(vg);nvgFontSize(vg,16);const float wn=nvgTextBounds(vg,0,0,nums[k].c_str(),nullptr,b);nvgRestore(vg);
        nvgFontSize(vg,14);const float wt=nvgTextBounds(vg,0,0,textos[k],nullptr,b);
        const float pw=wn+wt+24,py=r.y+40-14;
        px-=pw;
        violet::Shape(vg,{px,py,pw,28},14);nvgFillColor(vg,violet::Track());nvgFill(vg);
        // Número y texto sobre la misma línea base (fuentes distintas no comparten el centro).
        nvgSave(vg);violet::Negrita(vg);gfx::drawText(vg,px+11,py+19.5f,16,colores[k],nums[k].c_str(),NVG_ALIGN_LEFT|NVG_ALIGN_BASELINE);nvgRestore(vg);
        gfx::drawText(vg,px+15+wn,py+19.5f,14,muted,textos[k],NVG_ALIGN_LEFT|NVG_ALIGN_BASELINE);
        px-=8;
    }
    nvgRestore(vg);
    TituloTarjeta(vg,{r.x+78,r.y+18,px-r.x-78,44},21,fg,TR("Tus juegos"));
    // Portadas de lo último que jugaste; tocar una abre ese juego.
    home_portadas.clear();
    const float y=r.y+76,is=std::clamp(r.h-76-22,60.f,124.f),gap=12;
    if(!dp_listo&&jugados.empty())BoundedLine(vg,{r.x+24,y,r.w-48,30},17,muted,TR("Revisando tus juegos…"));
    else if(jugados.empty())BoundedLine(vg,{r.x+24,y,r.w-48,30},17,muted,TR("Todavía no hay juegos jugados en esta consola."));
    for(size_t i=0;i<jugados.size();++i){
        const float x=r.x+24+i*(is+gap);
        if(x+is>r.x+r.w-20)break;
        Portada(vg,x,y,is,jugados[i].first,12);
        home_portadas.push_back({x,y,is,is});
    }
}
void Menu::DibujarTarjetaNsp(NVGcontext* vg,const Vec4& r,bool focus){
    const auto fg=violet::Text(),muted=violet::Lilac();
    const auto p=GetPolledData();
    const float x=r.x,y=r.y,w=r.w,h=r.h;
    violet::Card(vg,r,focus);
    IconoCirculo(vg,view::MenuIcon::Usb,x+22,y+18,44);
    TituloTarjeta(vg,{x+78,y+18,w-78-150,44},21,fg,TR("NSP y XCI desde USB"));
    violet::Pill(vg,x+w-22,y+40,"Direct Play",violet::Accent());
    const float cy=y+76,ch=h-76-18;
    // Una línea de estado, centrada en el cuerpo.
    const auto linea=[&](const char* t,const char* d){
        BoundedLine(vg,{x+24,cy,w-48,30},18,fg,t);
        if(d&&*d){nvgSave(vg);nvgTextLineHeight(vg,1.3f);gfx::drawTextBox(vg,x+24,cy+38,15,w-48,muted,d);nvgRestore(vg);}
    };
    // Sin juegos todavía: los tres pasos para empezar.
    const auto pasos=[&]{
        const char* t[]={"Copia tus NSP o XCI al USB desde la PC, una carpeta por juego","Conecta el USB a la consola","Agrégalos al HOME desde aquí y juégalos sin instalar"};
        const float gap=10,pw=(w-48-gap*2)/3;
        for(int i=0;i<3;++i){
            const Vec4 c{x+24+i*(pw+gap),cy,pw,ch};
            violet::Shape(vg,c,12);nvgFillColor(vg,violet::Background());nvgFill(vg);
            const auto n=std::to_string(i+1);
            nvgSave(vg);violet::Negrita(vg);gfx::drawText(vg,c.x+12,c.y+10,22,violet::AccentStrong(),n.c_str(),NVG_ALIGN_LEFT|NVG_ALIGN_TOP);nvgRestore(vg);
            nvgSave(vg);nvgIntersectScissor(vg,c.x,c.y,c.w,c.h-4);nvgTextLineHeight(vg,1.2f);
            gfx::drawTextBox(vg,c.x+12,c.y+38,14,c.w-18,fg,TR(t[i]));
            nvgRestore(vg);
        }
    };
    // Con juegos: portadas, la cifra y debajo qué pasa.
    const auto juegos=[&](size_t n,const char* frase,const char* d1,const char* d2,bool d2_acento){
        const float is=std::min(84.f,ch);
        float px=x+24;size_t k=0;
        for(const u64 id:dp_juegos){if(k==3)break;Portada(vg,px,cy+(ch-is)/2,is,id,12);px+=is+8;++k;}
        if(!k){   // sin portadas guardadas: los íconos de los nuevos
            for(const auto& u:dp_nuevos){
                if(k==3)break;
                int img=0;
                if(!u.icono.empty()){
                    auto it=dp_img.find(u.path);
                    if(it==dp_img.end()){const auto dec=ImageLoadIcon(u.icono);it=dp_img.emplace(u.path,dec.data.empty()?0:nvgCreateImageRGBA(vg,dec.w,dec.h,0,dec.data.data())).first;}
                    img=it->second;
                }
                if(img>0)gfx::drawImage(vg,px,cy+(ch-is)/2,is,is,img,12);
                else{violet::Shape(vg,{px,cy+(ch-is)/2,is,is},12);nvgFillColor(vg,violet::Background());nvgFill(vg);MenuIcon(vg,view::MenuIcon::Usb,px+is/2-15,cy+ch/2-15,30,violet::Accent());}
                px+=is+8;++k;
            }
        }
        const float tx=px+(k?10:0),tw=x+w-24-tx;
        const auto ns=std::to_string(n);
        nvgSave(vg);violet::Negrita(vg);nvgFontSize(vg,34);float b[4]{};const float wn=nvgTextBounds(vg,0,0,ns.c_str(),nullptr,b);
        const float ty=cy+ch/2-30;
        gfx::drawText(vg,tx,ty+16,34,fg,ns.c_str(),NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);nvgRestore(vg);
        BoundedLine(vg,{tx+wn+10,ty+2,tw-wn-10,30},17,fg,frase);
        BoundedLine(vg,{tx,ty+36,tw,20},14,muted,d1);
        if(d2&&*d2)BoundedLine(vg,{tx,ty+56,tw,20},14,d2_acento?violet::Accent():muted,d2);
    };
    char nuevo[64]{};
    if(!dp_nuevos.empty())std::snprintf(nuevo,sizeof(nuevo),dp_nuevos.size()==1?TR("1 nuevo para agregar"):TR("%zu nuevos para agregar"),dp_nuevos.size());
    if(p.usb_state==0){linea(TR("Buscando el USB…"),"");return;}
    if(p.usb_state!=1){
        if(!dp_juegos.empty()){const size_t n=dp_juegos.size();juegos(n,n==1?TR("juego del USB en tu HOME"):TR("juegos del USB en tu HOME"),TR("Se abren cuando el USB está conectado."),TR("USB sin conectar"),false);}
        else pasos();
        return;
    }
    if(!dp_listo){linea(TR("Buscando juegos en el USB…"),"");return;}
    if(const size_t n=DpJugables();n&&dp_fuera.size()>=n){juegos(n,n==1?TR("juego de otro USB"):TR("juegos de otro USB"),TR("Conecta el USB donde están para jugarlos."),nuevo,true);return;}
    if(const size_t n=DpJugables()-std::min(DpJugables(),dp_fuera.size())){juegos(n,n==1?TR("juego en tu HOME"):TR("juegos en tu HOME"),TR("Se abren desde su NSP o XCI, sin instalar."),nuevo,true);return;}
    if(!dp_nuevos.empty()){const size_t n=dp_nuevos.size();juegos(n,n==1?TR("juego del USB todavía no está en el HOME"):TR("juegos del USB todavía no están en el HOME"),TR("Agrégalos: Nexus les crea su acceso en el HOME."),"",false);return;}
    if(dp_paquetes)linea(TR("Todos los del USB ya están en el HOME"),TR("Copia más juegos al USB y aparecen aquí."));
    else if(dp_juegos.empty())pasos();
    else linea(TR("No hay NSP ni XCI en el USB"),TR("Cópialos desde la PC, una carpeta por juego con su actualización y DLC."));
}
void Menu::DibujarPanelInstalar(NVGcontext* vg,const Vec4& r){
    const auto muted=violet::Lilac();
    violet::Card(vg,r,false);Destacar(vg,r,violet::Accent());
    if(GetPolledData().usb_state==1&&dp_listo&&!dp_usb.empty()){
        // Con USB: lo que encontró, como en la maqueta (juego, qué trae, si ya está, cuánto pesa).
        const auto fg=violet::Text();const double gb=1024.0*1024*1024;
        PanelTitulo(vg,r.x+28,r.y+26,TR("Instalar"));
        char t[160];const size_t n=dp_usb.size();
        size_t sin=0,home=0;for(const auto& d:dp_usb){sin+=!d.instalado&&!d.en_home;home+=!d.instalado&&d.en_home;}
        if(sin)std::snprintf(t,sizeof(t),n==1?TR("1 juego en el USB · sin instalar"):TR("%zu juegos en el USB · %zu sin instalar"),n,sin);
        else if(home)std::snprintf(t,sizeof(t),n==1?TR("1 juego en el USB · ya se juega desde el HOME"):TR("%zu juegos en el USB · ya se juegan desde el HOME"),n);
        else std::snprintf(t,sizeof(t),n==1?TR("1 juego en el USB · ya instalado"):TR("%zu juegos en el USB · todos instalados"),n);
        BoundedLine(vg,{r.x+28,r.y+58,r.w-56,26},17,muted,t);
        for(size_t i=0;i<std::min<size_t>(3,n);++i){
            const auto& d=dp_usb[i];const float y=r.y+96+i*54;
            if(d.id)Portada(vg,r.x+28,y,42,d.id,8);
            else{violet::Shape(vg,{r.x+28,y,42,42},8);nvgFillColor(vg,violet::Track());nvgFill(vg);MenuIcon(vg,view::MenuIcon::Usb,r.x+37,y+9,24,violet::Accent());}
            const float tx=r.x+28+42+14,tw=r.w-56-42-14-200;
            BoundedLine(vg,{tx,y-2,tw,24},19,fg,d.id&&d.instalado?NombreVisible(d.id):d.nombre);
            std::string sub=d.ext;
            if(d.act)sub+=std::string(" · ")+std::to_string(d.act)+(d.act==1?TR(" actualización"):TR(" actualizaciones"));
            if(d.dlc)sub+=std::string(" · ")+std::to_string(d.dlc)+" DLC";
            if(d.instalado)sub+=TR(" · ya instalado");
            else if(d.en_home)sub+=TR(" · en el HOME sin instalar");
            BoundedLine(vg,{tx,y+22,tw,20},14,muted,sub);
            char g[32];std::snprintf(g,sizeof(g),"%.1f GB",double(d.bytes)/gb);
            BoundedLine(vg,{r.x+r.w-28-90,y+4,90,28},18,fg,g,true);
            const char* et=d.base?TR("BASE"):d.act?TR("ACT."):"DLC";
            violet::Pill(vg,r.x+r.w-28-100,y+18,et,d.base?violet::Accent():violet::AccentStrong());
        }
        // «Instalar desde»: las 3 fuentes como fichas elegibles con →.
        const float cy=r.y+r.h-108;
        gfx::drawText(vg,r.x+28,cy+16,15,muted,TR("Instalar desde:"),NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);
        float cx=r.x+28;
        {nvgFontSize(vg,15);float b[4]{};nvgTextBounds(vg,0,0,TR("Instalar desde:"),nullptr,b);cx=r.x+28+(b[2]-b[0])+12;}
        const char* fuentes[]={TR("USB"),TR("Tarjeta SD"),TR("Red de la casa")};
        for(int i=0;i<3;++i){
            nvgFontSize(vg,15);float b[4]{};nvgTextBounds(vg,0,0,fuentes[i],nullptr,b);
            const float w=b[2]-b[0]+24;
            violet::Shape(vg,{cx,cy+2,w,28},14);
            if(panel_sel==i){nvgFillColor(vg,violet::Accent());nvgFill(vg);}
            else{nvgStrokeColor(vg,i==0?violet::Accent():violet::Line());nvgStrokeWidth(vg,1.5f);nvgStroke(vg);}
            gfx::drawText(vg,cx+w/2,cy+16,15,panel_sel==i?violet::OnAccent():i==0?violet::Accent():muted,fuentes[i],NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
            cx+=w+10;
        }
        char v[64];std::snprintf(v,sizeof(v),n==1?TR("Ver el juego"):TR("Ver los %zu"),n);
        const auto ver=ConBoton(Button::A,panel_sel>=0?TR("Abrir"):v);
        nexusdialog::Button(vg,{r.x+28,r.y+r.h-58,240,42},ver.c_str(),true);
        BoundedLine(vg,{r.x+284,r.y+r.h-58,r.w-312,42},15,muted,panel_sel<0?TR("→ para otra fuente  ·  el archivo original se queda"):TR("El archivo original se queda."));
        return;
    }
    PanelTitulo(vg,r.x+28,r.y+26,TR("Instalar desde"));
    nvgSave(vg);nvgTextLineHeight(vg,1.35f);
    gfx::drawTextBox(vg,r.x+28,r.y+62,17,r.w-56,muted,TR("Busca tus NSP, NSZ, XCI y XCZ y los muestra agrupados por juego, con su actualización y DLC. El archivo original se queda."));
    nvgRestore(vg);
    const bool usb=GetPolledData().usb_state==1;
    std::string du=!usb?TR("Sin conectar"):!dp_listo?TR("Revisando…"):std::to_string(dp_paquetes)+(dp_paquetes==1?TR(" NSP o XCI encontrado"):TR(" NSP y XCI encontrados"));
    Accesos(vg,r.x+28,r.y+128,r.w-56,170,{
        {view::MenuIcon::Usb,TR("USB"),du,violet::Accent(),!usb},
        {view::MenuIcon::Sd,TR("Tarjeta SD"),TR("Busca en toda la SD"),violet::AccentStrong()},
        {view::MenuIcon::MorePc,TR("Red de la casa"),TR("Desde tu PC por SMB o NFS"),violet::Lilac()}},panel_sel);
    const auto el=ConBoton(Button::A,panel_sel>=0?TR("Abrir"):TR("Elegir de dónde"));
    nexusdialog::Button(vg,{r.x+28,r.y+r.h-58,260,42},el.c_str(),true);
    if(panel_sel<0)BoundedLine(vg,{r.x+304,r.y+r.h-58,r.w-332,42},16,muted,TR("→ para ir directo a uno"));
}
void Menu::DibujarPanelArchivos(NVGcontext* vg,const Vec4& r){
    const auto fg=violet::Text(),muted=violet::Lilac();
    violet::Card(vg,r,false);Destacar(vg,r,violet::Accent());
    const auto lista=nexus::recientes::Cargar();
    if(lista.empty()){
        PanelTitulo(vg,r.x+28,r.y+26,TR("Abrir"));
        Accesos(vg,r.x+28,r.y+62,r.w-56,160,{
            {view::MenuIcon::Sd,TR("Tarjeta SD"),TR("Copia, corta, pega o borra"),violet::AccentStrong()},
            {view::MenuIcon::Usb,TR("USB"),GetPolledData().usb_state==1?TR("Tus juegos y carpetas del disco"):TR("Sin conectar"),violet::Accent(),GetPolledData().usb_state!=1},
            {view::MenuIcon::MorePc,TR("Red de la casa"),TR("Carpetas compartidas de tu PC"),violet::Lilac()}},panel_sel);
    }else{
        PanelTitulo(vg,r.x+28,r.y+26,TR("Abiertas hace poco"));
        for(size_t i=0;i<lista.size();++i){
            const float y=r.y+62+i*42;const bool foco=panel_sel==int(i);
            if(foco){violet::Shape(vg,{r.x+18,y-4,r.w-36,38},8);nvgFillColor(vg,violet::PanelSelected());nvgFill(vg);nvgStrokeColor(vg,violet::Accent());nvgStrokeWidth(vg,2);nvgStroke(vg);}
            violet::Pill(vg,r.x+28+52,y+15,lista[i].usb?"USB":"SD",lista[i].usb?violet::Accent():violet::AccentStrong());
            const auto inf=carpetas_info.find(std::string(lista[i].usb?"U":"S")+lista[i].path);
            const bool sin_usb=lista[i].usb&&GetPolledData().usb_state!=1;
            const std::string cuenta=sin_usb?std::string(TR("Sin conectar")):inf!=carpetas_info.end()?inf->second:std::string();
            BoundedLine(vg,{r.x+96,y,r.w-124-(cuenta.empty()?0:150),30},19,sin_usb?muted:fg,lista[i].path);
            if(!cuenta.empty())BoundedLine(vg,{r.x+r.w-28-140,y,140,30},16,muted,cuenta,true);
        }
    }
    // Para revisar: lo que ya sabe el Inicio, sin escanear de nuevo.
    PanelTitulo(vg,r.x+28,r.y+240,TR("Para revisar"));
    const double gb=1024.0*1024*1024;
    struct Aviso{std::string texto,cifra;NVGcolor color;};
    std::vector<Aviso> avisos;
    const auto gbs=[&](u64 b){char t[32];std::snprintf(t,sizeof(t),"%.1f GB",double(b)/gb);return std::string(t);};
    if(const u64 restos=RestosUsb())avisos.push_back({TR("Restos de movimientos cancelados en el USB"),gbs(restos),violet::Gold()});
    if(medias_n){char t[96];std::snprintf(t,sizeof(t),medias_n==1?TR("1 instalación a medias"):TR("%zu instalaciones a medias"),medias_n);avisos.push_back({t,gbs(medias_b),violet::Gold()});}
    if(const u64 sueltos=SueltosSd())avisos.push_back({TR("Actualizaciones o DLC de juegos del USB en la SD"),gbs(sueltos),violet::Accent()});
    if(ocultos_n){char t[96];std::snprintf(t,sizeof(t),ocultos_n==1?TR("1 archivo ._ de macOS en el USB"):TR("%zu archivos ._ de macOS en el USB"),ocultos_n);avisos.push_back({t,TR("no molestan"),muted});}
    float y=r.y+272;
    if(avisos.empty())BoundedLine(vg,{r.x+28,y,r.w-56,28},19,violet::Accent(),dp_listo?TR("Todo limpio"):TR("Revisando…"));
    for(size_t i=0;i<std::min<size_t>(3,avisos.size());++i,y+=29){
        BoundedLine(vg,{r.x+28,y,r.w-56-150,26},17,fg,avisos[i].texto);
        BoundedLine(vg,{r.x+r.w-28-140,y,140,26},17,avisos[i].color,avisos[i].cifra,true);
    }
    const auto ab=ConBoton(Button::A,panel_sel>=0?TR("Abrir"):TR("Abrir archivos"));
    nexusdialog::Button(vg,{r.x+28,r.y+r.h-58,260,42},ab.c_str(),true);
    if(panel_sel<0)BoundedLine(vg,{r.x+304,r.y+r.h-58,r.w-332,42},16,muted,
        (medias_n||RestosUsb())?TR("Se limpia en Ayuda y opciones › Tu USB › Reparar"):lista.empty()?TR("→ para ir directo a uno"):TR("→ para elegir una carpeta"));
}
void Menu::DibujarPanelMas(NVGcontext* vg,const Vec4& r){
    const auto fg=violet::Text(),muted=violet::Lilac();
    violet::Card(vg,r,false);Destacar(vg,r,violet::Accent());
    const float gap=12,cw=(r.w-56-gap)/2,ch=96;
    for(int i=0;i<6;++i){
        const Vec4 c{r.x+28+(i%2)*(cw+gap),r.y+22+(i/2)*(ch+gap),cw,ch};
        violet::Card(vg,c,panel_sel==i,true);
        IconoCirculo(vg,kMasIconos[i],c.x+14,c.y+(ch-44)/2,44);
        TituloTarjeta(vg,{c.x+72,c.y+18,c.w-86,30},19,fg,TR(kMasNombres[i]));
        BoundedLine(vg,{c.x+72,c.y+50,c.w-86,26},16,muted,TR(kMasTextos[i]));
    }
    const auto ab=ConBoton(Button::A,panel_sel>=0?TR("Abrir"):TR("Abrir Más"));
    nexusdialog::Button(vg,{r.x+28,r.y+r.h-58,220,42},ab.c_str(),true);
    if(panel_sel<0)BoundedLine(vg,{r.x+264,r.y+r.h-58,r.w-292,42},16,muted,TR("→ para elegir"));
}
void Menu::DibujarJugarUsb(NVGcontext* vg,const Vec4& r,bool grande,bool focus){
    const auto fg=violet::Text(),muted=violet::Lilac();
    const auto p=GetPolledData();
    const double gb=1024.0*1024*1024;
    const float x=r.x,y=r.y,w=r.w,h=r.h;
    violet::Card(vg,r,focus);
    if(grande)Destacar(vg,r,violet::Accent());
    MenuIcon(vg,view::MenuIcon::Usb,x+22,y+20,grande?48:40,grande||focus?violet::Accent():muted);
    const float tx=x+(grande?84:74);
    violet::TitleText(vg,tx,y+(grande?30:26),grande?26:22,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,TR("NSP y XCI desde USB"));
    if(grande)violet::Pill(vg,x+w-22,y+44,"Direct Play",violet::Accent());
    nvgSave(vg);nvgTextLineHeight(vg,1.35f);
    gfx::drawTextBox(vg,x+24,y+84,grande?18:16,w-48,muted,TR("Tus NSP y XCI no hace falta instalarlos: el juego se abre directo desde su archivo en el USB."));
    nvgRestore(vg);
    const auto ver_usb=ConBoton(Button::X,TR("Ver el USB"));
    const float by=y+h-60;
    const auto estado=[&](const char* titulo,const char* detalle){
        BoundedLine(vg,{x+24,y+150,w-48,32},grande?24:20,fg,titulo);
        nvgSave(vg);nvgTextLineHeight(vg,1.35f);
        gfx::drawTextBox(vg,x+24,y+190,grande?17:16,w-48,muted,detalle);
        nvgRestore(vg);
    };
    if(p.usb_state==0){estado(TR("Buscando el USB…"),"");return;}
    if(p.usb_state!=1){
        // Sin USB: lo que ya está en el HOME o, si no hay nada, cómo empezar.
        if(grande&&!dp_juegos.empty()){
            char t[96];const size_t n=dp_juegos.size();
            std::snprintf(t,sizeof(t),n==1?TR("1 juego del USB está en tu HOME"):TR("%zu juegos del USB están en tu HOME"),n);
            estado(t,TR("Se abren cuando el USB está conectado. Conéctalo para jugarlos o agregar más."));
            // Tarjetas como las de «nuevos»: portada, nombre y de dónde se abre.
            const size_t cols=3;const float gap=12,tw=(w-48-gap*(cols-1))/cols,ty=y+246,th=y+h-24-ty;
            size_t i=0;
            for(const u64 id:dp_juegos){
                if(i==cols)break;
                const Vec4 c{x+24+i*(tw+gap),ty,tw,th};
                violet::Card(vg,c,false,true);
                if(i+1==cols&&dp_juegos.size()>cols){
                    char m[48];std::snprintf(m,sizeof(m),TR("y %zu más"),dp_juegos.size()-(cols-1));
                    gfx::drawText(vg,c.x+c.w/2,c.y+c.h/2,20,muted,m,NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
                    break;
                }
                const float is=std::min(72.f,c.h-20);
                Portada(vg,c.x+10,c.y+10,is,id,8);
                const float nx2=c.x+10+is+10;
                nvgSave(vg);nvgIntersectScissor(vg,nx2,c.y+8,c.x+c.w-8-nx2,is-14);nvgTextLineHeight(vg,1.2f);
                {   // Sin nombre legible (todavía sin cargar o sin datos): «Juego del USB», no su número.
                    auto n=NombreVisible(id);char hex[17];std::snprintf(hex,sizeof(hex),"%016lX",id);
                    if(n==hex)n=TR("Juego del USB");
                    gfx::drawTextBox(vg,nx2,c.y+10,16,c.x+c.w-10-nx2,fg,n.c_str());
                }
                nvgRestore(vg);
                const auto k=dp_tipo.find(id);
                BoundedLine(vg,{nx2,c.y+10+is-20,c.x+c.w-10-nx2,20},14,violet::Accent(),k!=dp_tipo.end()&&!k->second.empty()&&k->second!="-"?k->second:std::string("NSP/XCI"));
                ++i;
            }
            return;
        }
        estado(TR("Conecta el USB"),TR("Así se empieza:"));
        if(!grande)return;
        const char* pasos[]={"Copia tus NSP o XCI al USB desde la PC, una carpeta por juego","Conecta el USB a la consola","Agrégalos al HOME desde aquí y juégalos sin instalar"};
        const float gap=14,cw=(w-48-gap*2)/3,ch=h-232-24;
        for(int i=0;i<3;++i){
            const Vec4 c{x+24+i*(cw+gap),y+232,cw,ch};
            violet::Card(vg,c,false,true);
            const auto n=std::to_string(i+1);
            violet::Title(vg,c.x+16,c.y+14,40,violet::Accent(),n.c_str());
            nvgSave(vg);nvgTextLineHeight(vg,1.3f);
            gfx::drawTextBox(vg,c.x+16,c.y+70,17,c.w-32,fg,TR(pasos[i]));
            nvgRestore(vg);
        }
        return;
    }
    if(!dp_listo){estado(TR("Buscando juegos en el USB…"),"");return;}
    if(dp_nuevos.empty()){
        if(const size_t n=DpJugables()){
            char t[96];std::snprintf(t,sizeof(t),n==1?TR("1 juego ya está en el HOME"):TR("%zu juegos ya están en el HOME"),n);
            estado(t,TR("Se abren desde su NSP o XCI, sin instalar. Aquí les agregas una actualización o DLC."));
            const auto adm=ConBoton(Button::A,TR("Administrar"));
            nexusdialog::Button(vg,{x+24,by,std::min((w-60)/2,200.f),42},adm.c_str(),focus);
            nexusdialog::Button(vg,{x+36+std::min((w-60)/2,200.f),by,std::min((w-60)/2,200.f),42},ver_usb.c_str(),false);
            return;
        }
        if(dp_paquetes)estado(TR("Todos los del USB ya están en el HOME"),TR("Copia más juegos al USB y aparecen aquí."));
        else estado(TR("No hay NSP ni XCI en el USB"),TR("Cópialos desde la PC, una carpeta por juego con su actualización y DLC."));
        nexusdialog::Button(vg,{x+24,by,std::min(w-48,240.f),42},ver_usb.c_str(),false);
        return;
    }
    const auto n=std::to_string(dp_nuevos.size());
    violet::Title(vg,x+24,y+132,46,violet::Accent(),n.c_str());
    const float nx=x+24+violet::TitleWidth(vg,46,n.c_str())+14;
    BoundedLine(vg,{nx,y+134,x+w-24-nx,26},19,fg,dp_nuevos.size()==1?TR("juego del USB todavía no está en el HOME"):TR("juegos del USB todavía no están en el HOME"));
    BoundedLine(vg,{nx,y+160,x+w-24-nx,22},15,muted,TR("Para jugarlos, agrégalos: Nexus les crea su acceso en el HOME."));
    const size_t cols=3;const float gap=12,tw=(w-48-gap*(cols-1))/cols,th=h-60-196-12;
    for(size_t i=0;i<std::min(cols,dp_nuevos.size());++i){
        const Vec4 t{x+24+i*(tw+gap),y+196,tw,th};
        violet::Card(vg,t,false,true);
        if(i+1==cols&&dp_nuevos.size()>cols){
            char m[48];std::snprintf(m,sizeof(m),TR("y %zu más"),dp_nuevos.size()-(cols-1));
            gfx::drawText(vg,t.x+t.w/2,t.y+t.h/2,20,muted,m,NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
            continue;
        }
        const auto& u=dp_nuevos[i];
        // Ícono real del juego (leído del NSP/XCI) a la izquierda y su nombre al lado.
        const float is=std::min(72.f,t.h-34);
        int img=0;
        if(!u.icono.empty()){
            auto it=dp_img.find(u.path);
            if(it==dp_img.end()){
                const auto dec=ImageLoadIcon(u.icono);
                it=dp_img.emplace(u.path,dec.data.empty()?0:nvgCreateImageRGBA(vg,dec.w,dec.h,0,dec.data.data())).first;
            }
            img=it->second;
        }
        if(img>0)gfx::drawImage(vg,t.x+10,t.y+10,is,is,img,8);
        else MenuIcon(vg,view::MenuIcon::Usb,t.x+10+(is-30)/2,t.y+10+(is-30)/2,30,violet::Accent());
        const float nx2=t.x+10+is+10;
        nvgSave(vg);nvgIntersectScissor(vg,nx2,t.y+8,t.x+t.w-8-nx2,is+4);nvgTextLineHeight(vg,1.2f);
        gfx::drawTextBox(vg,nx2,t.y+10,16,t.x+t.w-10-nx2,fg,u.nombre.c_str());
        nvgRestore(vg);
        if(u.port)gfx::drawText(vg,t.x+12,t.y+t.h-12,14,violet::Gold(),TR("Port · se instala"),NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);
        else{
            char sz[32];std::snprintf(sz,sizeof(sz),"%.1f GB",double(u.bytes)/gb);
            gfx::drawText(vg,t.x+12,t.y+t.h-12,14,muted,sz,NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);
        }
    }
    char a[96];
    if(dp_nuevos.size()==1)std::snprintf(a,sizeof(a),"%s",TR("Agregar al HOME"));
    else std::snprintf(a,sizeof(a),TR("Agregar los %zu al HOME"),dp_nuevos.size());
    const auto agregar=ConBoton(Button::A,a);
    nexusdialog::Button(vg,{x+24,by,320,42},agregar.c_str(),focus);
    nexusdialog::Button(vg,{x+356,by,220,42},ver_usb.c_str(),false);
}
void Menu::DibujarLiberarSd(NVGcontext* vg,const Vec4& r,bool grande,bool focus){
    const auto fg=violet::Text(),muted=violet::Lilac();
    const auto p=GetPolledData();
    const double gb=1024.0*1024*1024;
    // En el tablero, el cuerpo baja un poco: arriba va el círculo del ícono.
    const float x=r.x,y=r.y+(grande?14:0),w=r.w,h=r.h;
    violet::Card(vg,r,focus);
    if(grande){
        IconoCirculo(vg,view::MenuIcon::Sd,x+24,r.y+22,52);
        TituloTarjeta(vg,{x+90,r.y+22,w-90-150,52},23,fg,TR("Pasar juegos al USB"));
    }else{
        MenuIcon(vg,view::MenuIcon::Sd,x+22,y+20,40,focus?violet::AccentStrong():muted);
        violet::TitleText(vg,x+74,y+26,22,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,TR("Pasar juegos al USB"));
    }
    if(grande&&p.sd_valid&&p.sd_total>1&&double(p.sd_free)/double(p.sd_total)<0.15)violet::Pill(vg,x+w-24,r.y+48,TR("Libera la SD"),violet::Accent());
    if(!p.sd_valid||p.sd_total<=1){BoundedLine(vg,{x+24,y+90,w-48,30},18,muted,TR("No se pudo leer el espacio de la SD."));return;}
    const double usado=1.0-double(p.sd_free)/double(p.sd_total);
    char t[160];std::snprintf(t,sizeof(t),TR("La SD está al %d %%"),int(usado*100+0.5));
    BoundedLine(vg,{x+24,y+78,w-48,28},18,fg,t);
    violet::Shape(vg,{x+24,y+112,w-48,8},4);nvgFillColor(vg,violet::Track());nvgFill(vg);
    violet::Shape(vg,{x+24,y+112,float((w-48)*std::clamp(usado,0.0,1.0)),8},4);nvgFillColor(vg,grande?violet::AccentStrong():usado>=0.85?violet::Gold():violet::Accent());nvgFill(vg);
    const auto sg=CalcularSugerencia();
    const bool y_libre=!por_agregar&&!CierresNuevos()&&!RestosUsb()&&!SueltosSd();
    const auto boton=ConBoton(y_libre?Button::Y:Button::A,TR("Elegir y pasar"));
    const float by=r.y+h-(grande?66:60);
    // No se pierde nada: se copia, se comprueba y recién ahí se quita de la SD.
    // Con botón va a su lado, centrado en su alto; sin botón, abajo a la izquierda.
    const auto nota=[&](bool con_boton){
        if(!grande){BoundedLine(vg,{x+24,by-30,w-48,24},14,muted,TR("No pierdes nada: el juego cambia de lugar y se juega igual."));return;}
        const char* txt=TR("No pierdes nada: se copia al USB, se comprueba y recién ahí se quita de la SD.");
        const float bw=std::min(w-48,260.f);
        const float tx=con_boton?x+24+bw+20:x+24,tw=x+w-24-tx;
        nvgSave(vg);nvgFontSize(vg,15);nvgTextAlign(vg,NVG_ALIGN_LEFT|NVG_ALIGN_TOP);nvgTextLineHeight(vg,1.3f);
        float b[4]{};nvgTextBoxBounds(vg,0,0,tw,txt,nullptr,b);
        const float th=b[3]-b[1];
        gfx::drawTextBox(vg,tx,con_boton?by+(42-th)/2:by+42-th,15,tw,muted,txt);
        nvgRestore(vg);
    };
    const size_t filas_max=grande?(h>480?3:2):2;   // con aviso abajo, la tarjeta es más baja
    // Cuándo lo abriste por última vez, del registro de juego.
    const auto cuando=[&](u64 id)->std::string{
        for(const auto& j:sug_juegos)if(j.id==id){
            if(!j.minutos_ok)return TR("Sin fecha de juego");
            return std::string(TR("Lo abriste "))+nexusapp::diag::Hace(u64(std::time(nullptr))-u64(j.minutos)*60);
        }
        return {};
    };
    const auto lista=[&](const std::vector<std::pair<u64,u64>>& filas,float ly){
        const float paso=grande?50:34,is=grande?42:28;
        for(size_t i=0;i<std::min(filas_max,filas.size());++i){
            const float fy=ly+i*paso;
            char g[32];std::snprintf(g,sizeof(g),"%.1f GB",double(filas[i].second)/gb);
            Portada(vg,x+24,fy,is,filas[i].first,grande?8:5);
            if(grande){
                BoundedLine(vg,{x+24+is+14,fy-2,w-48-is-14-110,24},19,fg,NombreVisible(filas[i].first));
                BoundedLine(vg,{x+24+is+14,fy+22,w-48-is-14-110,20},14,muted,cuando(filas[i].first));
                BoundedLine(vg,{x+w-24-100,fy+4,100,28},19,fg,g,true);
            }else{
                BoundedLine(vg,{x+62,fy,w-48-138,28},16,fg,NombreVisible(filas[i].first));
                BoundedLine(vg,{x+w-24-100,fy,100,28},16,muted,g,true);
            }
        }
    };
    const auto bytes_de=[&](u64 id){for(const auto& j:sug_juegos)if(j.id==id)return j.sd;return u64(0);};
    if(sg.caso==1||(sg.caso==2&&!sg.ids.empty())){
        char cifra[32];std::snprintf(cifra,sizeof(cifra),"%.1f GB",double(sg.bytes)/gb);
        const size_t n=sg.ids.size();
        // Qué ganas y cómo queda: «28.2 GB  la SD quedaría al 83 %» y debajo «se liberan en la SD si pasas estos 3 juegos al USB».
        const int despues=int((1.0-double(p.sd_free+sg.bytes)/double(p.sd_total))*100+0.5);
        // Opción A (Emilio, 14-dic-2026): la cifra es la sugerencia y se dice que es solo una parte.
        // Sin cifra total: los ports y otras carpetas no entran en esta cuenta.
        std::snprintf(t,sizeof(t),"%s",n==1?TR("Pesa mucho y lo abres poco · puedes elegir otros también"):TR("Pesan mucho y los abres poco · puedes elegir otros también"));
        char q[64];std::snprintf(q,sizeof(q),TR("la SD quedaría al %d %%"),std::max(0,despues));
        std::vector<std::pair<u64,u64>> filas;for(const u64 id:sg.ids)filas.push_back({id,bytes_de(id)});
        if(grande){
            // Tablero: la cifra grande y la frase debajo; hay alto de sobra.
            // «Sugeridos para pasar / 28.2 GB / pesan mucho… en total puedes pasar 134 GB»,
            // y a la derecha de la cifra cómo queda la SD.
            BoundedLine(vg,{x+24,y+136,w-48,24},17,fg,n==1?TR("Sugerido para pasar"):TR("Sugeridos para pasar"));
            violet::Title(vg,x+24,y+166,60,violet::AccentStrong(),cifra);
            const float qx=x+24+violet::TitleWidth(vg,60,cifra)+22;
            {nvgSave(vg);nvgFontSize(vg,15);float qb[4]{};nvgTextBounds(vg,0,0,q,nullptr,qb);nvgRestore(vg);
             violet::Pill(vg,qx+(qb[2]-qb[0])+20,y+196,q,violet::AccentStrong());}
            BoundedLine(vg,{x+24,y+228,w-48,26},17,muted,t);
            lista(filas,y+272);
        }else{
            violet::Title(vg,x+24,y+136,40,violet::AccentStrong(),cifra);
            const float nx=x+24+violet::TitleWidth(vg,40,cifra)+14;
            BoundedLine(vg,{nx,y+138,x+w-24-nx,40},17,muted,t);
            lista(filas,y+192);
        }
        if(sg.caso==2){
            // Sin USB: en lugar del botón, qué falta para pasarlos.
            MenuIcon(vg,view::MenuIcon::Usb,x+24,by+5,32,violet::Accent());
            BoundedLine(vg,{x+66,by,w-90,42},18,fg,TR("Conecta el USB para pasarlos"));
            return;
        }
        nexusdialog::Button(vg,{x+24,by,std::min(w-48,260.f),42},boton.c_str(),focus);
        nota(true);
        return;
    }
    if(sg.caso==0){
        char libres[32];std::snprintf(libres,sizeof(libres),"%.1f GB",double(p.sd_free)/gb);
        violet::Title(vg,x+24,y+136,40,violet::Accent(),libres);
        const float nx=x+24+violet::TitleWidth(vg,40,libres)+14;
        BoundedLine(vg,{nx,y+138,x+w-24-nx,40},17,muted,TR("libres  ·  todo en orden"));
        std::vector<std::pair<u64,u64>> filas;
        for(const auto& j:sug_juegos)if(j.sd&&!j.fuera)filas.push_back({j.id,j.sd});
        std::sort(filas.begin(),filas.end(),[](const auto& a,const auto& b){return a.second>b.second;});
        if(!filas.empty()){
            BoundedLine(vg,{x+24,y+186,w-48,24},15,muted,TR("Los que más ocupan en la SD"));
            lista(filas,y+212);
        }
        const bool con=p.usb_state==1&&!filas.empty();
        if(con)nexusdialog::Button(vg,{x+24,by,std::min(w-48,260.f),42},boton.c_str(),focus);
        nota(con);
        return;
    }
    const bool revisando=sg.caso==3||(sg.caso==2&&!sug_listo);
    const char* m=sg.caso==2&&!sug_listo?TR("Revisando qué juegos conviene mover…"):
        sg.caso==2?TR("No hay juegos para proponer: los de la SD los abriste hace poco. Elige en Tus juegos."):
        sg.caso==3?TR("Revisando qué juegos conviene mover…"):
        sg.caso==4?TR("No hay juegos para proponer: los de la SD los abriste hace poco. Elige en Tus juegos."):
        TR("El USB no tiene espacio para ningún juego de la SD. Libera espacio en el USB.");
    nvgSave(vg);nvgTextLineHeight(vg,1.35f);
    gfx::drawTextBox(vg,x+24,y+144,grande?20:18,w-48,sg.caso>=4?violet::Gold():fg,m);
    nvgRestore(vg);
    if(revisando){
        // Barra de la revisión en segundo plano: así se ve que está trabajando.
        const u32 t=sug_total,hh=sug_hechos;
        const float bw=w-48,yb=y+(grande?196:186);
        violet::Shape(vg,{x+24,yb,bw,8},4);nvgFillColor(vg,violet::Track());nvgFill(vg);
        if(t){
            violet::Shape(vg,{x+24,yb,std::max(8.f,bw*std::clamp(float(hh)/float(t),0.f,1.f)),8},4);nvgFillColor(vg,violet::Accent());nvgFill(vg);
            char c[64];std::snprintf(c,sizeof(c),TR("%u de %u juegos de la SD"),unsigned(std::min(hh+1,t)),unsigned(t));
            BoundedLine(vg,{x+24,yb+16,bw,22},15,muted,c);
        }else{
            // Antes de saber cuántos son: un tramo que se mueve.
            const float k=float((armGetSystemTick()/(armGetSystemTickFreq()/1000))%1600)/1600.f;
            const float seg=bw*0.25f,px=x+24+(bw-seg)*(k<0.5f?k*2:2-k*2);
            violet::Shape(vg,{px,yb,seg,8},4);nvgFillColor(vg,violet::Accent());nvgFill(vg);
            BoundedLine(vg,{x+24,yb+16,bw,22},15,muted,TR("Buscando los juegos de la SD…"));
        }
    }
    if(sg.caso==4)nexusdialog::Button(vg,{x+24,by,std::min(w-48,260.f),42},boton.c_str(),focus);
    nota(sg.caso==4);
}
void Menu::MoverVarios(std::vector<u64> ids){
    if(ids.empty())return;
    DetenerDetalles();
    struct Estado{size_t hechos{};u64 bytes{};std::string fallo,nombre_fallo;int viaja{-1};};
    auto e=std::make_shared<Estado>();
    std::vector<std::string> nombres;for(const u64 id:ids)nombres.push_back(NombreSug(id));
    const s64 sd_antes=GetPolledData().sd_free;
    auto huella=std::make_shared<nexusapp::diag::HuellaUsb>();
    App::Push<ProgressBox>(0,TR("Moviendo juegos al USB"),nombres.front(),[ids,nombres,e,huella](ProgressBox* p)->Result{
        *huella=nexusapp::diag::TomarHuella();
        for(size_t i=0;i<ids.size();++i){
            R_TRY(p->ShouldExitResult());
            char t[200];std::snprintf(t,sizeof(t),TR("Moviendo %zu de %zu  ·  %s"),i+1,ids.size(),nombres[i].c_str());
            // Entre un juego y otro la pantalla del traspaso se queda fija (sin la ventana chica).
            if(i)p->TraspasoTerminando(t);else p->NewTransfer(t);
            // Cada juego se vuelve a revisar justo antes de moverlo: la lista de Inicio no es prueba.
            nexusapp::Game g;nexusapp::TransferReport rep;
            Result rc=nexusapp::InspectGame(p,ids[i],g);
            // Un port se mueve con su carpeta (el motor de ports), no como juego instalado.
            if(R_SUCCEEDED(rc)&&!g.forwarder_path.empty()){
                nexus::port::Plan plan;nexus::port::Report prep;std::string detalle;
                rc=nexusapp::PreparePortTransfer(p,g,true,plan,detalle);
                if(R_SUCCEEDED(rc))rc=nexusapp::TransferPort(p,plan,prep);
                if(R_FAILED(rc)){e->nombre_fallo=nombres[i];e->fallo=detalle;return rc;}
                ++e->hechos;e->bytes+=plan.bytes;continue;
            }
            if(R_SUCCEEDED(rc)&&(g.faltan||!g.location_checked||!g.bytes[size_t(Target::Sd)]))rc=nexus::Invalid;
            if(R_SUCCEEDED(rc))rc=nexusapp::TransferGame(p,ids[i],Target::Sd,Target::Usb,true,rep);
            if(R_FAILED(rc)){e->nombre_fallo=nombres[i];e->fallo=rep.Message();return rc;}
            ++e->hechos;e->bytes+=g.bytes[size_t(Target::Sd)];
            if(const auto b=nexusapp::RefreshHomeBadgeFor(ids[i]);R_FAILED(b))nexus::Log("home-badge-after-move",b,ids[i]);
        }
        // Como al mover uno: su permiso se guarda en el USB para que viaje a otra consola.
        if(PrepararAlMover()&&!App::IsApplet()){
            p->TraspasoTerminando(TR("Preparando para otra consola"));
            nexusapp::UsbImportScan scan;nexusapp::UsbTicketPreparePlan plan;nexusapp::UsbTicketPrepareResult res;
            Result r=nexusapp::ScanUsbImports(p,scan);
            if(R_SUCCEEDED(r)&&scan.complete)r=nexusapp::PlanUsbTicketPreparation(p,scan,plan);
            if(R_SUCCEEDED(r)&&plan.complete&&plan.tickets_to_save)r=nexusapp::PrepareUsbTickets(p,plan,res);
            e->viaja=R_SUCCEEDED(r)?1:0;
            if(R_FAILED(r))nexus::Log("preparar-al-mover",r,0);
            // Qué encontró al preparar: sin esto, un juego que no quedó listo para otra consola no deja rastro.
            nexus::Log("preparar-al-mover-revision",r,(u64(scan.complete)<<32)|u64(plan.complete)<<31|u64(plan.tickets_to_save)<<16|u64(res.saved));
        }
        return 0;
    },[this,e,total=ids.size(),sd_antes,huella](Result rc){
        refresh_pending=true;sug_listo=false;sug_intentada=false;
        const double gb=1024.0*1024*1024;
        if(R_FAILED(rc)){
            std::string t=nexusapp::diag::ExplicarCorteUsb(*huella,rc);
            if(!t.empty())t+="\n\n";
            if(e->hechos){char b[160];std::snprintf(b,sizeof(b),TR("Se movieron %zu de %zu juegos (%.1f GB liberados en la SD). "),e->hechos,total,double(e->bytes)/gb);t+=b;}
            if(!e->nombre_fallo.empty())t+=e->nombre_fallo+TR(" no se movió y sigue completo en la SD.");
            else t+=TR("Se detuvo antes de seguir con el próximo juego.");
            if(!e->fallo.empty())t+="\n\n"+e->fallo;
            Report(rc,t);return;
        }
        char f[64];std::snprintf(f,sizeof(f),TR("Liberaste %.1f GB"),double(e->bytes)/gb);
        char d[300];std::snprintf(d,sizeof(d),TR("La SD pasó de %.1f a %.1f GB libres. %s desde el HOME, con el USB conectado."),
            double(sd_antes)/gb,double(sd_antes+s64(e->bytes))/gb,total==1?TR("El juego se abre igual"):TR("Los juegos se abren igual"));
        App::Push<PantallaListo>(true,f,d,e->viaja==1?(total==1?TR("También quedó listo para llevarlo a otra consola."):TR("También quedaron listos para llevarlos a otra consola.")):"");
    });
}
void Menu::RecogerDetalles(){
    std::vector<nexusapp::Game> listos;
    mutexLock(&det_mutex);listos.swap(det_out);mutexUnlock(&det_mutex);
    if(listos.empty())return;
    const auto key=Elegido()?Elegido()->CacheKey():std::string{};
    for(const auto& g:listos)det_cache[g.id]=g;
    for(auto& g:listos){
        for(auto& row:games)if(row.id==g.id && row.homebrew_path.empty()){
            g.name=row.name;row=std::move(g);break;
        }
    }
    ArmarVista();
    const auto it=std::find_if(vista.begin(),vista.end(),[&](size_t i){return i<games.size()&&games[i].CacheKey()==key;});
    if(it!=vista.end())selected=size_t(it-vista.begin());
    actions_dirty=true;
}
bool Menu::PasaFiltro(const nexusapp::Game& g,int f) const{
    const bool atajo=!g.homebrew_path.empty()||!g.forwarder_path.empty();
    const bool en_usb=!g.homebrew_path.empty()||(!g.forwarder_path.empty()&&g.usb_forwarder)||g.usb_sin_conectar||
        (g.forwarder_path.empty()&&(g.location_checked?g.bytes[2]!=0:g.badge_state==1));
    // Sin revisar y sin marca de USB: casi seguro en la SD (o en la consola).
    const bool en_sd=(!g.forwarder_path.empty()&&!g.usb_forwarder)||
        (!atajo&&(g.location_checked?g.bytes[0]!=0:g.badge_state==0));
    // Un port (acceso a un juego en /switch) es un juego más para el usuario: va en
    // Juegos y se mueve igual. Apps reúne solo herramientas y accesos del sistema.
    const bool port=!g.forwarder_path.empty()&&!Protegido(g);
    switch(f){
        case 1:return !atajo||port;
        case 2:return en_sd;
        case 3:return en_usb;
        case 4:return atajo&&!port;
        case 5:return dp_juegos.contains(g.id);
        default:return true;
    }
}
// Lo que se queda en la SD sí o sí (herramientas, apps del sistema, IDs que el USB no abre).
static bool Fijo(const nexusapp::Game& g){return Protegido(g)||NoVaAlUsb(g);}
bool Menu::Visible(const nexusapp::Game& g,int f) const{
    // En «Apps» se ve todo: es justamente donde están las herramientas.
    return PasaFiltro(g,f)&&!(ocultar_fijos&&f!=4&&Fijo(g));
}
static constexpr const char* kPrefsTusJuegos="sdmc:/config/nexusmanager/tus-juegos.txt";
void Menu::CargarPrefs(){
    if(prefs_cargadas)return;
    prefs_cargadas=true;
    if(FILE* f=std::fopen(kPrefsTusJuegos,"rb")){
        char l[64];int v=0;
        while(std::fgets(l,sizeof(l),f)){
            if(std::sscanf(l,"orden=%d",&v)==1&&v>=0&&v<=3)orden_tj=v;
            else if(std::sscanf(l,"ocultar=%d",&v)==1)ocultar_fijos=v!=0;
        }
        std::fclose(f);
    }
}
void Menu::GuardarPrefs(){
    if(FILE* f=std::fopen(kPrefsTusJuegos,"wb")){std::fprintf(f,"orden=%d\nocultar=%d\n",orden_tj,ocultar_fijos?1:0);std::fclose(f);}
}
// Cuándo se abrió cada juego (registro de juego de la consola), para «Menos usados».
void Menu::CargarUso(){
    if(uso_cargado)return;
    uso_cargado=true;
    std::vector<u64> ids;for(const auto& g:games)if(g.id&&g.homebrew_path.empty())ids.push_back(g.id);
    if(ids.empty()||R_FAILED(pdmqryInitialize()))return;
    for(size_t i=0;i<ids.size();i+=32){
        const size_t k=std::min<size_t>(32,ids.size()-i);
        PdmLastPlayTime t[32]{};s32 total=0;
        if(R_FAILED(pdmqryQueryLastPlayTime(true,t,ids.data()+i,s32(k),&total)))continue;
        for(s32 j=0;j<total&&j<s32(k);++j)if(t[j].flag)uso[t[j].application_id]=t[j].last_played_minutes;
    }
    pdmqryExit();
}
void Menu::ArmarVista(){
    CargarPrefs();
    vista.clear();
    for(size_t i=0;i<games.size();++i)if(Visible(games[i],filtro))vista.push_back(i);
    const auto total=[&](size_t i){const auto& g=games[i];return g.bytes[0]+g.bytes[1]+g.bytes[2];};
    if(orden_tj==1)std::stable_sort(vista.begin(),vista.end(),[&](size_t a,size_t b){return total(a)>total(b);});
    else if(orden_tj==2){
        CargarUso();
        // El que hace más que no se abre, primero; sin registro, al final.
        const auto hace=[&](size_t i)->s64{const auto it=uso.find(games[i].id);return it==uso.end()?-1:s64(it->second);};
        std::stable_sort(vista.begin(),vista.end(),[&](size_t a,size_t b){return hace(a)>hace(b);});
    }else if(orden_tj==3){
        const auto clave=[&](size_t i){std::string t=games[i].name;for(auto& c:t)c=(char)std::tolower((unsigned char)c);return t;};
        std::stable_sort(vista.begin(),vista.end(),[&](size_t a,size_t b){return clave(a)<clave(b);});
    }
    // «Mover varios al USB» arriba en Todos, Juegos y SD, si hay algo en la SD que se pueda mover.
    if(filtro<=2&&std::any_of(vista.begin(),vista.end(),[&](size_t i){return PasaFiltro(games[i],2)&&!Fijo(games[i])&&games[i].forwarder_path.empty();}))
        vista.insert(vista.begin(),kVarios);
    if(selected>=vista.size())selected=vista.empty()?0:vista.size()-1;
}
void Menu::OrdenarYMostrar(){
    const char* nombres[]={TR("Como están"),TR("Más pesados"),TR("Menos usados"),TR("Por nombre")};
    auto sb=std::make_unique<Sidebar>(TR("Ordenar y mostrar"),TR("Se recuerda para la próxima vez"),Sidebar::Side::RIGHT);
    for(int k=0;k<4;++k)sb->Add<SidebarEntryCallback>(std::string(k==orden_tj?"● ":"○ ")+nombres[k],[this,k]{
        orden_tj=k;GuardarPrefs();selected=0;ArmarVista();actions_dirty=true;},true);
    sb->Add<SidebarEntryCallback>(std::string(TR("Ocultar lo que no se puede mover: "))+(ocultar_fijos?TR("Sí"):TR("No")),[this]{
        ocultar_fijos=!ocultar_fijos;GuardarPrefs();selected=0;ArmarVista();actions_dirty=true;},true,
        TR("Herramientas y apps del sistema que se quedan en la SD. En el filtro Apps se siguen viendo."));
    App::Push(std::move(sb));
}
// Tus juegos › SD › «Mover varios al USB»: la misma pantalla que la franja de Inicio.
void Menu::AbrirVarios(){
    if(App::IsApplet()){Report(nexus::Unavailable,"Open Nexus Manager in full-memory mode (hold R while starting a game), not through Album.");return;}
    if(GetPolledData().usb_state!=1){App::Push<OptionBox>(TR("Conecta el USB\n\nPara mover juegos hace falta el USB conectado. No se cambió nada."),TR("Entendido"),[](auto){});return;}
    if(sug_running){if(sug_listo_hilo)RecogerRevision();else{EsperarRevision(0);return;}}
    if(sug_listo){AbrirLiberar(0);return;}
    DetenerDetalles();
    auto out=std::make_shared<std::vector<SugJuego>>();auto reg=std::make_shared<bool>(false);
    App::Push<ProgressBox>(0,TR("Revisando los juegos de la SD"),TR("Solo se lee; todavía no se mueve nada"),[out,reg](ProgressBox* p)->Result{
        std::atomic_bool parar{false};
        RevisarSd(parar,*out,*reg,p);
        return p->ShouldExitResult();
    },[this,out,reg](Result rc){
        if(R_FAILED(rc))return;
        sug_juegos=std::move(*out);sug_pdm_ok=*reg;sug_listo=true;sug_intentada=true;
        if(!title_service_ready&&R_SUCCEEDED(title::Init()))title_service_ready=true;
        AbrirLiberar(0);
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
void Menu::Report(Result rc,const std::string& text) {
    if(R_FAILED(rc)) App::PushErrorBox(rc,text);
    else App::Notify(text);
}
void Menu::ChooseSource(bool usb,u64 application_id,std::string game_name,bool direct){
    packages.Clear();usb_source=usb;package_game_id=application_id;package_game_name=std::move(game_name);direct_nsp=direct;
    generation=0;path="/";selected=0;page=Page::Files;ver_carpetas=false;encontrados.clear();Refresh();
}
void Menu::OpenDirectNsp(){
    if(App::IsApplet()){Report(nexus::Unavailable,"Open Nexus Manager in full-memory mode to add games to HOME."_nx);return;}
    ChooseSource(true,0,{},true);
}
void Menu::LeavePackageBrowser(){
    packages.Clear();
    if(package_game_id){
        page=Page::Installed;selected=0;
        for(size_t i=0;i<vista.size();++i)if(vista[i]<games.size()&&games[vista[i]].id==package_game_id){selected=i;break;}
        package_game_id=0;package_game_name.clear();
    }else{page=Page::Home;selected=direct_nsp?1:3;panel_sel=-1;}
    if(direct_nsp){DetenerSugerencia();sug_intentada=false;}
    direct_nsp=false;actions_dirty=true;
}
void Menu::Back(){
    actions_dirty=true;
    if(page==Page::Home&&panel_sel>=0){panel_sel=-1;return;}
    if(page==Page::ModFolders){
        if(path!="/"){auto pos=path.find_last_of('/');path=pos?path.substr(0,pos):"/";Refresh();}
        else {page=Page::Mods;Refresh();}return;
    }
    if(page==Page::Queue || page==Page::Results){page=Page::Files;selected=0;return;}
    if(page==Page::Files && ver_carpetas && path=="/" && !direct_nsp && !package_game_id){ver_carpetas=false;selected=0;Refresh();return;}
    if((page==Page::Files || page==Page::Homebrew) && path!="/") {
        const auto end=path.find_last_of('/');path=end?path.substr(0,end):"/";selected=0;Refresh();
    } else if(page==Page::Files && (direct_nsp || package_game_id)){
        LeavePackageBrowser();
    } else if(page==Page::Files && !packages.Empty()){
        App::Push<OptionBox>("Leave this source?\n\nThe selected-package queue will be cleared. No files will be deleted.","Stay","Clear queue + leave",0,[this](auto choice){if(choice && *choice==1){packages.Clear();page=Page::Home;selected=0;actions_dirty=true;}});
    } else if(page==Page::Homebrew || page==Page::Mods){selected=page==Page::Homebrew?2:4;page=Page::More;
    } else {
        // Al volver, el Inicio queda en la fila de donde venías.
        const size_t fila=page==Page::Installed?2:page==Page::More?5:page==Page::Files?3:0;
        page=Page::Home;selected=fila;panel_sel=-1;
    }
}
void Menu::Refresh(){
    DetenerDetalles();
    actions_dirty=true;
    CargarCierres();
    GetPolledData(true);
    const auto previous_index=selected;
    const auto previous_key=page==Page::Installed && Elegido()?Elegido()->CacheKey():std::string{};
    if(page!=Page::Installed)selected=0;
    if(page==Page::Mods){
        auto result=std::make_shared<std::vector<nexus::mods::Candidate>>();auto detail=std::make_shared<std::string>();auto gen=std::make_shared<u64>();const auto folder=mod_folder;
        App::Push<ProgressBox>(0,"Find USB mods",folder,[result,detail,gen,folder](ProgressBox* p){return nexus::mods::Find(p,folder,*result,*gen,*detail);},[this,result,detail,gen](Result rc){
            mods.clear();if(R_FAILED(rc)){Report(rc,*detail);return;}mods=std::move(*result);generation=*gen;
        },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
    } else if(page==Page::Installed){
        auto result=std::make_shared<std::vector<nexusapp::Game>>();
        App::Push<ProgressBox>(0,"Loading your games","Reading the game list; no full drive scan",[this,result](ProgressBox* p){
            if(!title_service_ready){R_TRY(title::Init());title_service_ready=true;}
            R_TRY(p->ShouldExitResult());
            return nexusapp::ScanGames(p,*result);
        },[this,result,previous_key,previous_index](Result rc){
            if(R_FAILED(rc)){Report(rc,"Installed scan failed; no content was changed.");return;}
            games=std::move(*result);det_completo=false;
            // Lo revisado antes en esta sesión entra ya hecho: cifras y orden quietos desde el principio.
            for(auto& row:games)if(row.homebrew_path.empty())if(const auto it=det_cache.find(row.id);it!=det_cache.end()){
                auto g=it->second;g.name=row.name;row=std::move(g);
            }
            uso_cargado=false;uso.clear();
            ArmarVista();
            const auto previous=std::find_if(vista.begin(),vista.end(),[&](size_t i){return i<games.size()&&games[i].CacheKey()==previous_key;});
            selected=previous!=vista.end()?size_t(previous-vista.begin()):vista.empty()?0:std::min(previous_index,vista.size()-1);
            if(abrir_juego){
                const auto it=std::find_if(vista.begin(),vista.end(),[&](size_t i){return i<games.size()&&games[i].id==abrir_juego;});
                if(it!=vista.end())selected=size_t(it-vista.begin());
                abrir_juego=0;
            }
            actions_dirty=true;
            for(const auto& [key,image]:icons)nvgDeleteImage(App::GetVg(),image);
            icons.clear();icon_checked.clear();
            // Nexus Bacán: revisa solo dónde está cada juego, sin esperar a que pulses A.
            IniciarDetalles();
            // The visible page queues names/icons in Update. Do not queue the
            // entire library ahead of the game the user is trying to select.
        },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
    } else if(VistaJuegos()){
        auto result=std::make_shared<std::vector<nexusapp::Item>>();
        auto info=std::make_shared<std::vector<Encontrado>>();
        auto gen=std::make_shared<u64>(generation);const auto usb=usb_source;
        App::Push<ProgressBox>(0,"Buscando juegos",usb?"USB":"Tarjeta SD",[result,info,gen,usb](ProgressBox* p){
            // Hasta 3 carpetas de profundidad; sin las del sistema ni las ocultas.
            size_t lecturas=0;
            std::function<Result(const std::string&,int)> carpeta=[&](const std::string& dir,int prof)->Result{
                R_TRY(p->ShouldExitResult());
                if(++lecturas>160)R_SUCCEED();
                std::vector<nexusapp::Item> items;
                if(const Result rc=nexusapp::ListFiles(usb,dir,items,*gen);R_FAILED(rc)){if(!prof)return rc;R_SUCCEED();}
                for(const auto& e:items)if(!e.directory&&!e.name.starts_with('.')&&nexus::batch::ValidEntry({e.name,e.path,e.size}))result->push_back(e);
                if(prof<3)for(const auto& e:items)if(e.directory&&!nexus::linked_folder::Excluded(e.name))R_TRY(carpeta(e.path,prof+1));
                R_SUCCEED();
            };
            R_TRY(carpeta("/",0));
            std::set<u64> instalados;
            if(R_SUCCEEDED(nsInitialize())){
                std::array<NsApplicationRecord,64> rec{};s32 off=0,n=0;
                do{
                    if(R_FAILED(nsListApplicationRecord(rec.data(),rec.size(),off,&n))||n<0)break;
                    for(s32 i=0;i<n;++i)instalados.insert(rec[i].application_id);
                    off+=n;
                }while(n==s32(rec.size())&&off<16384);
                nsExit();
            }
            // Agrupa por juego (ID del nombre; si no trae, por el nombre limpio).
            struct Fila{nexusapp::Item item;std::string clave,grupo;Encontrado e;};
            std::vector<Fila> filas;std::map<std::string,std::string> nombre_de;
            for(auto& it:*result){
                const u64 id=IdEnNombre(it.name);Fila f{it,{},{},{}};
                f.e.tipo=!id||(id&0x1FFFULL)==0?0:(id&0xFFFULL)==0x800?1:2;
                f.e.juego=NombreLimpio(it.name,true);
                f.clave=id?std::to_string(id&~0x1FFFULL):"n:"+nexus::files::Fold(f.e.juego);
                f.e.instalado=id&&instalados.contains(id&~0x1FFFULL);
                if(f.e.tipo==0||!nombre_de.contains(f.clave))nombre_de[f.clave]=f.e.juego;
                filas.push_back(std::move(f));
            }
            for(auto& f:filas)f.grupo=nombre_de[f.clave];
            std::stable_sort(filas.begin(),filas.end(),[](const Fila& a,const Fila& b){
                const auto ga=nexus::files::Fold(a.grupo),gb=nexus::files::Fold(b.grupo);
                return ga!=gb?ga<gb:a.clave!=b.clave?a.clave<b.clave:a.e.tipo!=b.e.tipo?a.e.tipo<b.e.tipo:a.item.name<b.item.name;});
            result->clear();
            for(size_t i=0;i<filas.size();++i){
                // La primera fila de cada juego lleva su nombre; las demás, el del archivo.
                filas[i].e.primero=!i||filas[i-1].clave!=filas[i].clave;
                if(filas[i].e.primero)filas[i].e.juego=filas[i].grupo;
                result->push_back(std::move(filas[i].item));info->push_back(std::move(filas[i].e));
            }
            return p->ShouldExitResult();
        },[this,result,info,gen](Result rc){
            files.clear();encontrados.clear();
            if(R_FAILED(rc)){packages.Clear();Report(rc,"No se pudo leer esta unidad. Probablemente se desconectó: vuelve a conectarla y abre Instalar otra vez. Si sigue conectada, pulsa X para ver las carpetas.");return;}
            generation=*gen;files=std::move(*result);encontrados=std::move(*info);
        },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
    } else if(page==Page::Files || page==Page::Homebrew || page==Page::ModFolders){
        encontrados.clear();
        auto result=std::make_shared<std::vector<nexusapp::Item>>();
        auto gen=std::make_shared<u64>(generation);
        const auto usb=usb_source;const auto folder=path;const bool homebrew=page==Page::Homebrew;
        App::Push<ProgressBox>(0,"Browse",usb?"USB (shared drive)":"SD card",[result,gen,usb,folder,homebrew](ProgressBox* p){
            R_TRY(homebrew?nexusapp::ListHomebrew(folder,*result,*gen,usb):nexusapp::ListFiles(usb,folder,*result,*gen));
            return p->ShouldExitResult();
        },[this,result,gen,homebrew,folder,usb](Result rc){
            files.clear();if(R_FAILED(rc)){packages.Clear();Report(rc,"Could not read this drive. Selections were cleared. Reconnect, then reopen the source from Nexus Manager.");return;}
            generation=*gen;files=std::move(*result);
            if(page==Page::ModFolders)std::erase_if(files,[](const auto& e){return !e.directory;});
            // .Spotlight, .Trashes, ._Juego.nsp…: cosas del sistema o de macOS, no juegos.
            if(page==Page::Files)std::erase_if(files,[](const auto& e){return e.name.starts_with('.');});
            if(page==Page::Files && (direct_nsp || package_game_id))std::erase_if(files,[](const auto& e){
                return !e.directory && (e.name.starts_with('.')||!nexus::package::Supported(e.path)||nexus::package::SplitPart(e.path));
            });
#if NEXUS_BUNDLED_PROBE
            if(homebrew && usb && folder=="/")files.insert(files.begin(),{"Run USB diagnostics","",0,false});
#endif
        },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
    } else if(page==Page::Cleanup) Reparar();
}
void Menu::ChooseInstall(const nexusapp::Item& item){
    const nexus::batch::Entry entry{item.name,item.path,item.size};
    if(item.directory || !nexus::batch::ValidEntry(entry)){
        Report(nexus::Invalid,"Select an NSP, XCI, NSZ or XCZ package.");return;
    }
    if(direct_nsp || package_game_id){ConfirmPackageLinks({entry});return;}
    auto sidebar=std::make_unique<Sidebar>("Where to install?","The original file is kept",Sidebar::Side::RIGHT);
    AddPackageLinkAction(*sidebar,{entry});
    for(auto target:{Target::Sd,Target::Internal,Target::Usb}){
        sidebar->Add<SidebarEntryCallback>(nexus::TargetName(target),[this,entry,target]{StartBatch(target,{entry});});
    }
    App::Push(std::move(sidebar));
}
void Menu::LaunchHomebrew(const nexusapp::Item& item,u64 gen){
    // Native applications have no hbloader next-NRO ABI. Stop BEFORE arming
    // the virtual-SD session; the existing explicit HOME shortcut is supported.
    if(envIsNso()){
        App::Push<OptionBox>("Standalone edition\n\nTo run USB homebrew, choose Create HOME shortcut, then open that shortcut from HOME.\n\nDirect launch is available in the NRO edition. No USB launch session was opened.","Back",[](auto){});return;
    }
    nexus_vsd::Profile profile{};
    if(!gen || item.directory || !nexus_vsd::Parse(item.path,profile)){
        App::Push<OptionBox>("NRO location not supported\n\nUse USB:/switch/<port>/<port>.nro for a normal USB-root layout, or USB:/homebrew/<profile>/sdmc/... for an isolated profile.\n\nKeep the port's data files with it. Paths must be under 256 bytes with no .. segments. No files were changed.","Back","OK",0,[](auto){});return;
    }
    auto result=std::make_shared<NexusVsdStatus>();
    App::Push<ProgressBox>(0,"Checking USB homebrew",item.name,[result](ProgressBox* p){
        nexus::Client client;const auto rc=client.EnsureVirtualSdLoader(*result);
        nexus::Log("homebrew-loader-status",rc,result->flags);
        R_TRY(rc);return p->ShouldExitResult();
    },[this,item,gen,profile,result](Result check){
    const auto& status=*result;
    if(R_FAILED(check) || status.flags!=NEXUS_VSD_LOADER_SEEN){
        Report(R_FAILED(check)?check:nexus::Unavailable,"USB homebrew needs the matching Virtual SD companion and homebrew loader.\n\nUse this release's Nexus Manager HOME-menu NSP, or full-memory R-title override with the matching atmosphere/hbl.nsp. Old forwarders may embed a different loader. Normal installs remain available.");return;
    }
    if(nexus_vsd::UsbRoot(profile) && !(status.reserved&NEXUS_VSD_CAP_USB_ROOT)){
        Report(nexus::Unavailable,"This companion only supports isolated profiles.\n\nInstall the matching 0.5.1-preview firmware package and reboot to launch your normal USB:/switch layout. The app update alone cannot enable that route.");return;
    }
    const auto warning=nexus_vsd::UsbRoot(profile)?"\n\nUSB-root mode: this homebrew can read and write the WHOLE USB drive, including game folders. Only launch trusted homebrew. The real microSD is not merged into this view.":"\n\nThis homebrew uses its isolated USB profile.";
    App::Push<OptionBox>("Launch USB homebrew?\n\n"+item.name+"\nsdmc:/ maps to USB:"+profile.root+warning+"\n\nExisting SD saves are NOT copied. Keep USB connected. Compatibility is experimental.","Cancel","Launch",0,[this,item,profile,gen](auto choice){
        if(!choice || *choice!=1)return;
        App::Push<ProgressBox>(0,"Preparing USB homebrew",item.name,[item,gen](ProgressBox* p){
            nexus::Client owner;
            R_TRY(p->ShouldExitResult());
            const auto rc=owner.ArmVirtualSd(gen,item.path);
            nexus::Log("homebrew-arm",rc,gen);
            R_TRY(rc);
            if(p->ShouldExit()) {
                R_TRY(owner.CancelVirtualSd());
                return p->ShouldExitResult();
            }
            return Result{0};
        },[this,profile](Result rc){
        if(R_FAILED(rc)){Report(rc,"USB homebrew was not launched. Close Nexus Manager before retrying; the drive or session may be busy.");return;}
        nexusWatchdogArm(30ULL*1000*1000*1000); // includes play-log/exit IPC before main loop returns
        rc=nro_launch(profile.logical); // UI-thread handoff only after preparation finished
        if(R_FAILED(rc)){
            nexusWatchdogDisarm();
            App::Push<ProgressBox>(0,"Cancelling USB homebrew","Closing unused launch session",[](ProgressBox*){
                nexus::Client owner;const auto cancel=owner.CancelVirtualSd();
                nexus::Log("homebrew-cancel",cancel);return cancel;
            },[this,rc](Result cancel){
                (void)cancel;
                Report(rc,"Could not hand off to the homebrew loader. Close Nexus Manager before retrying if cancellation failed.");
            });
        }
        });
    });
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
void Menu::HomebrewActions(const nexusapp::Item& item,u64 gen,bool usb){
    auto sidebar=std::make_unique<Sidebar>(item.name,usb?"Homebrew/USB":"Homebrew/SD timing",Sidebar::Side::RIGHT);
    if(!envIsNso())sidebar->Add<SidebarEntryCallback>("Open app",[this,item,gen]{LaunchHomebrew(item,gen);});
    sidebar->Add<SidebarEntryCallback>("Create HOME shortcut",[this,item,gen]{CreateForwarder(item,gen);});
    App::Push(std::move(sidebar));
}
void Menu::CreateForwarder(const nexusapp::Item& item,u64 gen,bool timing){
    const auto timing_help=timing?std::string("\n\nThis separate timing shortcut captures the first 60 seconds of filesystem activity. Follow the same steps as the SD test, then close the game and export startup captures with X in the benchmark app before rebooting."_nx):std::string{};
    App::Push<OptionBox>(std::string("Create a HOME shortcut?"_nx)+"\n\n"+item.name+"\n"+item.path+"\n\n"+"A small launcher is installed to Internal Storage. The app, data and saves stay on USB.\n\nOnly use trusted homebrew: it can write to the USB drive. Keep USB connected. After replacing the app's NRO file, remove the shortcut and recreate it. Existing titles are never replaced."_nx+timing_help,"Cancel"_nx,"Create"_nx,0,[this,item,gen,timing](auto choice){
        if(!choice || *choice!=1)return;
        App::Push<ProgressBox>(0,"Create USB forwarder",item.name,[item,gen,timing](ProgressBox* p){
            const auto rc=nexusapp::CreateHomebrewForwarder(p,item,gen);
            nexus::Log("homebrew-forwarder-create",rc);return rc;
        },[this](Result rc){
            Report(rc,R_SUCCEEDED(rc)?"HOME forwarder installed. Exit Nexus Manager, then launch it from HOME with USB connected.":
                "Forwarder creation stopped. Existing titles and USB files were not replaced. If this shortcut already exists, remove it in System Settings before recreating it. An interrupted install may leave an incomplete launcher/placeholder.");
            refresh_pending=true;
        });
    });
}
void Menu::RunProbe(){
    if(App::IsApplet()){Report(nexus::Unavailable,"Open Nexus Manager through full-memory R-title override first.");return;}
    auto result=std::make_shared<NexusVsdStatus>();
    App::Push<ProgressBox>(0,"Checking USB diagnostics","Checking the companion",[result](ProgressBox* p){
        nexus::Client client;R_TRY(client.EnsureVirtualSdLoader(*result));return p->ShouldExitResult();
    },[this,result](Result rc){
    const auto& status=*result;
    if(R_FAILED(rc) || status.flags!=NEXUS_VSD_LOADER_SEEN){Report(R_FAILED(rc)?rc:nexus::Unavailable,"Built-in USB diagnostics needs the matching Virtual SD package3 and hbl.nsp. Reboot after installing, then use full-memory R-title override.");return;}
    const auto gen=generation;
    App::Push<OptionBox>("Run built-in USB diagnostics?\n\nNexus Manager will copy its bundled probe to a NEW private folder on USB, verify it, then offer Launch. No separate download or manual copy is needed.\n\nIt tests USB-backed sdmc reads, writes, seek and directory operations. Existing files are not replaced. Keep USB connected.","Cancel","Prepare test",0,[this,gen](auto choice){
        if(!choice || *choice!=1)return;
        auto item=std::make_shared<nexusapp::Item>();
        App::Push<ProgressBox>(0,"USB diagnostics","Preparing bundled probe",[item,gen](ProgressBox* p){
            const auto rc=nexusapp::PrepareProbe(p,gen,*item);
            nexus::Log("homebrew-probe-prepare",rc);return rc;
        },[this,item](Result rc){
            if(R_FAILED(rc)){Report(rc,"Probe preparation stopped. No existing files were replaced; a new incomplete usbloader-probe folder may remain on USB.");return;}
            LaunchHomebrew(*item,generation);
        });
    });
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
// Restos de movimientos cancelados en el USB de juegos que siguen completos en la
// SD o la consola: lo que «Limpiar restos» puede borrar sin tocar ningún juego.
u64 Menu::RestosUsb() const{
    u64 total=0;
    for(const auto& g:games)if(g.restos[2]&&!g.faltan&&(g.bytes[0]||g.bytes[1]))total+=g.restos[2];
    return total;
}
// ---- Nexus Bacán: cierres por el USB, partes en la SD, disco y reporte ----
void Menu::CargarCierres(){
    if(R_FAILED(nexusapp::diag::BuscarCierresUsb(cierres)))cierres.clear();
    cierres_vistos=nexusapp::diag::CierresVistosHasta();
    actions_dirty=true;
}
size_t Menu::CierresNuevos() const{
    size_t n=0;for(const auto& c:cierres)if(c.cuando>cierres_vistos)++n;
    return n;
}
void Menu::VerCierres(bool solo_nuevos){
    std::string texto;size_t n=0;u64 ultimo=0;
    for(const auto& c:cierres){
        if(solo_nuevos&&c.cuando<=cierres_vistos)continue;
        if(++n>6)break;
        ultimo=std::max(ultimo,c.cuando);
        char codigo[24];std::snprintf(codigo,sizeof(codigo),"2%03u-%04u",R_MODULE(c.resultado),R_DESCRIPTION(c.resultado));
        texto+=NombreSug(c.programa&~0xFULL)+" · "+nexusapp::diag::Hace(c.cuando)+" · "+codigo+"\n"+nexusapp::diag::ExplicarCierre(c.resultado)+"\n\n";
    }
    for(const auto& c:cierres)ultimo=std::max(ultimo,c.cuando);
    if(!n){App::Push<OptionBox>(TR("Ningún juego se cerró por el USB. Si un juego se cierra solo, aquí te explico qué pasó."),TR("Cerrar"),[](auto){});return;}
    texto=std::string(TR("Juegos que se cerraron por el USB\n\n"))+texto+TR("Los juegos guardan tu partida como siempre: lo normal es que baste con volver a abrirlos. Si se repite, revisa tu disco o envíanos un reporte.");
    App::Push<OptionBox>(texto,TR("Entendido"),TR("Enviar reporte"),0,[this,ultimo](auto choice){
        nexusapp::diag::MarcarCierresVistos(ultimo);cierres_vistos=std::max(cierres_vistos,ultimo);actions_dirty=true;
        if(choice&&*choice==1)EnviarReporteOqb();
    });
}
u64 Menu::SueltosSd(std::vector<u64>* ids) const{
    u64 total=0;
    for(const auto& g:games)if(g.sueltos_sd&&!g.faltan&&g.location_checked){total+=g.sueltos_sd;if(ids)ids->push_back(g.id);}
    return total;
}
void Menu::PasarSueltosAlUsb(){
    std::vector<u64> ids;const u64 bytes=SueltosSd(&ids);
    if(ids.empty())return;
    std::string nombres;
    for(size_t i=0;i<ids.size()&&i<5;++i)nombres+="• "+NombreSug(ids[i])+"\n";
    if(ids.size()>5){char m[48];std::snprintf(m,sizeof(m),TR("• y %zu más\n"),ids.size()-5);nombres+=m;}
    char t[200];std::snprintf(t,sizeof(t),TR("Pasar al USB lo que quedó en la SD (%.1f GB)\n\n"),double(bytes)/(1024.0*1024*1024));
    const auto texto=std::string(t)+nombres+"\n"+TR("La eShop instala las actualizaciones y el DLC en la SD aunque el juego esté en el USB. Se copian al USB, se comprueban y recién ahí se borran de la SD. Tus partidas no se tocan.");
    App::Push<OptionBox>(texto,TR("Cancelar"),TR("Pasar al USB"),1,[this,ids](auto choice){
        if(choice&&*choice==1)MoverVarios(ids);
    });
}
void Menu::RevisarMiDisco(){
    auto d=std::make_shared<nexusapp::diag::Disco>();
    App::Push<ProgressBox>(0,TR("Revisando tu disco"),TR("Solo se lee; no se escribe nada en el disco"),[d](ProgressBox* p){
        return nexusapp::diag::RevisarDisco(p,*d);
    },[this,d](Result rc){
        if(R_FAILED(rc)){Report(rc,TR("No se pudo terminar la revisión. No se cambió nada."));return;}
        const auto texto=nexusapp::diag::TextoDisco(*d);
        if(texto.rfind(TR("Tu disco va bien."),0)==0){App::Push<OptionBox>(texto,TR("Cerrar"),[](auto){});return;}
        App::Push<OptionBox>(texto,TR("Cerrar"),TR("Enviar reporte"),0,[this](auto choice){if(choice&&*choice==1)EnviarReporteOqb();});
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
void Menu::EnviarReporteOqb(){
    std::string mensaje;
    if(R_FAILED(swkbd::ShowText(mensaje,TR("¿Qué estabas haciendo cuando falló?"),TR("Cuéntalo en una o dos frases"),nullptr,15,600)))return;
    if(mensaje.size()<15){App::Push<OptionBox>(TR("Cuéntanos un poco más (15 letras o más) para poder ayudarte."),TR("Cerrar"),[](auto){});return;}
    std::string contacto;
    if(R_FAILED(swkbd::ShowText(contacto,TR("Tu @ de Telegram (opcional)"),TR("Para escribirte si hace falta; puedes dejarlo vacío"),nullptr,0,40)))contacto.clear();
    App::Push<OptionBox>(nexusapp::diag::QueSeEnvia(),TR("Cancelar"),TR("Enviar"),1,[this,mensaje,contacto](auto choice){
        if(!choice||*choice!=1)return;
        auto detalle=std::make_shared<std::string>();
        const std::string v=APP_DISPLAY_VERSION;const auto version=v.substr(0,v.find(' '));
        App::Push<ProgressBox>(0,TR("Enviando el reporte"),TR("Al equipo de OQB"),[mensaje,contacto,detalle,version](ProgressBox* p){
            return nexusapp::diag::EnviarReporte(p,version,mensaje,contacto,*detalle);
        },[detalle](Result){
            App::Push<OptionBox>(*detalle,TR("Cerrar"),[](auto){});
        },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
    });
}
void Menu::SetupActions(){
    actions_dirty=false;
    for(auto button:{Button::X,Button::Y,Button::START,Button::SELECT,Button::L,Button::R,Button::R2})RemoveAction(button);
    SetAction(Button::A,Action{page==Page::Queue || page==Page::Results?"Details":"Open",[this]{Activate();}});
    if(page==Page::Home){
        // En el Inicio, A dice lo que hace en la fila elegida (como el botón del panel).
        std::string a=TR("Abrir");
        if(panel_sel<0){
            const bool usb=GetPolledData().usb_state==1;
            switch(selected){
                case 0:a=TR("Elegir y pasar");break;
                case 1:a=usb&&dp_listo&&!dp_nuevos.empty()?TR("Agregar al HOME"):usb&&dp_listo&&DpJugables()?TR("Administrar"):usb?TR("Ver el USB"):TR("Cómo empezar");break;
                case 2:a=TR("Ver tus juegos");break;
                case 3:
                    if(GetPolledData().usb_state==1&&dp_listo&&!dp_usb.empty()){
                        char v[64];std::snprintf(v,sizeof(v),dp_usb.size()==1?TR("Ver el juego"):TR("Ver los %zu"),dp_usb.size());a=v;
                    }else a=TR("Elegir de dónde");
                    break;
                case 4:a=TR("Abrir archivos");break;
                default:a=TR("Abrir Más");break;
            }
        }
        SetAction(Button::A,Action{a,[this]{Activate();}});
    }
    SetAction(Button::B,page==Page::Home?Action{[this]{Back();}}:Action{"Back",[this]{Back();}});
    if(page==Page::Installed){
        SetAction(Button::A,EnVarios()?Action{TR("Elegir juegos"),[this]{GameActions();}}:Action{"Manage",[this]{GameActions();}});
        // El botón ya está dibujado en el panel: no se repite en el pie.
        SetAction(Button::X,Action{[this]{GameActions(true);}});
        SetAction(Button::R2,Action{TR("Ordenar"),[this]{OrdenarYMostrar();}});
        // Nexus Bacán (maqueta 2): L/R cambian el filtro, Y revisa el USB.
        // El filtro «Desde el USB» (5) solo existe si hay juegos agregados con Direct Play.
        SetAction(Button::L,Action{[this]{const int n=DpJugables()?6:5;filtro=(filtro+n-1)%n;selected=0;ArmarVista();actions_dirty=true;}});
        SetAction(Button::R,Action{TR("Filtro"),[this]{const int n=DpJugables()?6:5;filtro=(filtro+1)%n;selected=0;ArmarVista();actions_dirty=true;}});
        if(!por_agregar&&RestosUsb())SetAction(Button::Y,Action{TR("Limpiar restos"),[this]{LimpiarRestos();}});
        else if(!por_agregar&&GetPolledData().usb_state!=1)SetAction(Button::Y,Action{[]{App::Notify(TR("Conecta el USB primero."));}});
        else SetAction(Button::Y,Action{por_agregar?TR("Agregar del USB"):TR("Revisar USB"),[this]{por_agregar=0;actions_dirty=true;OpenUsbRepair();}});
        // Nexus Bacán: el pie solo muestra lo de esta pantalla (si no, no cabe).
        SetAction(Button::SELECT,Action{[this]{Updates();}});
        SetAction(Button::START,Action{App::Exit});
    }else if(page==Page::Mods){
        SetAction(Button::X,Action{"Refresh",[this]{Refresh();}});
        SetAction(Button::Y,Action{"Choose folder",[this]{BrowseMods();}});
        SetAction(Button::L,Action{"Recover",[this]{RecoverMods();}});
    }else if(page==Page::ModFolders){
        SetAction(Button::X,Action{"Use folder",[this]{mod_folder=path;page=Page::Mods;Refresh();}});
    }else if(page==Page::Files && (direct_nsp || package_game_id)){
        const bool file_selected=selected<files.size() && !files[selected].directory;
        SetAction(Button::A,Action{file_selected?"Add to HOME"_nx:"Open folder"_nx,[this]{Activate();}});
        if(file_selected)SetAction(Button::Y,Action{packages.Contains(files[selected].path)?"Deselect"_nx:"Select"_nx,[this]{TogglePackage();actions_dirty=true;}});
        if(!packages.Empty())SetAction(Button::START,Action{"Add to HOME"_nx,[this]{ConfirmPackageLinks(packages.Entries());}});
        else if(CanLinkFolder())SetAction(Button::L,Action{"Link game folder"_nx,[this]{ConfirmPackageLinks({},path);}});
        SetAction(Button::SELECT,Action{"Refresh",[this]{Refresh();}});
    }else if(page==Page::Files){
        if(CanLinkFolder())SetAction(Button::L,Action{"Link game folder"_nx,[this]{ConfirmPackageLinks({},path);}});
        if(selected<files.size())SetAction(Button::A,Action{files[selected].directory?TR("Abrir carpeta"):TR("Instalar"),[this]{Activate();}});
        if(selected<files.size()&&!files[selected].directory)SetAction(Button::Y,Action{packages.Contains(files[selected].path)?"Quitar":"Elegir",[this]{TogglePackage();actions_dirty=true;}});
        SetAction(Button::X,Action{VistaJuegos()?"Ver carpetas":"Ver juegos",[this]{ver_carpetas=!VistaJuegos();path="/";selected=0;Refresh();}});
        SetAction(Button::R,Action{"Elegir todo",[this]{SelectAllPackages();actions_dirty=true;}});
        if(!packages.Empty())SetAction(Button::START,Action{TR("Instalar los elegidos"),[this]{ReviewBatch();}});
        else SetAction(Button::START,Action{[this]{ReviewBatch();}});
        SetAction(Button::SELECT,Action{"Refresh",[this]{Refresh();}});
    }else if(page==Page::Queue){
        SetAction(Button::Y,Action{"Remove",[this]{if(selected<Count()){const auto path=packages.Entries()[selected].path;packages.Remove(path);selected=Count()?std::min(selected,Count()-1):0;}}});
        SetAction(Button::L,Action{"Earlier",[this]{if(packages.Move(selected,false))--selected;}});
        SetAction(Button::R,Action{"Later",[this]{if(packages.Move(selected,true))++selected;}});
        SetAction(Button::START,Action{direct_nsp || package_game_id?"Link to game"_nx:"Install",[this]{ChooseBatchDestination();}});
    }else if(page==Page::Results){
        SetAction(Button::START,Action{"Remaining",[this]{ReviewBatch();}});
    }else{
        // Sin USB, X sigue explicando qué hacer, pero no se anuncia abajo.
        if(page==Page::Home&&HayEstante())SetAction(Button::X,Action{TR("Estante"),[this]{AbrirEstante();}});
        else if(page==Page::Home)SetAction(Button::X,GetPolledData().usb_state==1?Action{TR("Ver el USB"),[this]{if(GetPolledData().usb_state==1&&!App::IsApplet())OpenDirectNsp();else AbrirJugarUsb();}}:Action{[this]{AbrirJugarUsb();}});
        else SetAction(Button::X,page==Page::More?Action{[this]{Refresh();}}:Action{"Refresh",[this]{Refresh();}});
        if(page!=Page::More)SetAction(Button::SELECT,Action{"Help & options",[this]{Updates();}});
        SetAction(Button::START,Action{"Exit",App::Exit});
        // Y: refrescar el menú HOME (marcas USB e íconos). El tema está en Ayuda y opciones.
        // Y sigue a la franja de abajo: agregar lo que trae el USB, limpiar restos o, si no hay aviso, actualizar el HOME.
        if(page==Page::Home)SetAction(Button::Y,por_agregar?Action{[this]{por_agregar=0;actions_dirty=true;OpenUsbRepair();}}:
            CierresNuevos()?Action{[this]{VerCierres(true);}}:
            RestosUsb()?Action{[this]{LimpiarRestos();}}:SueltosSd()?Action{[this]{PasarSueltosAlUsb();}}:
            (selected==0&&panel_sel<0)?Action{[this]{AbrirLiberar(sug_caso==1?2:0);}}:   // en esa fila ya lo dice A
            Action{TR("Pasar al USB"),[this]{AbrirLiberar(sug_caso==1?2:0);}});
    }
}
void Menu::TogglePackage(){
    if(selected>=files.size() || files[selected].directory)return;
    const auto& f=files[selected];
    if(packages.Contains(f.path))packages.Remove(f.path);
    else if(!packages.Add({f.name,f.path,f.size}))Report(nexus::Invalid,"Select a non-empty NSP, XCI, NSZ or XCZ. A queue holds up to 256 packages.");
}
void Menu::SelectAllPackages(){
    std::vector<nexus::batch::Entry> entries;
    for(const auto& f:files){nexus::batch::Entry e{f.name,f.path,f.size};if(!f.directory && nexus::batch::ValidEntry(e))entries.push_back(std::move(e));}
    if(entries.empty()){App::Notify("No installable packages in this folder.");return;}
    if(std::ranges::all_of(entries,[&](const auto& e){return packages.Contains(e.path);})){
        for(const auto& e:entries)packages.Remove(e.path);
    }else if(!packages.AddAll(entries))Report(nexus::Invalid,"The whole folder was not added: queue limit is 256 packages. Select fewer files.");
}
void Menu::ReviewBatch(){
    if(packages.Empty()){App::Notify("Select packages with Y, or use X for all packages in the current folder.");return;}
    page=Page::Queue;selected=0;actions_dirty=true;
}
void Menu::QueueDetails(){
    if(selected>=Count())return;
    const auto& e=packages.Entries()[selected];
    App::Push<OptionBox>("Package "+std::to_string(selected+1)+"\n\n"+e.name+"\n\n"+e.path+"\n\nSource size: "+utils::formatSizeStorage(e.size)+"\nUse L/R to change installation order.","Back","OK",0,[](auto){});
}
void Menu::ChooseBatchDestination(){
    if(packages.Empty()){App::Notify("The package queue is empty.");return;}
    if(App::IsApplet()){Report(nexus::Unavailable,"Use full-memory homebrew mode before installing, not Album applet mode.");return;}
    const auto entries=packages.Entries();
    if(direct_nsp || package_game_id){ConfirmPackageLinks(entries);return;}
    auto sidebar=std::make_unique<Sidebar>("Where to install?",std::to_string(entries.size())+" selected files",Sidebar::Side::RIGHT);
    AddPackageLinkAction(*sidebar,entries);
    for(auto target:{Target::Sd,Target::Internal,Target::Usb})
        sidebar->Add<SidebarEntryCallback>(nexus::TargetName(target),[this,target,entries]{StartBatch(target,entries);});
    App::Push(std::move(sidebar));
}
void Menu::AddPackageLinkAction(Sidebar& menu,const std::vector<nexus::batch::Entry>& entries){
    if(!usb_source || entries.empty() || !std::ranges::all_of(entries,[](const auto& e){
        return nexus::package::Supported(e.path) && !nexus::package::SplitPart(e.path);
    }))return;
    menu.Add<SidebarEntryCallback>(entries.size()==1?"Add to HOME from package"_nx:"Link files to one HOME game"_nx,
        [this,entries]{ConfirmPackageLinks(entries);},true,
        "Keep the linked files at the same names and locations on this USB drive."_nx);
}
bool Menu::CanLinkFolder() const{
    return page==Page::Files && usb_source && generation && !files.empty() && packages.Empty() && nexusapp::IsUsbPackageGameFolder(path);
}
void Menu::ConfirmPackageLinks(const std::vector<nexus::batch::Entry>& entries,std::string folder){
    if(entries.empty() && (folder.empty() || !CanLinkFolder()))return;
    if(App::IsApplet()){Report(nexus::Unavailable,"Open Nexus Manager in full-memory mode to add games to HOME."_nx);return;}
    std::vector<std::string> paths;
    paths.reserve(entries.size());
    for(const auto& e:entries)paths.push_back(e.path);
    const auto subject=!folder.empty()?"USB:"+folder:entries.size()==1?entries.front().name:std::to_string(entries.size())+" selected files"_nx;
    std::string prompt;
    if(package_game_id)prompt="Link to "_nx+package_game_name+"?\n\n"+"Manager checks that the selected files belong to this game."_nx;
    else if(!folder.empty())prompt="Link the base, updates and DLC in this folder to one HOME game?"_nx;
    else if(direct_nsp)prompt="Keep the linked files at the same names and locations on this USB drive."_nx;
    else prompt="Use these USB files for one game on HOME? You can add another update or DLC later by selecting just the new files."_nx;
    if(!direct_nsp)prompt+="\n\n"+std::string("Choose Quick add for files you have already checked on PC. Full check reads the game files again. Press B to cancel."_nx);
    const auto compressed=[](const auto& file){
        const auto kind=nexus::package::Classify(file);
        return kind==nexus::package::Kind::Nsz || kind==nexus::package::Kind::Xcz;
    };
    const bool folder_may_convert=!folder.empty() && std::ranges::any_of(files,[&](const auto& item){
        return item.directory || compressed(item.path);
    });
    if(folder_may_convert || std::ranges::any_of(paths,compressed))
        prompt+="\n\n"+std::string("Manager links NSP and XCI files directly. It converts NSZ to NSP and XCZ to XCI once in the same USB folder. Keep the drive connected."_nx);
    const bool direct=direct_nsp;
    App::Push<OptionBox>(subject+"\n\n"+prompt,direct?"Cancel"_nx:"Full check"_nx,direct?"Add to HOME"_nx:"Quick add"_nx,1,
        [this,paths=std::move(paths),folder=std::move(folder),subject,gen=generation,application=package_game_id,direct](auto reply){
            if(!reply || (direct && *reply!=1))return;
            const bool quick_link=*reply==1;
            auto detail=std::make_shared<std::string>();
            auto ids=std::make_shared<std::set<u64>>();
            App::Push<ProgressBox>(0,"Link game files"_nx,subject,[paths,folder,detail,gen,application,quick_link,ids](ProgressBox* progress){
                const auto antes=IdsEnConsola();
                const Result rc=!folder.empty()?nexusapp::LinkUsbPackageFolder(progress,gen,folder,*detail,application,quick_link):
                    nexusapp::LinkUsbPackages(progress,gen,paths,*detail,application,quick_link);
                if(R_SUCCEEDED(rc)){for(const u64 id:IdsEnConsola())if(!antes.contains(id))ids->insert(id);if(application)ids->insert(application);}
                return rc;
            },[this,paths,folder,detail,application,ids](Result rc){
                if(R_FAILED(rc)){Report(rc,detail->empty()?std::string("The selected files could not be linked."_nx):*detail);return;}
                GuardarAgregados(folder.empty()?paths:std::vector<std::string>{folder});{   // Un solo juego enlazado: su nombre sale del archivo o de la carpeta.
                    std::map<u64,std::string> nombres;
                    if(ids->size()==1){const auto ruta=folder.empty()?(paths.empty()?std::string():paths.front()):folder;
                        if(!ruta.empty()){const auto hoja=ruta.substr(ruta.find_last_of('/')+1);nombres[*ids->begin()]=NombreLimpio(hoja,folder.empty());}}
                    GuardarJuegosDp(*ids,paths.empty()?std::string():TipoDeRuta(paths.front()),nombres);
                }
                if(std::any_of(ids->begin(),ids->end(),[](u64 id){return (id>>56)!=1;}))
                    *detail+=TR("\n\nEste parece un port (su ID no es de un juego de Switch). Los ports enlazados probablemente se quedan cargando: si pasa, quítalo del HOME e instálalo con Instalar juegos > USB.");
                if(application)LeavePackageBrowser();
                else{
                    for(const auto& file:paths)packages.Remove(file);
                    page=Page::Files;selected=0;actions_dirty=true;
                }
                App::Push<OptionBox>(*detail,"Close"_nx,[this](auto){refresh_pending=true;});
            });
        });
}
void Menu::StartBatch(Target target,const std::vector<nexus::batch::Entry>& entries){
    if(App::IsApplet()){Report(nexus::Unavailable,"Use full-memory homebrew mode before installing, not Album applet mode."_nx);return;}
    const bool from_usb=usb_source;const u64 source_generation=generation;
    char cab[160];
    if(entries.size()==1)std::snprintf(cab,sizeof(cab),TR("¿Instalar 1 paquete en %s?"),nexus::TargetName(target));
    else std::snprintf(cab,sizeof(cab),TR("¿Instalar %zu paquetes en %s?"),entries.size(),nexus::TargetName(target));
    const auto message=std::string(cab)+"\n\n"+
        "All selected packages use this destination and the reviewed queue order. Select base, update, then DLC.\n\nThe queue stops on the first error or cancellation. Completed installs stay installed; a stopped package may be incomplete. Source files are kept.\n\nKeep the drive connected and other installers closed."_nx;
    App::Push<OptionBox>(message,"Cancel"_nx,"Install"_nx,0,[this,target,entries,from_usb,source_generation](auto choice){
        if(!choice || *choice!=1)return;
        auto result=std::make_shared<nexus::batch::Report>(entries,target);
        auto huella=std::make_shared<nexusapp::diag::HuellaUsb>();
        App::Push<ProgressBox>(0,"Prepare batch",nexus::TargetName(target),[result,from_usb,source_generation,huella](ProgressBox* p){
            *huella=nexusapp::diag::TomarHuella();
            return nexusapp::InstallBatch(p,from_usb,source_generation,*result);
        },[this,result,from_usb,huella,target](Result rc){
            // Si el disco se desconectó a mitad de camino, se dice en palabras (y la causa probable).
            if(target==Target::Usb||from_usb){
                Result fallo=rc;for(const auto& row:result->items)if(row.result){fallo=row.result;break;}
                if(R_FAILED(fallo)){
                    const auto corte=nexusapp::diag::ExplicarCorteUsb(*huella,fallo);
                    if(!corte.empty()){
                        for(auto& row:result->items)if(row.result)row.detail=corte+"\n\n"+row.detail;
                        App::Push<OptionBox>(corte,TR("Entendido"),[](auto){});
                    }
                }
            }
            result->result=rc;batch_result=result;batch_source=from_usb?"USB":"SD";
            for(const auto& row:result->items)if(row.state==nexus::batch::State::Installed)packages.Remove(row.entry.path);
            // Failed and unattempted items remain selected; never retry successes automatically.
            page=Page::Results;selected=0;actions_dirty=true;GetPolledData(true);
        });
    });
}
void Menu::BatchResultDetails(){
    if(!batch_result || selected>=batch_result->items.size())return;
    const auto& row=batch_result->items[selected];
    const auto text=std::string(nexus::batch::StateName(row.state))+"\n\n"+row.entry.name+"\n\n"+row.entry.path+
        "\n\nDestination: "+nexus::TargetName(batch_result->target)+
        (row.detail.empty()?std::string{}:"\n\n"+row.detail)+
        "\nSource file kept. Failed/cancelled packages may be partly installed.\nDetails: switch/nexusmanager/batch-last.log";
    if(row.result)Report(row.result,text);else App::Push<OptionBox>(text,"Back","OK",0,[](auto){});
}
void Menu::GameActions(bool primary_move){
    if(App::IsApplet()){Report(nexus::Unavailable,"Open Nexus Manager in full-memory mode (hold R while starting a game), not through Album.");return;}
    if(EnVarios()){AbrirVarios();return;}
    DetenerDetalles();
    if(!Elegido())return;
    const auto game=*Elegido();
    if(!game.homebrew_path.empty()){
        HomebrewActions({game.name,game.homebrew_path,game.file_size,false},game.generation);return;
    }
    // Un juego agregado con Direct Play no está instalado: en el USB solo hay un enlace a su
    // NSP/XCI. Moverlo copiaría el enlace y no el juego, así que no se ofrece mover.
    if(dp_juegos.contains(game.id)){
        auto sb=std::make_unique<Sidebar>(game.name,TR("Se juega desde su NSP/XCI en el USB"),Sidebar::Side::RIGHT);
        sb->Add<SidebarEntryCallback>(TR("Agregar actualización o DLC"),[this,game]{ChooseSource(true,game.id,game.name);},true,
            TR("Elige en el USB el NSP de la actualización o del DLC. Se enlaza igual que el juego, sin instalar nada."));
        sb->Add<SidebarEntryCallback>(TR("Instalarlo de verdad"),[this]{
            App::Push<OptionBox>(TR("Instalarlo de verdad\n\nEste juego no está instalado: se abre desde su NSP/XCI. Para tenerlo instalado en la SD o en la consola, elige su archivo en el USB y el destino. El archivo original se queda.\n\nDespués puedes quitar este acceso desde Configuración > Gestión de datos."),
                TR("Cancelar"),TR("Elegir el archivo"),1,[this](auto r){if(r&&*r==1)ChooseSource(true);});
        },true,TR("Copia el juego desde su NSP/XCI a la SD o la consola, como una instalación normal."));
        sb->Add<SidebarEntryCallback>(TR("Quitar del HOME"),[]{
            App::Push<OptionBox>(TR("Quitar del HOME\n\nBórralo en Configuración > Gestión de datos > Gestionar software. Se quita el acceso y el enlace; el NSP/XCI se queda en el USB y lo puedes volver a agregar cuando quieras."),TR("Entendido"),[](auto){});
        },true,TR("El archivo del juego se queda en el USB."));
        App::Push(std::move(sb));
        return;
    }
    // Always refresh the selected title, even when an earlier location is
    // displayed. A cached row is never proof the same USB media is present.
    auto checked=std::make_shared<nexusapp::Game>();
    App::Push<ProgressBox>(0,"Checking this game",game.name,[game,checked](ProgressBox* p){
        return nexusapp::InspectGame(p,game.id,*checked);
    },[this,game,checked,primary_move](Result rc){
        if(R_FAILED(rc)){Report(rc,"Could not check this game's storage. Reconnect the drive and try again. Nothing was changed.");return;}
        if(page!=Page::Installed)return;
        const auto row=std::find_if(games.begin(),games.end(),[&](const auto& g){return g.id==game.id;});
        if(row==games.end())return;
        checked->name=game.name;*row=*checked;
        if(checked->faltan && primary_move){
            char b[400];
            std::snprintf(b,sizeof(b),TR("Faltan archivos\n\nLa consola tiene registrado %s, pero faltan %u archivos (%.1f GB). Si se intenta mover, falla a mitad.\n\nReinstálalo desde tu respaldo, o bórralo en Configuración > Gestión de datos y vuelve a instalarlo. No se cambió nada."),
                game.name.c_str(),unsigned(checked->faltan),double(checked->bytes_faltan)/(1024.0*1024*1024));
            ArmarVista();actions_dirty=true;
            App::Push<OptionBox>(b,TR("Entendido"),[](auto){});return;
        }
        actions_dirty=true;
        {   // Que el juego siga elegido aunque cambie de filtro al revisarlo.
            const auto key=checked->CacheKey();ArmarVista();
            const auto it=std::find_if(vista.begin(),vista.end(),[&](size_t i){return i<games.size()&&games[i].CacheKey()==key;});
            if(it!=vista.end())selected=size_t(it-vista.begin());else if(selected>=vista.size())selected=vista.empty()?0:vista.size()-1;
        }
        if(primary_move)MoveGameOptions(*checked,true,true);else ShowGameActions(*checked);
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
void Menu::BorrarDelUsb(const nexusapp::Game& game){
    const u64 usb=game.bytes[size_t(Target::Usb)];
    const u64 otros=game.bytes[size_t(Target::Sd)]+game.bytes[size_t(Target::Internal)];
    std::string texto=TR("¿Borrar ")+game.name+TR("?\n\nSe borran del USB el juego, sus actualizaciones y DLC (")+utils::formatSizeStorage(usb)+
        TR("), y desaparece del menú HOME.");
    if(otros)texto+=TR(" Lo que tiene en ")+std::string(game.bytes[size_t(Target::Sd)]?TR("la SD"):TR("la consola"))+" ("+utils::formatSizeStorage(otros)+TR(") también se borra.");
    texto+=TR("\n\nTus partidas no se borran: si lo vuelves a instalar, sigues donde ibas.");
    App::Push<OptionBox>(texto,TR("Cancelar"),TR("Borrar"),0,[this,game,usb](auto choice){
        if(!choice||*choice!=1)return;
        auto out=std::make_shared<nexusapp::BorradoUsb>();
        App::Push<ProgressBox>(0,TR("Borrando del USB"),game.name,[game,out](ProgressBox* p){
            return nexusapp::BorrarJuegoUsb(p,game.id,*out);
        },[this,game,out](Result rc){
            refresh_pending=true;sug_listo=false;sug_intentada=false;
            const double gb=1024.0*1024*1024;
            char f[96];std::snprintf(f,sizeof(f),TR("Liberaste %.1f GB en el USB"),double(out->bytes)/gb);
            if(R_FAILED(rc)){
                std::string d=out->borrados?std::string(f)+TR(", pero no se terminó. "):TR("No se borró nada del USB. ");
                d+=TR("Probablemente el USB se desconectó o la consola todavía tiene el juego registrado. Prueba Ayuda y opciones › Tu USB › Reparar y vuelve a intentarlo.");
                App::Push<PantallaListo>(false,game.name,d,TR("Tus partidas no se tocaron."));
                return;
            }
            if(!out->borrados&&out->en_uso){
                // Se quitó del HOME pero no se pudo liberar nada: decirlo, no «listo».
                App::Push<PantallaListo>(false,game.name,TR("Salió del menú HOME, pero sus archivos siguen en el USB porque otro juego los usa. Si crees que no es así, prueba Ayuda y opciones › Tu USB › Reparar."),TR("Tus partidas no se tocaron."));
                return;
            }
            std::string d=game.name+TR(" ya no está en el USB ni en el menú HOME.");
            if(out->en_uso)d+=TR(" Quedaron ")+std::to_string(out->en_uso)+(out->en_uso==1?TR(" archivo que usa"):TR(" archivos que usa"))+TR(" otro juego.");
            App::Push<PantallaListo>(true,f,d,TR("Tus partidas siguen en la consola."));
        });
    });
}
void Menu::ShowGameActions(const nexusapp::Game& game){
    auto sidebar=std::make_unique<Sidebar>(game.name,StorageLabel(game),Sidebar::Side::RIGHT);
    if(game.forwarder_path.empty() && (game.id>>56)==1){
        sidebar->Add<SidebarEntryCallback>("Link USB update or DLC"_nx,[this,id=game.id,name=game.name]{
            ChooseSource(true,id,name);
        },true,"Choose new USB packages for this game's HOME entry. The base game can stay where it is."_nx);
    }
    sidebar->Add<SidebarEntryCallback>(PrimaryLabel(game),[this,game]{MoveGameOptions(game,true,true);});
    if(game.forwarder_path.empty())sidebar->Add<SidebarEntryCallback>("Choose another destination",[this,game]{MoveGameOptions(game,true);});
    sidebar->Add<SidebarEntryCallback>("Copy game (keep original)",[this,game]{MoveGameOptions(game,false);});
    sidebar->Add<SidebarEntryCallback>("Dump game to NSP",[this,game]{
        auto sources=std::make_unique<Sidebar>("Dump to NSP","Choose where the installed game is stored",Sidebar::Side::RIGHT);
        bool available=false;
        for(auto source:{Target::Sd,Target::Internal,Target::Usb})if(game.bytes[static_cast<size_t>(source)]){
            available=true;
            sources->Add<SidebarEntryCallback>(std::string("From ")+nexus::TargetName(source),[this,game,source]{
                auto destinations=std::make_unique<Sidebar>("Save NSP backup","Choose where to save the backup",Sidebar::Side::RIGHT);
                for(auto destination:{Target::Sd,Target::Usb})destinations->Add<SidebarEntryCallback>(std::string("Save to ")+nexus::TargetName(destination),[this,game,source,destination]{
                App::Push<OptionBox>("Back up "+game.name+"?\n\nRead from: "+nexus::TargetName(source)+
                    "\nSave to: "+nexus::TargetName(destination)+" /dumps/NSP/\n\nIncludes the game, updates and extra content on this source, not saves. Originals stay installed. Keep storage connected and other installers closed.\n\nThe saved NSP is fully checked. "+
                    (destination==Target::Usb?"USB backups of 4 GiB or more need exFAT. ":"Large files work on FAT32 SD. ")+
                    "Missing/personalized licenses stop this version. Keep backups private.",
                    "Cancel","Dump to NSP",0,[this,game,source,destination](auto choice){
                        if(!choice || *choice!=1)return;
                        auto report=std::make_shared<nexusapp::DumpReport>();
                        App::Push<ProgressBox>(0,std::string("Dump NSP to ")+nexus::TargetName(destination),game.name,[game,source,destination,report](ProgressBox* p){
                            return nexusapp::DumpGameToNsp(p,game.id,game.name,source,destination,*report);
                        },[this,report](Result rc){
                            if(R_FAILED(rc)){Report(rc,report->Message());return;}
                            App::Push<OptionBox>(report->Message(),"A / Close",[](auto){});
                        });
                    });
                });
                App::Push(std::move(destinations));
            });
        }
        if(!available){App::Push<OptionBox>("No complete installed location was found. Connect the game storage and refresh Installed games.","A / Close",[](auto){});return;}
        App::Push(std::move(sources));
    });
    sidebar->Add<SidebarEntryCallback>("Check and repair",[this,game]{RecoverUsbIndexes(game.id);});
    // Nexus Bacán: HOME › Borrar programa deja los archivos en el USB; esto los borra de verdad.
    if(game.bytes[size_t(Target::Usb)])sidebar->Add<SidebarEntryCallback>(TR("Borrar del USB"),[this,game]{BorrarDelUsb(game);},false,
        TR("Libera ")+utils::formatSizeStorage(game.bytes[size_t(Target::Usb)])+TR(" en el USB. Tus partidas no se borran."));
    if(!game.forwarder_path.empty())sidebar->Add<SidebarEntryCallback>("Forwarder information",[game]{
        App::Push<OptionBox>("HOME-menu forwarder\n\n"+game.forwarder_path+"\n\nMove/Copy game transfers the full port folder, including every file and subfolder, and creates a shortcut for SD or USB. Known separate data folders are included automatically.","Back","OK",0,[](auto){});
    });
    sidebar->Add<SidebarEntryCallback>("Refresh game list",[this]{Refresh();});
    App::Push(std::move(sidebar));
}
void Menu::BeginTransfer(const nexusapp::Game& game,Target source,Target target,bool move){
    if(target==Target::Usb&&game.forwarder_path.empty()&&!IdDeJuego(game.id)){
        char id[17];std::snprintf(id,sizeof(id),"%016llX",static_cast<unsigned long long>(game.id));
        App::Push<OptionBox>(std::string(TR("Esto se queda en la SD\n\nSu ID ("))+id+TR(") no es el de un juego: probablemente es un port o una app empaquetada como juego. ")
            +TR("Desde el USB el menú HOME no puede leer su ícono ni abrirlo.\n\nNo se cambió nada."),TR("Entendido"),[](auto){});
        return;
    }
    if(game.faltan){Report(nexus::Invalid,TR("A este juego le faltan archivos: reinstálalo antes de moverlo. No se cambió nada."));return;}
    if(!game.location_checked || !nexus::ValidMove(source,target) || !game.bytes[static_cast<size_t>(source)]){
        Report(nexus::Invalid,"Choose the game again so its storage can be checked. Nothing was changed.");return;
    }
    const auto route=std::string(nexus::TargetName(source))+" to "+nexus::TargetName(target);
    const auto nombre=[](Target t){return std::string(t==Target::Usb?"USB":t==Target::Internal?TR("Consola"):TR("Tarjeta SD"));};
    const auto hacia=[](Target t){return std::string(t==Target::Usb?TR("AL USB"):t==Target::Internal?TR("A LA CONSOLA"):TR("A LA SD"));};
    const double gb=1024.0*1024*1024;
    const double peso=double(game.bytes[static_cast<size_t>(source)])/gb;
    const auto p=GetPolledData();
    const auto libre=[&](Target t,bool& ok)->double{
        ok=true;
        if(t==Target::Sd){ok=p.sd_valid;return double(p.sd_free)/gb;}
        if(t==Target::Internal){ok=p.emmc_valid;return double(p.emmc_free)/gb;}
        ok=p.usb_state==1;return double(p.usb_free)/gb;
    };
    ConfirmarMover::Lado o{nombre(source)},d{nombre(target)};
    o.antes=libre(source,o.conocido);o.despues=move?o.antes+peso:o.antes;
    d.antes=libre(target,d.conocido);d.despues=d.antes-peso;
    // Si no se sabe el espacio, que decida el traspaso (también lo revisa).
    const bool cabe=!d.conocido||d.despues>=0;
    char sub[256];std::snprintf(sub,sizeof(sub),"%s  ·  %.1f GB",game.name.c_str(),peso);
    std::string aviso;
    if(!cabe){char b[160];std::snprintf(b,sizeof(b),TR("No cabe: en %s faltan %.1f GB. Libera espacio o elige otro destino. No se cambió nada."),nombre(target).c_str(),-d.despues);aviso=b;}
    else aviso=move?TR("Se mueven el juego, su actualización y su DLC. La copia de ")+std::string(source==Target::Usb?TR("el USB"):source==Target::Internal?TR("la consola"):TR("la SD"))+TR(" se borra solo cuando la nueva está comprobada. Tus partidas no se mueven: siguen en la consola."):
        TR("Se copian el juego, su actualización y su DLC. Quedan las dos copias. Tus partidas no se tocan.");
    App::Push<ConfirmarMover>(std::string(move?TR("MOVER "):TR("COPIAR "))+hacia(target),sub,o,d,aviso,move?TR("Mover"):TR("Copiar"),cabe,[this,game,source,target,route,move,hacia]{
        auto report=std::make_shared<nexusapp::TransferReport>();
        auto viaja=std::make_shared<int>(-1);  // -1 no se intentó, 0 no quedó listo, 1 listo para otra consola
        auto huella=std::make_shared<nexusapp::diag::HuellaUsb>();
        App::Push<ProgressBox>(0,std::string(move?TR("Moviendo "):TR("Copiando "))+hacia(target),game.name,[game,source,target,move,report,viaja,huella](ProgressBox* p){
            *huella=nexusapp::diag::TomarHuella();
            const auto rc=nexusapp::TransferGame(p,game.id,source,target,move,*report);
            // El icono del HOME con la insignia USB, sin esperar a reiniciar (es cosmético: si falla, no cambia el resultado).
            if(R_SUCCEEDED(rc)){const auto b=nexusapp::RefreshHomeBadgeFor(game.id);if(R_FAILED(b))nexus::Log("home-badge-after-move",b,game.id);}
            // Maqueta «Un USB, varias consolas»: al llegar al USB, su permiso se guarda
            // ahí mismo para que otra consola lo pueda agregar. Si falla, el
            // movimiento ya terminó bien y se puede preparar después a mano.
            if(R_SUCCEEDED(rc)&&target==Target::Usb&&PrepararAlMover()&&!App::IsApplet()){
                p->TraspasoTerminando(TR("Preparando para otra consola"));
                nexusapp::UsbImportScan scan;nexusapp::UsbTicketPreparePlan plan;nexusapp::UsbTicketPrepareResult res;
                Result r=nexusapp::ScanUsbImports(p,scan);
                if(R_SUCCEEDED(r)&&scan.complete)r=nexusapp::PlanUsbTicketPreparation(p,scan,plan);
                if(R_SUCCEEDED(r)&&plan.complete&&plan.tickets_to_save)r=nexusapp::PrepareUsbTickets(p,plan,res);
                *viaja=R_SUCCEEDED(r)?1:0;
                if(R_FAILED(r))nexus::Log("preparar-al-mover",r,game.id);
                nexus::Log("preparar-al-mover-revision",r,(u64(scan.complete)<<32)|u64(plan.complete)<<31|u64(plan.tickets_to_save)<<16|u64(res.saved));
            }
            return rc;
        },[this,route,report,game,source,target,move,viaja,huella](Result rc){
            refresh_pending=true;
            const auto text=route+"\n\n"+report->Message();
            if(R_FAILED(rc)){
                const auto corte=source==Target::Usb||target==Target::Usb?nexusapp::diag::ExplicarCorteUsb(*huella,rc):std::string{};
                Report(rc,corte.empty()?text:corte+"\n\n"+text);return;
            }
            const std::string donde=target==Target::Usb?TR("en el USB"):target==Target::Internal?TR("en la consola"):TR("en la SD");
            App::Push<PantallaListo>(true,game.name+(move?TR(" ya está "):TR(" ya tiene una copia "))+donde,report->Message(),
                std::string(TR("Ábrelo desde el menú HOME como siempre. Tus partidas siguen en la consola."))+
                (*viaja==1?TR(" También quedó listo para llevarlo a otra consola."):*viaja==0?TR(" Para llevarlo a otra consola, abre Tu USB › Llevar el USB a otra consola."):""));
        });
    });
}
void Menu::MoveGameOptions(const nexusapp::Game& game,bool move,bool primary){
    if(!game.forwarder_path.empty()){PortTransferOptions(game,move);return;}
    const auto preferred=view::PrimaryRoute(game.bytes,game.location_checked);
    if(primary && preferred.available){BeginTransfer(game,preferred.source,preferred.destination,move);return;}
    auto routes=std::make_unique<Sidebar>(move?"Move game":"Copy game","Choose the source and destination",Sidebar::Side::RIGHT);
    bool available=false;
    if(game.location_checked)for(auto source:{Target::Sd,Target::Usb,Target::Internal})if(game.bytes[static_cast<size_t>(source)]){
        for(auto target:{Target::Usb,Target::Sd,Target::Internal})if(nexus::ValidMove(source,target)){
            available=true;
            const auto route=std::string(nexus::TargetName(source))+" to "+nexus::TargetName(target);
            routes->Add<SidebarEntryCallback>(route,[this,game,source,target,move]{BeginTransfer(game,source,target,move);});
        }
    }
    if(!available){App::Push<OptionBox>("This game's storage is unavailable. Connect the drive, then refresh Installed games. Nothing was changed.","Close",[](auto){});return;}
    App::Push(std::move(routes));
}
void Menu::PortTransferOptions(const nexusapp::Game& game,bool move){
    // Nexus Bacán: seguro contra pasar al USB el HBmenu, apps del sistema o herramientas.
    if(std::string motivo;Protegido(game,&motivo)){
        App::Push<OptionBox>(TR("Esto se queda en la SD\n\n")+motivo+TR("\n\nNo se cambió nada."),TR("Entendido"),[](auto){});return;
    }
    if(!game.forwarder_migratable){Report(nexus::Invalid,"This forwarder's launch settings could not be read safely. Its files were kept. Create a recognised NRO shortcut before transferring this port.");return;}
    auto plan=std::make_shared<nexus::port::Plan>();auto detail=std::make_shared<std::string>();
    App::Push<ProgressBox>(0,"Reading port folder",game.name,[game,move,plan,detail](ProgressBox* p){
            return nexusapp::PreparePortTransfer(p,game,move,*plan,*detail);
        },[this,plan,detail](Result rc){
            if(R_FAILED(rc)){
                if(detail->ends_with(TR("No se cambió nada."))){App::Push<OptionBox>(TR("Esto se queda en la SD\n\n")+*detail,TR("Entendido"),[](auto){});return;}
                Report(rc,*detail+"\n\nCould not prepare the transfer. Check that the port's source files and USB storage are available. Files were not changed.");return;}
            const double gb=1024.0*1024*1024;const double peso=double(plan->bytes)/gb;
            const auto p=GetPolledData();
            ConfirmarMover::Lado o{plan->source_usb?"USB":TR("Tarjeta SD")},d{plan->source_usb?TR("Tarjeta SD"):"USB"};
            const auto libre=[&](bool usb,bool& ok){ok=usb?p.usb_state==1:p.sd_valid;return double(usb?p.usb_free:p.sd_free)/gb;};
            o.antes=libre(plan->source_usb,o.conocido);o.despues=plan->move?o.antes+peso:o.antes;
            d.antes=libre(!plan->source_usb,d.conocido);d.despues=d.antes-peso;
            const bool cabe=!d.conocido||d.despues>=0;
            char sub[256];std::snprintf(sub,sizeof(sub),"%s  ·  %.2f GB",plan->name.c_str(),peso);
            const std::string aviso=!cabe?TR("No cabe en el destino. Libera espacio y vuelve a intentarlo. No se cambió nada."):
                std::string(plan->move?TR("Se mueve la carpeta completa del port y se crea un acceso nuevo en el HOME. Lo de origen se borra solo cuando la copia está comprobada."):
                TR("Se copia la carpeta completa del port y se crea un acceso nuevo en el HOME. Quedan las dos copias."))+TR(" Tus partidas no se tocan.");
            App::Push<ConfirmarMover>(std::string(plan->move?TR("MOVER EL PORT "):TR("COPIAR EL PORT "))+(plan->source_usb?TR("A LA SD"):TR("AL USB")),sub,o,d,aviso,plan->move?TR("Mover"):TR("Copiar"),cabe,[this,plan]{
                auto report=std::make_shared<nexus::port::Report>();
                App::Push<ProgressBox>(0,std::string(plan->move?TR("Moviendo el port "):TR("Copiando el port "))+(plan->source_usb?TR("a la SD"):TR("al USB")),plan->name,[plan,report](ProgressBox* p){
                    const auto rc=nexusapp::TransferPort(p,*plan,*report);
                    // El acceso nuevo del HOME es otro título: se revisan las insignias de todos (cosmético).
                    if(R_SUCCEEDED(rc)){const auto b=nexusapp::RefreshHomeBadges(p);if(R_FAILED(b))nexus::Log("home-badge-after-port",b,plan->application);}
                    return rc;
                },[this,plan,report](Result result){refresh_pending=true;const auto message=report->Message(plan->move);
                    if(R_FAILED(result)){Report(result,message);return;}
                    App::Push<PantallaListo>(true,plan->name+(plan->move?TR(" ya está "):TR(" ya tiene una copia "))+(plan->source_usb?TR("en la SD"):TR("en el USB")),
                        TR("Se creó un acceso nuevo en el menú HOME. El acceso anterior se dejó: bórralo en Configuración cuando pruebes el nuevo."),
                        std::string(TR("Las partidas y ajustes que estaban dentro de la carpeta del port también se pasaron."))+
                        (plan->source_usb?"":TR(" Ya viaja con el USB: en otra consola, Juegos del USB › Ports del USB crea su acceso.")));
                });
            });
        });
}
// Ports del USB: busca los .nro que hay en el USB (los que movió Nexus quedan en
// /homebrew/port-*/sdmc/switch/*/ y los que se copian a mano en /switch/*/) y
// crea el acceso del HOME de los que esta consola todavía no tiene.
void Menu::AgregarPortsDelUsb(){
    DetenerDetalles();
    const auto minus=[](std::string t){for(auto& c:t)c=(char)std::tolower((unsigned char)c);return t;};
    auto con_acceso=std::make_shared<std::set<std::string>>();
    for(const auto& g:games)if(g.usb_forwarder&&!g.forwarder_usb_path.empty())con_acceso->insert(minus(g.forwarder_usb_path));
    auto pendientes=std::make_shared<std::vector<nexusapp::Item>>();
    auto ya=std::make_shared<size_t>(0);auto gen=std::make_shared<u64>(0);
    App::Push<ProgressBox>(0,TR("Buscando ports en el USB"),TR("Solo se lee; todavía no se cambia nada"),[=](ProgressBox* p)->Result{
        std::vector<std::string> carpetas;  // carpetas que contienen las de cada port
        {std::vector<nexusapp::Item> raiz;if(R_SUCCEEDED(nexusapp::ListFiles(true,"/homebrew",raiz,*gen)))
            for(const auto& d:raiz)if(d.directory)carpetas.push_back(d.path+"/sdmc/switch");}
        carpetas.push_back("/switch");
        for(const auto& c:carpetas){
            R_TRY(p->ShouldExitResult());
            std::vector<nexusapp::Item> ports;if(R_FAILED(nexusapp::ListFiles(true,c,ports,*gen)))continue;
            for(const auto& d:ports){
                if(!d.directory)continue;
                std::vector<nexusapp::Item> archivos;if(R_FAILED(nexusapp::ListFiles(true,d.path,archivos,*gen)))continue;
                for(const auto& f:archivos){
                    if(f.directory||f.name.size()<5||minus(f.name.substr(f.name.size()-4))!=".nro")continue;
                    std::string motivo;const auto logico=f.path.substr(f.path.find("/switch/"));
                    if(nexusapp::PortProtegido(logico,motivo))continue;
                    if(con_acceso->count(minus(f.path)))++*ya;else pendientes->push_back(f);
                }
            }
        }
        return 0;
    },[this,pendientes,ya,gen](Result rc){
        if(R_FAILED(rc)){Report(rc,TR("No se pudo leer el USB. Probablemente no está conectado o no está listo: conéctalo y vuelve a intentarlo."));return;}
        if(pendientes->empty()){
            App::Push<OptionBox>(*ya?TR("Todos los ports del USB ya tienen su acceso en esta consola."):TR("No hay ports en el USB.\n\nLos ports que mueves al USB con Nexus aparecen aquí en cualquier consola."),TR("Entendido"),[](auto){});return;
        }
        std::string lista;for(size_t i=0;i<pendientes->size()&&i<8;++i)lista+="•  "+pendientes->at(i).name+"\n";
        if(pendientes->size()>8)lista+="…\n";
        auto consumed=std::make_shared<bool>();
        App::Push<OptionBox>(TR("Ports del USB\n\nEsta consola todavía no tiene acceso a ")+std::to_string(pendientes->size())+(pendientes->size()==1?" port":" ports")+":\n\n"+lista+
            TR("\nSe crea su acceso en el menú HOME. El port, sus partidas y ajustes se quedan en el USB."),TR("Ahora no"),pendientes->size()==1?std::string(TR("Crear 1 acceso")):TR("Crear ")+std::to_string(pendientes->size())+TR(" accesos"),1,[this,pendientes,gen,consumed](auto choice){
            if(*consumed)return;*consumed=true;
            if(!choice||*choice!=1)return;
            auto hechos=std::make_shared<size_t>(0);auto fallos=std::make_shared<std::string>();
            App::Push<ProgressBox>(0,TR("Creando accesos en el HOME"),TR("Los ports se quedan en el USB"),[pendientes,gen,hechos,fallos](ProgressBox* p)->Result{
                for(const auto& item:*pendientes){
                    R_TRY(p->ShouldExitResult());
                    const auto r=nexusapp::CreateHomebrewForwarder(p,item,*gen);
                    if(R_SUCCEEDED(r))++*hechos;else{*fallos+="•  "+item.name+"\n";nexus::Log("ports-usb-acceso",r);}
                }
                return 0;
            },[this,hechos,fallos](Result rc){
                refresh_pending=true;
                if(R_FAILED(rc)&&!*hechos){Report(rc,TR("No se pudieron crear los accesos. Probablemente el USB se desconectó; vuelve a intentarlo."));return;}
                App::Push<PantallaListo>(true,*hechos==1?std::string(TR("1 acceso creado")):std::to_string(*hechos)+TR(" accesos creados"),TR("Ya están en el menú HOME con la marca USB."),
                    fallos->empty()?std::string(TR("Ábrelos con el USB conectado. Sus partidas y ajustes están en el USB.")):TR("Estos no se pudieron crear (probablemente ya tenían un acceso viejo; bórralo en Configuración y repite):\n")+*fallos);
            });
        });
    });
}
void Menu::RefreshBadges(){
    App::Push<ProgressBox>(0,"Refreshing HOME icons","Checking game locations; this can take longer",[](ProgressBox* p){
        return nexusapp::RefreshHomeBadges(p);
    },[this](Result rc){
        Report(rc,R_SUCCEEDED(rc)?"HOME icon refresh finished. Some icons may remain pending if their storage is unavailable. Game files were not changed.":
            "HOME icon refresh stopped. Game files were not changed.");
    });
}
void Menu::LimpiarRestos(){
    DetenerDetalles();
    auto restos=std::make_shared<std::vector<nexusapp::RestoUsb>>();
    App::Push<ProgressBox>(0,TR("Buscando restos en el USB"),TR("Solo se lee; todavía no se borra nada"),[restos](ProgressBox* p){
        return nexusapp::BuscarRestosUsb(p,*restos);
    },[this,restos](Result rc){
        if(R_FAILED(rc)){
            App::Push<OptionBox>(TR("No se pudo revisar el USB\n\nProbablemente el USB no está conectado o no se pudo leer la tabla de ubicaciones. Conéctalo y vuelve a intentar. No se borró nada."),TR("Entendido"),[](auto){});return;
        }
        if(restos->empty()){App::Push<PantallaListo>(true,TR("No hay restos en el USB"),TR("Ningún juego tiene archivos a medias en el USB."),"");return;}
        u64 total=0;std::set<u64> juegos;for(const auto& r:*restos){total+=r.size;juegos.insert(r.app);}
        char t[600];
        std::snprintf(t,sizeof(t),TR("Limpiar restos del USB\n\nHay %zu archivos (%.1f GB) de %zu juegos que se empezaron a mover al USB y se cancelaron.\n\nSolo se borran del USB. Cada uno de esos juegos tiene su copia completa en la SD o la consola, que no se toca. Lo que el sistema usa desde el USB y las copias completas nunca se borran."),
            restos->size(),double(total)/(1024.0*1024*1024),juegos.size());
        App::Push<OptionBox>(t,TR("Cancelar"),TR("Limpiar"),0,[this,restos,total](auto choice){
            if(!choice||*choice!=1)return;
            auto borrados=std::make_shared<size_t>();auto bytes=std::make_shared<u64>();
            App::Push<ProgressBox>(0,TR("Limpiando restos del USB"),TR("No saques el USB"),[restos,borrados,bytes](ProgressBox* p){
                return nexusapp::BorrarRestosUsb(p,*restos,*borrados,*bytes);
            },[this,borrados,bytes](Result rc){
                refresh_pending=true;
                char d[200];std::snprintf(d,sizeof(d),TR("Se borraron %zu archivos y se liberaron %.1f GB en el USB."),*borrados,double(*bytes)/(1024.0*1024*1024));
                if(R_FAILED(rc)){Report(rc,std::string(d)+TR(" Se detuvo antes de terminar; lo que quedó sigue sin usarse y se puede volver a limpiar."));return;}
                App::Push<PantallaListo>(true,TR("USB limpio"),d,TR("Los juegos siguen completos en la SD o la consola."));
            },ProgressBoxOption::None,nexus::safety::Operation::MayWrite);
        });
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
void Menu::Updates(){
    DetenerDetalles();
    // Nexus Bacán: las opciones agrupadas por lo que resuelven, en vez de una
    // lista larga con todo mezclado. Cada grupo abre su propia lista.
    auto options=std::make_unique<Sidebar>(TR("Ayuda y opciones"),TR("Elige un grupo"),Sidebar::Side::RIGHT);
    options->Add<SidebarEntryCallback>(TR("Tu USB"),[this]{
        auto g=std::make_unique<Sidebar>(TR("Tu USB"),TR("Revisar, reparar y limpiar"),Sidebar::Side::RIGHT);
        g->Add<SidebarEntryCallback>(TR("Revisar la conexión del USB"),[this]{
            auto report=std::make_shared<nexus::health::Report>();
            App::Push<ProgressBox>(0,"Checking USB connection",TR("No game files will be changed"),[report](ProgressBox* p){
                return nexusapp::CheckUsbHealth(p,*report);
            },[this,report](Result rc){
                if(R_FAILED(rc)){Report(rc,report->detail);return;}
                if(!report->offer_scan){App::Push<OptionBox>(report->detail,"Back",[](auto){});return;}
                App::Push<OptionBox>(report->detail,"Back","Repair library",0,[this](auto choice){
                    if(choice && *choice==1)RecoverUsbIndexes();
                });
            },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
        });
        g->Add<SidebarEntryCallback>(TR("Revisar mi disco"),[this]{RevisarMiDisco();},false,TR("Modelo, conexión, velocidad y fallos del disco"));
        g->Add<SidebarEntryCallback>(TR("Juegos que se cerraron por el USB"),[this]{VerCierres(false);},false,TR("Qué pasó y si el juego está bien"));
        g->Add<SidebarEntryCallback>(TR("Agregar juegos del USB"),[this]{OpenUsbRepair();},false,TR("Los que trae el USB de otra consola o de antes"));
        g->Add<SidebarEntryCallback>(TR("Agregar ports del USB"),[this]{AgregarPortsDelUsb();},false,TR("Crea en esta consola el acceso de los ports del USB"));
        g->Add<SidebarEntryCallback>(TR("Llevar el USB a otra consola"),[]{nexusapp::DisplayUsbPrepare();},false,TR("Qué juegos del USB pueden usarse en otra consola"));
        g->Add<SidebarEntryCallback>(TR("Reparar"),[this]{Reparar();},false,TR("Revisa qué quedó a medias y te dice qué arreglar"));
        g->Add<SidebarEntryCallback>(TR("Respaldo de las rutas del USB"),[]{nexusapp::DisplayConsoleRoutingBackup();},false,TR("Guardado en la consola por si la SD pierde las suyas"));
        App::Push(std::move(g));
    },false,TR("Conexión, reparar y otra consola"));
    options->Add<SidebarEntryCallback>(TR("Íconos del menú HOME"),[this]{
        auto g=std::make_unique<Sidebar>(TR("Íconos del menú HOME"),TR("La marca USB en los juegos"),Sidebar::Side::RIGHT);
        g->Add<SidebarEntryCallback>(TR("Mostrar la marca USB"),[this]{
            App::Push<ProgressBox>(0,"Enable HOME USB badges","Prepared on SD; game files stay unchanged",[](ProgressBox*){return nexusapp::EnableHomeBadges(true);},[this](Result rc){
                if(R_FAILED(rc)){Report(rc,"Could not enable HOME badges.");return;}
                RefreshBadges();
            });
        });
        g->Add<SidebarEntryCallback>(TR("Ocultar la marca USB"),[this]{
            App::Push<ProgressBox>(0,"Disable HOME USB badges","Keep the cache; use original icons",[](ProgressBox*){return nexusapp::EnableHomeBadges(false);},[this](Result rc){
                Report(rc,R_SUCCEEDED(rc)?"Badges disabled. Restart the console if HOME retains old icons.":"Could not disable badges.");
            });
        });
        g->Add<SidebarEntryCallback>(TR("Color de la marca USB"),[]{App::Push<ColorInsigniaPicker>();},true,TR("Como el tema u otro que te guste"));
        g->Add<SidebarEntryCallback>(TR("Color del ícono de Nexus Bacán"),[]{App::Push<ColorInsigniaPicker>(true);},true,TR("El de esta app en el menú HOME"));
        g->Add<SidebarEntryCallback>(TR("Actualizar los íconos"),[this]{RefreshBadges();});
        App::Push(std::move(g));
    },false,TR("Mostrar, ocultar, color o actualizar la marca USB"));
    options->Add<SidebarEntryCallback>(TR("Tema y colores"),[]{App::Push<TemasPicker>();},true,TR("Cambia los colores de la app"));
    options->Add<SidebarEntryCallback>(TR("Red (SMB / NFS)"),[]{devoptab::DisplayNetworkLocations();},false,TR("Carpetas de la PC para instalar desde la red"));
    options->Add<SidebarEntryCallback>(TR("Ayuda"),[this]{
        auto g=std::make_unique<Sidebar>(TR("Ayuda"),TR("Cómo se usa y versión"),Sidebar::Side::RIGHT);
        g->Add<SidebarEntryCallback>(TR("Cómo usar Nexus Bacán"),[]{
            App::Push<OptionBox>(TR("Cómo se usa\n\nInicio: dos tarjetas grandes. «Pasar juegos al USB» libera la SD: el juego se copia, se comprueba y recién ahí se quita de la SD. «NSP y XCI desde USB» agrega al HOME los NSP y XCI que copiaste al USB, para jugarlos sin instalar. Abajo, una franja te avisa lo que haga falta y Y lo hace.\n\nTus juegos: X pasa el juego elegido al USB o a la SD y A abre más opciones. L y R cambian el filtro: Juegos, SD, USB, Apps y NSP y XCI.\n\nInstalar: busca un NSP, NSZ, XCI o XCZ en la SD o el USB y elige dónde instalarlo. El archivo original se queda. Los ports se instalan; no se abren sin instalar.\n\nArchivos: copia, corta, pega o borra en la SD y el USB. − abre las acciones.\n\nMás: pasar a la PC, cartuchos, homebrew, respaldos, mods y ayuda.\n\nB vuelve y + sale. No desconectes nada durante un traspaso."),TR("Cerrar"),[](auto){});
        });
        g->Add<SidebarEntryCallback>(TR("Primeros pasos"),[]{App::Push<PantallaBienvenida>();});
        g->Add<SidebarEntryCallback>(TR("Un USB, varias consolas"),[]{App::Push<PantallaVariasConsolas>();});
        g->Add<SidebarEntryCallback>(TR("Cómo mover un juego"),[]{
            App::Push<OptionBox>(TR("Mover un juego al USB\n\n1. Entra a Tus juegos. Con L y R eliges el filtro; «SD» muestra lo que puedes pasar. Los ports se mueven igual.\n2. Elige el juego y pulsa X. Primero se revisa dónde está.\n3. Mira el espacio antes y después y pulsa A para moverlo.\n\nSe copia, se comprueba la copia y recién ahí se borra de la SD. Tus partidas no se mueven. Al terminar, el juego queda listo para usarse también en tus otras consolas.\n\nPara otro destino o para quedarte con las dos copias, pulsa A en el juego.\n\nB detiene el traspaso: espera a que termine lo que se está escribiendo antes de sacar nada."),TR("Cerrar"),[](auto){});
        });
        g->Add<SidebarEntryCallback>(TR("Si algo deja de abrir"),[]{
            App::Push<OptionBox>(TR("Si algo deja de abrir\n\n1. Abre un juego de la memoria de la consola. Si abre y los de la SD no, probablemente es la SD: revísala en la PC y, si puede ser falsa, pruébala con h2testw o F3.\n2. Si solo fallan los del USB, desconéctalo, vuelve a conectarlo y entra a Tu USB → Revisar la conexión. Un disco duro necesita su propia fuente de corriente.\n3. Si se queda en el logo de Nintendo, arranca sin el USB. Si así arranca, probablemente es el disco; si no, la SD o el pack.\n\nLa lista de qué juego está en el USB se guarda en la SD: si la SD falla, los del USB tampoco abren.\n\nPara pedir ayuda: Ayuda y opciones › Ayuda › Enviar un reporte a OQB. Llega directo al equipo de OQB con lo que necesitamos para revisarlo."),TR("Cerrar"),[](auto){});
        });
        g->Add<SidebarEntryCallback>(TR("Enviar un reporte a OQB"),[this]{EnviarReporteOqb();},false,TR("Si algo falla, nos llega directo"));
        g->Add<SidebarEntryCallback>(TR("Acerca de Nexus Bacán"),[]{
            App::Push<OptionBox>(VersionBacan()+TR(", de OH! QUÉ BACÁN\n\nBasado en Nexus Manager ")+nexus::updates::VersionBase+TR(" de TR4UNEXUS y en Sphaira (GPL). El código está publicado en github.com/ohquebacan/Nexus-Bacan.\n\nSe actualiza con OQB Updater: la app solo avisa cuando hay una versión nueva; no se descarga sola ni cambia tu firmware ni tus ajustes."),TR("Cerrar"),[](auto){});
        });
        App::Push(std::move(g));
    },false,TR("Cómo se usa, mover un juego, si algo no abre y versión"));
    App::Push(std::move(options));
}
void Menu::CheckForUpdates(){
    // The manual check takes over this launch's prompt and network session.
    startup_update_handled=true;
    nexus::updates::StopStartupCheck();
    auto release=std::make_shared<nexus::updates::Release>();
    auto detail=std::make_shared<std::string>();
    App::Push<ProgressBox>(0,"Checking Manager updates","TechRepairs4U / Nexus-Manager",[release,detail](ProgressBox* p){
        return nexus::updates::Check(p,*release,*detail);
    },[this,release,detail](Result rc){
        if(R_FAILED(rc)){Report(rc,*detail);return;}
        if(nexus::updates::VersionCode(release->version)<=nexus::updates::VersionCode(nexus::updates::Version)){
            App::Push<OptionBox>("Nexus Manager is up to date. Nothing was changed.","Close",[](auto){});return;
        }
        ShowUpdatePrompt(*release);
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
void Menu::OpenUsbRepair(){
    DetenerDetalles();
    if(!HasFocus()||ShouldPop()||!nexus::lifecycle::CanPoll())return;
    startup_usb_handled=true;
    nexusapp::DisplayUsbImport();
}
bool Menu::PollUsbLibraryStartup(){
    if(startup_usb_handled||!HasFocus()||ShouldPop()||!nexus::lifecycle::CanPoll())return false;
    if(App::IsApplet()){startup_usb_handled=true;return false;}
    if(!startup_usb_started){startup_usb_started=true;nexusapp::StartUsbLibraryStartupCheck();}
    // A completed scan waits for an idle library/Home page. It never opens
    // over a browser, operation, another dialog or a pending library refresh.
    if(refresh_pending||(page!=Page::Home&&page!=Page::Installed))return false;
    nexusapp::UsbLibraryStartupResult result;
    if(!nexusapp::TakeUsbLibraryStartupCheck(result))return false;
    startup_usb_handled=true;
    // Nexus Bacán: solo avisar si hay juegos listos para reparar, permisos que faltan o una
    // recuperación pendiente. Los restos de un movimiento cancelado («por revisar») no son
    // un problema del juego y quedan en Y Revisar USB, sin ventana al abrir.
    // Sin nada para agregar no se abre ventana: lo que necesita su archivo original se ve en Y Revisar USB.
    if(!result.pending&&R_SUCCEEDED(result.result)&&!result.repairable_games)return false;
    // Maqueta: si solo hay juegos para agregar, no se abre una ventana: avisa la
    // franja de Inicio (Y Agregar) y la etiqueta de Tus juegos.
    if(!result.pending&&R_SUCCEEDED(result.result)&&result.repairable_games&&!result.missing_ticket_games){
        por_agregar=result.repairable_games;actions_dirty=true;return false;
    }
    std::string text;
    if(result.pending){
        text="A USB game repair needs recovery\n\nAn earlier operation left a saved recovery journal. Review the backup before adding, installing or moving games.\n\nYour USB game files and saves remain in place. No automatic repair has been made."_nx;
    }else if(R_FAILED(result.result)){
        text=std::string("The USB check could not finish"_nx)+"\n\n"+(result.detail.empty()?std::string("Review a fresh scan to see what needs attention. Keep any existing repair backup folders."_nx):result.detail)+
            "\n\n"+"No automatic repair has been made."_nx;
        char code[80]{};snprintf(code,sizeof(code),"\n\n%s 0x%08X","Diagnostic code:"_nx,result.result);text+=code;
    }else{
        text=TR("Este USB trae juegos para agregar\n\nSe pueden agregar: ")+std::to_string(result.repairable_games)+
            TR("\n\nEstán en el USB (de otra consola o de antes) y esta consola todavía no los muestra. Se agregan sin copiar nada: siguen en el USB.");
        if(result.missing_ticket_games)text+="\n\n"+std::to_string(result.missing_ticket_games)+(result.missing_ticket_games==1?TR(" necesita su archivo original"):TR(" necesitan su archivo original"))+TR(" (probablemente comprados en la eShop de otra consola).");
    }
    text+=TR("\n\nTambién puedes hacerlo después con Y Revisar USB en Tus juegos.");
    auto consumed=std::make_shared<bool>();
    App::Push<OptionBox>(text,TR("Ahora no"),result.pending?"Review recovery":R_FAILED(result.result)?"Review USB check":TR("Ver y agregar"),0,[consumed](auto choice){
        if(*consumed)return;*consumed=true;
        if(choice&&*choice==1)nexusapp::DisplayUsbImport();
    });
    return true;
}
bool Menu::PollStartupUpdate(){
    if(!HasFocus() || !nexus::lifecycle::CanPoll())return false;
    // Nexus Bacán: nunca buscar actualizaciones en el repo de Nexus Manager:
    // instalarían su app encima de la nuestra. Se actualiza con OQB Updater.
    // Aquí solo se avisa que hay una versión nueva y dónde actualizarla.
    if(!startup_update_started){startup_update_started=true;
        const std::string v=APP_DISPLAY_VERSION;nexus::updates::StartAvisoBacan(v.substr(0,v.find(' ')));}
    // Nunca encima de un traspaso, una reparación u otro diálogo: espera al Inicio.
    if(startup_update_handled || page!=Page::Home)return false;
    std::string nueva;
    if(!nexus::updates::TakeAvisoBacan(nueva))return false;
    startup_update_handled=true;
    App::Push<OptionBox>(TR("Hay una versión nueva de Nexus Bacán: ")+nueva+TR("\n\nActualízala desde OQB Updater, en la pestaña «Nexus USB». Ahí se pone junto con lo que necesita en la SD. Tus juegos y tus partidas no se tocan."),TR("Entendido"),[](auto){});
    return true;
}
void Menu::ShowUpdatePrompt(const nexus::updates::Release& available){
    auto release=std::make_shared<nexus::updates::Release>(available);
    auto detail=std::make_shared<std::string>();
    const bool standalone=release->kind==nexus::updates::Artifact::Nsp;
    const auto text="A Nexus Manager update is available!\n\nVersion "+release->version+
        (release->preview?" (test release)":"")+"\n\n"+(standalone?
        "Download and install the update for your HOME app? Manager will reopen automatically when it is finished.":
        "Download and install the update? Your current NRO will be kept as a backup, then Manager will reopen automatically.")+
        "\n\nKeep the SD card inserted until Manager reopens. Choose Not now to carry on. Your games, settings and firmware stay unchanged.";
    App::Push<OptionBox>(text,"Not now","Update and restart",0,[this,release,detail](auto choice){
        if(!choice || *choice!=1)return;
        App::Push<ProgressBox>(0,"Nexus Manager update","Downloading, checking and installing",[release,detail](ProgressBox* p){
            return nexus::updates::Install(p,*release,*detail);
        },[this,detail](Result result){
            if(R_FAILED(result)){Report(result,*detail);return;}
            const auto restarted=nexus::updates::RestartUpdatedManager(*detail);
            if(R_FAILED(restarted))Report(restarted,*detail);
        });
    });
}
// Keep the user in the report/exit flow after index publication. B on an issue
// returns to the summary, never to a stale Installed view or another installer.
static void ShowRecoveryResult(std::shared_ptr<nexusapp::RecoveryPlan> plan,Result result,size_t page=SIZE_MAX){
    if(page==SIZE_MAX){
        App::Push<OptionBox>(nexusapp::RecoverySummary(*plan,result,result==Result_TransferCancelled),
            "Details",plan->published?"Exit app":"Done",1,[plan,result](auto choice){
                if(choice && *choice==0)ShowRecoveryResult(plan,result,0);
                else if(plan->published)App::Exit();
            });
        return;
    }
    // Technical diagnostics are optional, never the default result. B always
    // returns to the summary; after publication that summary can only exit.
    const auto text=page==0?plan->detail:nexusapp::RecoveryIssuePage(*plan,page-1);
    // En la última página el botón de la derecha cierra (no repite «Resumen»).
    const bool ultima=page>=plan->issues.size();
    App::Push<OptionBox>(text,page?"Previous":"Summary",
        ultima?(plan->published?"Exit app":"Done"):"Next detail",1,[plan,result,page,ultima](auto choice){
            if(!choice)ShowRecoveryResult(plan,result);
            else if(*choice==0)ShowRecoveryResult(plan,result,page?page-1:SIZE_MAX);
            else if(!ultima)ShowRecoveryResult(plan,result,page+1);
            else if(plan->published)App::Exit();
        });
}
// Nexus Bacán: «Reparar» junta lo que antes eran cuatro opciones. Primero solo lee
// (restos, instalaciones cortadas, instalaciones a medias) y ofrece únicamente
// lo que encontró; la biblioteca del USB siempre se puede reparar.
void Menu::Reparar(){
    DetenerDetalles();
    struct Hallazgos{std::vector<nexusapp::RestoUsb> restos;std::vector<nexusapp::InstallReceipt> cortadas;std::vector<nexusapp::Placeholder> medias;std::vector<nexusapp::MoveCheckpoint> movimientos;};
    auto h=std::make_shared<Hallazgos>();
    App::Push<ProgressBox>(0,TR("Revisando qué hace falta reparar"),TR("Solo se lee; todavía no se cambia nada"),[h](ProgressBox* p)->Result{
        if(R_FAILED(nexusapp::PendingMoves(h->movimientos)))h->movimientos.clear();
        R_TRY(p->ShouldExitResult());
        if(R_FAILED(nexusapp::BuscarRestosUsb(p,h->restos)))h->restos.clear();
        R_TRY(p->ShouldExitResult());
        if(R_FAILED(nexusapp::PendingInstalls(h->cortadas)))h->cortadas.clear();
        for(auto t:{Target::Sd,Target::Internal,Target::Usb}){
            R_TRY(p->ShouldExitResult());
            std::vector<nexusapp::Placeholder> v;
            if(R_SUCCEEDED(nexusapp::ScanPlaceholders(p,t,v)))h->medias.insert(h->medias.end(),v.begin(),v.end());
        }
        return 0;
    },[this,h](Result rc){
        if(R_FAILED(rc))return;
        const bool algo=!h->restos.empty()||!h->cortadas.empty()||!h->medias.empty()||!h->movimientos.empty();
        auto s=std::make_unique<Sidebar>(TR("Reparar"),algo?TR("Esto es lo que encontré"):TR("No quedó nada a medias"),Sidebar::Side::RIGHT);
        char t[96];
        // Primero lo más importante: un movimiento cortado deja el original a medias.
        if(!h->movimientos.empty()){
            std::snprintf(t,sizeof(t),h->movimientos.size()==1?TR("%zu movimiento se cortó"):TR("%zu movimientos se cortaron"),h->movimientos.size());
            s->Add<SidebarEntryCallback>(TR("Terminar movimientos cortados"),[this]{TerminarMovimientos();},false,t);
        }
        if(!h->restos.empty()){
            u64 b=0;for(const auto& r:h->restos)b+=r.size;
            std::snprintf(t,sizeof(t),TR("%.1f GB de movimientos cancelados"),double(b)/(1024.0*1024*1024));
            s->Add<SidebarEntryCallback>(TR("Limpiar restos del USB"),[this]{LimpiarRestos();},false,t);
        }
        if(!h->cortadas.empty()){
            std::snprintf(t,sizeof(t),h->cortadas.size()==1?TR("%zu instalación se cortó"):TR("%zu instalaciones se cortaron"),h->cortadas.size());
            s->Add<SidebarEntryCallback>(TR("Retomar instalaciones cortadas"),[this]{ResumeInstalls();},false,t);
        }
        if(!h->medias.empty()){
            s64 b=0;for(const auto& m:h->medias)b+=m.size;
            std::snprintf(t,sizeof(t),TR("%zu archivos · %.1f GB"),h->medias.size(),double(b)/(1024.0*1024*1024));
            s->Add<SidebarEntryCallback>(TR("Limpiar instalaciones a medias"),[this,h]{placeholders=h->medias;page=Page::Cleanup;selected=0;actions_dirty=true;},false,t);
        }
        s->Add<SidebarEntryCallback>(TR("Reparar la biblioteca del USB"),[this]{RecoverUsbIndexes();},false,TR("Si un juego del USB no aparece o no abre"));
        App::Push(std::move(s));
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
// Un movimiento que se cortó mientras se borraba el original (luz, USB
// desconectado). Se vuelve a comprobar el destino y lo que queda del original
// con los hashes guardados, y solo entonces se borra lo que falta. No se copia otra vez.
void Menu::TerminarMovimientos(){
    auto filas=std::make_shared<std::vector<nexusapp::MoveCheckpoint>>();
    App::Push<ProgressBox>(0,TR("Buscando movimientos cortados"),TR("Solo se lee; todavía no se borra nada"),[filas](ProgressBox*){return nexusapp::PendingMoves(*filas);},[this,filas](Result rc){
        if(R_FAILED(rc)){Report(rc,TR("No se pudo leer un punto de control de movimiento. No se borró nada."));return;}
        if(filas->empty()){App::Notify(TR("No hay movimientos cortados"));return;}
        const auto lugar=[](Target t){return std::string(t==Target::Usb?TR("el USB"):t==Target::Internal?TR("la consola"):TR("la SD"));};
        auto s=std::make_unique<Sidebar>(TR("Terminar movimientos cortados"),TR("Elige cuál terminar"),Sidebar::Side::RIGHT);
        for(const auto& fila:*filas){
            const auto nombre=NombreSug(fila.application);
            const auto ruta=lugar(fila.source)+TR(" → ")+lugar(fila.destination);
            s->Add<SidebarEntryCallback>(nombre,[this,fila,nombre,ruta,lugar]{
                App::Push<OptionBox>(nombre+"\n"+ruta+"\n\n"+TR("Se vuelve a comprobar la copia en ")+lugar(fila.destination)+TR(" y se borra lo que quedó del original. No se copia otra vez. Deja conectados la SD y el USB. Si algo cambió, se detiene sin borrar. Tus partidas no se tocan."),
                    TR("Cancelar"),TR("Terminar"),0,[this,fila,nombre](auto respuesta){
                    if(!respuesta||*respuesta!=1)return;
                    auto report=std::make_shared<nexusapp::TransferReport>();
                    App::Push<ProgressBox>(0,TR("Terminando el movimiento"),nombre,[fila,report](ProgressBox* p){return nexusapp::ResumeMove(p,fila,*report);},
                        [this,report,nombre,fila](Result r){
                            refresh_pending=true;
                            if(R_FAILED(r)){Report(r,report->Message());return;}
                            if(const auto b=nexusapp::RefreshHomeBadgeFor(fila.application);R_FAILED(b))nexus::Log("home-badge-after-resume",b,fila.application);
                            App::Push<PantallaListo>(true,nombre+TR(" terminó de moverse"),report->Message(),TR("Ábrelo desde el menú HOME como siempre. Tus partidas siguen en la consola."));
                        },ProgressBoxOption::None,nexus::safety::Operation::MayWrite);
                });
            });
        }
        App::Push(std::move(s));
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
void Menu::ResumeInstalls(){
    auto rows=std::make_shared<std::vector<nexusapp::InstallReceipt>>();
    App::Push<ProgressBox>(0,"Checking install checkpoints","Inspecting receipts; no game changes",[rows](ProgressBox*){return nexusapp::PendingInstalls(*rows);},[this,rows](Result rc){
        if(R_FAILED(rc)){Report(rc,"Recovery checkpoint unreadable. No game files changed. Keep completion-p3 for diagnosis; do not assume installs are complete.");return;}
        if(rows->empty()){App::Notify("No unfinished USB install checkpoints.");return;}
        auto sidebar=std::make_unique<Sidebar>("Interrupted USB installs","Revalidate files; never replay uncertain writes",Sidebar::Side::RIGHT);
        for(const auto& row:*rows)sidebar->Add<SidebarEntryCallback>(row.path,[this,row]{
            App::Push<OptionBox>("Resume by checking the original package again?\n\n"+std::string(row.usb_source?"USB:":"SD:")+row.path+
                "\n\nConnect the original source and destination. Every reused NCA is rehashed; incomplete placeholders are not trusted. Saves and other games are untouched. Changed/bad files stop this attempt.","Cancel","Recheck + resume",0,[this,row](auto choice){
                if(!choice || *choice!=1)return;
                auto gen=std::make_shared<u64>();
                App::Push<ProgressBox>(0,"Check resume source",row.path,[row,gen](ProgressBox*)->Result{
                    if(row.usb_source){nexus::Client c;nexus::Status s{};R_TRY(c.Query(s));R_UNLESS(s.Available(),nexus::Unavailable);*gen=s.generation;}return 0;
                },[this,row,gen](Result check){
                    if(R_FAILED(check)){Report(check,"USB source is not ready. Nothing resumed.");return;}
                    packages.Clear();usb_source=row.usb_source;generation=*gen;
                    StartBatch(Target::Usb,{{row.path,row.path,row.source_size}});
                });
            });
        });
        App::Push(std::move(sidebar));
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
void Menu::RecoverUsbIndexes(u64 only_application){
    if(App::IsApplet()){Report(nexus::Unavailable,"Open Nexus Manager in full-memory mode (hold R while starting a game), not through Album, then try again.");return;}
    App::Push<OptionBox>(nexusapp::RecoveryConfirmation(only_application!=0),"Cancel","Start",0,[only_application](auto choice){
        if(!choice || *choice!=1)return;
        auto plan=std::make_shared<nexusapp::RecoveryPlan>();
        App::Push<ProgressBox>(0,only_application?"Check and repair":"Repair USB library","Game files and saves are kept",[plan,only_application](ProgressBox* p)->Result{
            R_TRY(nexusapp::ScanUsbRecovery(p,*plan,only_application));
            // Restoring an interrupted whole-library transaction requires its
            // own explicit confirmation; a per-game check must never do it.
            if(plan->pending)return 0;
            if(plan->ready)return nexusapp::ApplyUsbRecovery(p,*plan);
            p->SetOverallTransfer(10000,10000,"Check finished",true);return 0;
        },[plan](Result rc){
            if(R_FAILED(rc) || !plan->pending){ShowRecoveryResult(plan,rc);return;}
            App::Push<OptionBox>("An earlier repair was interrupted\n\nRestore the saved USB library backup before trying another repair? Game files and saves will not be changed.\n\nAfter restoring, close Nexus Manager and fully restart the Switch, then run Repair USB library again.","Not now","Restore backup",0,[plan](auto confirm){
                if(!confirm || *confirm!=1)return;
                App::Push<ProgressBox>(0,"Restoring library backup","Keep storage connected",[plan](ProgressBox* p){return nexusapp::ApplyUsbRecovery(p,*plan);},[plan](Result result){ShowRecoveryResult(plan,result);});
            });
        },ProgressBoxOption::None,nexus::safety::Operation::MayWrite);
    });
}
void Menu::CleanupTargets(){
    auto sidebar=std::make_unique<Sidebar>("Unfinished installs","Read-only scan first",Sidebar::Side::RIGHT);
    for(auto target:{Target::Sd,Target::Internal,Target::Usb})sidebar->Add<SidebarEntryCallback>(nexus::TargetName(target),[this,target]{
        auto result=std::make_shared<std::vector<nexusapp::Placeholder>>();
        App::Push<ProgressBox>(0,"Scan unfinished placeholders",nexus::TargetName(target),[target,result](ProgressBox* p){return nexusapp::ScanPlaceholders(p,target,*result);},[this,result](Result rc){
            if(R_FAILED(rc)){Report(rc,"Cleanup scan failed. Nothing was deleted.");return;}
            placeholders=std::move(*result);page=Page::Cleanup;selected=0;actions_dirty=true;
        });
    });
    App::Push(std::move(sidebar));
}
void Menu::MoreOptions(){
    page=Page::More;selected=0;actions_dirty=true;
}
void Menu::ActivateMore(){
    if(selected==0){nexus::updates::StopStartupCheck();App::Push<extended::Menu>(extended::Mode::Transfer);}
    else if(selected==1)App::Push<extended::Menu>(extended::Mode::Cartridge);
    else if(selected==2){
        auto sources=std::make_unique<Sidebar>("Homebrew apps","Choose the source",Sidebar::Side::RIGHT);
        sources->Add<SidebarEntryCallback>("USB apps and shortcuts",[this]{packages.Clear();usb_source=true;generation=0;path="/";selected=0;page=Page::Homebrew;Refresh();});
        App::Push(std::move(sources));
    }else if(selected==3)App::Push<managertools::Menu>(managertools::Mode::Saves);
    else if(selected==4){selected=0;page=Page::Mods;Refresh();}
    else if(selected==5)Updates();
}
void Menu::Activate(){
    if(App::IsApplet() && page!=Page::Home && page!=Page::More){Report(nexus::Unavailable,"Open Nexus Manager in full-memory mode (hold R while starting a game), not through Album.");return;}
    if(page==Page::Home){
        if(panel_sel>=0){PanelAbrir();return;}
        if(selected<2){if(SlotEsUsb(selected))AbrirJugarUsb();else AbrirLiberar(sug_caso==1?2:0);}
        else if(selected==2){page=Page::Installed;Refresh();}
        else if(selected==3&&GetPolledData().usb_state==1&&dp_listo&&!dp_usb.empty()){ChooseSource(true);}
        else if(selected==3){
            App::Push<InstallSourcesSidebar>([this](Sidebar& sources){
                // Se cierra al elegir: si no, se quedaba encima del explorador y volvía a la primera opción.
                sources.Add<SidebarEntryCallback>("SD card",[this]{ChooseSource(false);},true);
                sources.Add<SidebarEntryCallback>("USB drive",[this]{ChooseSource(true);},true);
                sources.Add<SidebarEntryCallback>(TR("NSP y XCI desde USB"),[this]{OpenDirectNsp();},true,
                    "Link NSPs or game folders on USB, including updates and DLC. Each game gets its own HOME icon and plays from USB."_nx);
                sources.Add<SidebarEntryCallback>(TR("Red de la casa · SMB"),[]{devoptab::DisplayNetworkInstallLocations("SMB");},"Browse SMB and stream NSP, NSZ, XCI or XCZ installs to SD Card or USB Drive.");
                sources.Add<SidebarEntryCallback>(TR("Red de la casa · NFS"),[]{devoptab::DisplayNetworkInstallLocations("NFS");},"Browse NFS and stream NSP, NSZ, XCI or XCZ installs to SD Card or USB Drive.");
                devoptab::AddNetworkInstallShortcuts(sources);
            });
        }
        else if(selected==4)App::Push<managertools::Menu>(managertools::Mode::Volumes);
        else if(selected==5)MoreOptions();
    }else if(page==Page::More)ActivateMore();
    else if(page==Page::Mods)ModActions();
    else if(page==Page::ModFolders && selected<files.size()){path=files[selected].path;Refresh();
    }else if(page==Page::Queue)QueueDetails();
    else if(page==Page::Results)BatchResultDetails();
    else if(page==Page::Installed)GameActions();
    else if((page==Page::Files || page==Page::Homebrew) && selected<files.size()){
        if(page==Page::Homebrew && files[selected].path.empty()){RunProbe();return;}
        auto item=files[selected];if(item.directory){path=item.path;selected=0;Refresh();}
        else if(!packages.Empty())ReviewBatch();
        else if((usb_source || page==Page::Homebrew) && nexus_vsd::Nro(item.path))HomebrewActions(item,generation,usb_source);
        else ChooseInstall(item);
    }else if(page==Page::Cleanup && selected<placeholders.size()){
        const auto item=placeholders[selected];
        App::Push<OptionBox>(std::string("Remove this unfinished placeholder from "_nx)+nexus::TargetName(item.target)+"?\n\n"+nexusapp::HexId(&item.id)+"\n"+utils::formatSizeStorage(item.size)+"\n\n"+"Only proceed if all installers/downloads are stopped and this is a failed install you no longer need. Size alone does not prove it is stale. Registered games, saves and tickets are excluded."_nx,"Cancel","Remove this file",0,[this,item](auto choice){if(choice && *choice==1){
            App::Push<ProgressBox>(0,"Remove reviewed placeholder",nexusapp::HexId(&item.id),[item](ProgressBox*){return nexusapp::RemovePlaceholder(item);},[this,item](Result rc){
                Report(rc,R_SUCCEEDED(rc)?"Unfinished file removed (not recoverable); package can be reinstalled"_nx:"Cleanup stopped. Candidate changed or storage unavailable."_nx);
                if(R_SUCCEEDED(rc))std::erase_if(placeholders,[&](const auto& v){return !memcmp(&v.id,&item.id,sizeof(item.id));});
                selected=0;
            });
        }});
    }
}
// «Tus juegos» en una lista continua: filas de 72 px desde y=164, se ven 426 px.
static constexpr float kFilaTj=72,kTopTj=164,kAltoTj=426;
std::pair<size_t,size_t> Menu::VisiblesTj() const{
    const float pos=desliz_tj.pos;
    const size_t a=size_t(std::max(0.f,std::floor(pos/kFilaTj)));
    const size_t b=std::min(vista.size(),size_t(std::max(0.f,std::ceil((pos+kAltoTj)/kFilaTj)))+1);
    return {std::min(a,b),b};
}
Vec4 Menu::FilaTj(size_t i) const{return {54.f,kTopTj+float(i)*kFilaTj-desliz_tj.pos,748.f,66.f};}

void Menu::Update(Controller* c,TouchInfo* touch){
    if(PollStartupUpdate())return;
    if(PollUsbLibraryStartup())return;
    // La primera vez que se abre Nexus Bacán: la guía corta, una sola vez.
    if(!guia_revisada&&page==Page::Home){
        guia_revisada=true;
        if(FILE* f=std::fopen(kGuiaVista,"rb"))std::fclose(f);
        else{App::Push<PantallaBienvenida>();return;}
    }
    if(det_running){
        RecogerDetalles();
        const bool fin=det_hechos>=det_ids.size();
        if(page!=Page::Installed || fin)DetenerDetalles();
        if(fin)det_completo=true;
    }
    // Sugerencia de Inicio: se revisa en segundo plano mientras se ve Inicio.
    RecogerRevision();
    if(dp_listo_hilo)RecogerDp();
    {   // Al volver a conectar el USB se revisa de nuevo (cambia qué juegos están fuera de la SD).
        const auto usb=GetPolledData().usb_state;
        if(usb!=1&&(!dp_nuevos.empty()||dp_paquetes)){dp_nuevos.clear();dp_paquetes=0;dp_usb.clear();actions_dirty=true;}
        if(usb==1&&sug_usb_antes==2){DetenerSugerencia();sug_intentada=false;}
        if(usb!=sug_usb_antes){actions_dirty=true;if(sug_usb_antes>=1&&usb>=1)det_cache.clear();}
        sug_usb_antes=usb;
    }
    if(page==Page::Home&&HasFocus()&&!sug_intentada&&!sug_running)IniciarSugerencia();
    if(page==Page::Home){const int c=CalcularSugerencia().caso;if(c!=sug_caso){sug_caso=c;actions_dirty=true;}}
    // Los restos se conocen a medida que se revisa cada juego: Y cambia cuando aparecen o se van.
    {const bool hay=RestosUsb()>0;if(hay!=habia_restos){habia_restos=hay;actions_dirty=true;}}
    {const bool hay=SueltosSd()>0;if(hay!=habia_sueltos){habia_sueltos=hay;actions_dirty=true;}}
    if(actions_dirty)SetupActions();
    const auto previous_selection=selected;
    MenuBase::Update(c,touch);
    if(page==Page::Installed && HasFocus()){
        desliz_tj.tocar(*touch,touch->initial.x<812&&touch->initial.y>=kTopTj-4&&touch->initial.y<kTopTj+kAltoTj);
        // Mientras el dedo arrastra o la lista sigue de largo, lo elegido es lo que se ve.
        if(!desliz_tj.libre()&&Count()){
            const float pos=desliz_tj.limitada();
            const size_t primero=size_t(std::ceil(pos/kFilaTj)),ultimo=size_t(std::max(0.f,(pos+kAltoTj-66)/kFilaTj));
            const size_t k=std::min(std::clamp(selected,primero,std::max(primero,ultimo)),Count()-1);
            if(k!=selected){selected=k;actions_dirty=true;}
        }
    }
    if(HasFocus() && touch->is_clicked){
        if(page==Page::Home){
            bool fila=false;
            for(size_t i=0;i<view::HomeCount;++i){const auto r=view::HomeCard(i,home_aviso);if(touch->in_range({r.x,r.y,r.w,r.h})){fila=true;panel_sel=-1;actions_dirty=true;
                // Una portada de «Tus juegos»: abre ese juego.
                if(i==2)for(size_t k=0;k<home_portadas.size();++k){const auto& p=home_portadas[k];if(touch->in_range(p)&&k<jugados.size()){abrir_juego=jugados[k].first;filtro=0;page=Page::Installed;Refresh();return;}}
                if(selected==i)Activate();else selected=i;break;}}
            (void)fila;
        } else if(page==Page::More){
            for(size_t i=0;i<view::MoreCount;++i){const auto r=view::MoreCard(i);if(touch->in_range({r.x,r.y,r.w,r.h})){selected=i;Activate();break;}}
        } else if(page==Page::Files || page==Page::Homebrew || page==Page::Cleanup || page==Page::Queue || page==Page::Results || page==Page::Mods || page==Page::ModFolders){
            const size_t start=selected/7*7;
            for(size_t i=start;i<std::min(Count(),start+7);++i)if(touch->in_range({54,174+(i-start)*60.f,1172,56})){
                if(page==Page::Files && touch->in_range({54,174+(i-start)*60.f,58,56}) && !files[i].directory){selected=i;TogglePackage();}
                else if(selected==i)Activate();else selected=i;
                break;
            }
        } else if(page==Page::Installed) {
            if(touch->in_range({850,110,376,46})){OpenUsbRepair();return;}
            const auto action=view::PrimaryAction();
            if(!games.empty() && touch->in_range({action.x,action.y,action.w,action.h}))GameActions(true);
            if(touch->cur.y>=kTopTj&&touch->cur.y<kTopTj+kAltoTj){
                const auto [a,b]=VisiblesTj();
                for(size_t i=a;i<std::min(Count(),b);++i){
                    const auto r=FilaTj(i);
                    if(touch->in_range(r)){if(selected==i)GameActions();else selected=i;break;}
                }
            }
        }
    }
    if(selected!=previous_selection)actions_dirty=true;
    if(refresh_pending && HasFocus()){refresh_pending=false;det_cache.clear();Refresh();}
    SetSubHeading(page==Page::Home?"Home":page==Page::More?"More":page==Page::Files?std::to_string(packages.Entries().size())+" selected"_nx:
        std::to_string(Count()?selected+1:0)+" / "+std::to_string(Count()));
    if(page==Page::More)SetTitleSubHeading("More / Tools, apps and help");
    else if(page==Page::Files)SetTitleSubHeading(std::string(usb_source?"USB: ":"SD: ")+(VistaJuegos()?std::string("juegos encontrados"):path));
    else if(page==Page::Homebrew)SetTitleSubHeading(std::string(usb_source?"USB Homebrew  /  ":"SD timing apps  /  ")+path);
    else if(page==Page::Mods)SetTitleSubHeading("USB Mods  /  "+mod_folder);
    else if(page==Page::ModFolders)SetTitleSubHeading("Choose USB Atmosphere folder  /  X: Use folder");
    else if(page==Page::Installed)SetTitleSubHeading("Installed games  /  R Repair USB games  /  Left and right change page");
    else if(page==Page::Cleanup)SetTitleSubHeading("Unfinished placeholders only  /  select one to review  /  no automatic deletion");
    else SetTitleSubHeading(VersionBacan());
    PollIcon();
    if(page==Page::Installed && HasFocus()){
        const auto [start,end]=VisiblesTj();
        for(size_t i=start;i<end;++i){
            if(vista[i]==kVarios)continue;
            auto& game=games[vista[i]];const auto key=game.CacheKey();
            const std::vector<u8>* data=nullptr;
            if(!game.homebrew_path.empty()){
                QueueIcon(game);continue;
            }else{
                if(title_requested.insert(game.id).second)title::PushAsync(game.id);
                const auto* result=title::GetAsync(game.id);
                if(!result || (result->status!=title::NacpLoadStatus::Loaded&&result->status!=title::NacpLoadStatus::Error))continue;
                if(result->status==title::NacpLoadStatus::Error||result->icon.empty()){
                    // Su USB no está: nombre e ícono que quedaron guardados. Una sola lectura por juego.
                    if(const auto it=dp_nombre.find(game.id);it!=dp_nombre.end())game.name=it->second;
                    if(!icons.contains(key))if(const int h=IconoSug(game.id);h>0&&icon_checked.insert(key).second){
                        std::vector<u8> jpeg;
                        if(nexusapp::IconoGuardado(game.id,jpeg)){const auto img=ImageLoadIcon(jpeg);
                            if(!img.data.empty())if(const auto handle=nvgCreateImageRGBA(App::GetVg(),img.w,img.h,0,img.data.data());handle>0)icons[key]=handle;}
                    }
                    if(result->status==title::NacpLoadStatus::Error)continue;
                }
                if(result->lang.name[0])game.name.assign(result->lang.name,strnlen(result->lang.name,sizeof(result->lang.name)));
                data=&result->icon;
            }
            if(!icons.contains(key) && data && !data->empty()){
                auto img=ImageLoadIcon(*data);
                if(!img.data.empty()){
                    if(game.badge_state>0){
                        if(img.w!=256 || img.h!=256)img=ImageResize(img.data,img.w,img.h,256,256);
                        sphaira::insignia::Aplicar(img.data.data(),img.data.size(),256);
                    }
                    const auto handle=nvgCreateImageRGBA(App::GetVg(),img.w,img.h,0,img.data.data());
                    if(handle>0)icons[key]=handle;
                }
                break; // one decoded image per frame
            }
        }
        // Bound GPU icon memory regardless of library size.
        for(auto it=icons.begin();it!=icons.end();){
            bool visible=false;
            for(size_t i=start;i<end;++i)visible|=vista[i]!=kVarios&&games[vista[i]].CacheKey()==it->first;
            if(!visible){nvgDeleteImage(App::GetVg(),it->second);icon_checked.erase(it->first);it=icons.erase(it);}else ++it;
        }
    }
}
void Menu::Draw(NVGcontext* vg,Theme* theme){
    MenuBase::Draw(vg,theme);
    const auto fg=theme->GetColour(ThemeEntryID_TEXT),muted=theme->GetColour(ThemeEntryID_TEXT_INFO);
    const auto accent=theme->GetColour(ThemeEntryID_TEXT_SELECTED);
    const auto name_line=[&](const Vec4& r,float size,const std::string& text,bool focus){
        if(!focus){BoundedLine(vg,r,size,fg,text);return;}
        nvgSave(vg);nvgIntersectScissor(vg,r.x,r.y,r.w,r.h);
        row_text_scroll.Draw(vg,true,r.x,r.y+r.h/2,r.w,size,NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE,fg,text);
        nvgRestore(vg);
    };
    const auto path_line=[&](const std::string& text){
        nvgSave(vg);nvgIntersectScissor(vg,54,142,1172,28);
        path_text_scroll.Draw(vg,true,54,156,1172,16,NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE,muted,text);
        nvgRestore(vg);
    };
    // Keep file names and status reports readable over the shared artwork.
    // Nexus Bacán: sin marco grande en ninguna página (como Tus juegos).
    if(page==Page::Home){
        // Nexus Bacán, Inicio en tablero: cada tarjeta muestra lo suyo a la vez.
        {
            home_aviso=por_agregar||CierresNuevos()||RestosUsb()||SueltosSd();
            const auto card=[&](size_t i){const auto r=view::HomeCard(i,home_aviso);return Vec4{r.x,r.y,r.w,r.h};};
            DibujarLiberarSd(vg,card(0),true,selected==0);
            DibujarTarjetaJuegos(vg,card(2),selected==2);
            DibujarTarjetaNsp(vg,card(1),selected==1);
            const char* nombres[]={"Instalar","Archivos","Más"};
            const view::MenuIcon iconos[]={view::MenuIcon::HomeInstall,view::MenuIcon::FileManager,view::MenuIcon::More};
            for(size_t k=0;k<3;++k){
                const auto r=card(k+3);
                violet::Card(vg,r,selected==k+3,false,r.h/2);
                IconoCirculo(vg,iconos[k],r.x+16,r.y+(r.h-44)/2,44);
                TituloTarjeta(vg,{r.x+72,r.y,r.w-84,r.h},20,fg,TR(nombres[k]));
            }
        }
        // Aviso de abajo (solo si hay algo que atender): la misma franja de antes, 38 px más abajo.
        const Vec4 aviso{54,540,1172,56};
        nvgSave(vg);nvgTranslate(vg,0,38);
        if(por_agregar){
            // Maqueta: «Este USB trae N juegos», con el número grande y Y Agregar.
            violet::Shape(vg,aviso,8);
            auto f=violet::Accent();f.a=0.16f;nvgFillColor(vg,f);nvgFill(vg);
            nvgStrokeColor(vg,violet::Accent());nvgStrokeWidth(vg,2);nvgStroke(vg);
            const auto n=std::to_string(por_agregar);
            violet::Title(vg,74,550,34,violet::Accent(),n.c_str());
            const float nx=74+violet::TitleWidth(vg,34,n.c_str())+16;
            const auto frase=std::string(TR("Este USB trae "))+n+(por_agregar==1?TR(" juego que no está"):TR(" juegos que no están"))+TR(" en esta consola · se agregan sin copiar nada");
            BoundedLine(vg,{nx,540,1206-nx-200,56},19,fg,frase.c_str());
            const auto boton=std::string(gfx::getButton(Button::Y))+TR("  Agregar");
            nexusdialog::Button(vg,{1026,548,180,40},boton.c_str(),true);
        }else if(const auto nuevos=CierresNuevos()){
            // Un juego se cerró por el USB: se explica antes de que la persona lo borre o lo reinstale.
            violet::Shape(vg,aviso,8);
            auto f=violet::Gold();f.a=0.12f;nvgFillColor(vg,f);nvgFill(vg);
            nvgStrokeColor(vg,violet::Gold());nvgStrokeWidth(vg,2);nvgStroke(vg);
            const auto& c=cierres.front();
            std::string frase=NombreSug(c.programa&~0xFULL)+TR(" se cerró por el USB ")+nexusapp::diag::Hace(c.cuando);
            if(nuevos>1){char m[48];std::snprintf(m,sizeof(m),TR(" (y %zu más)"),nuevos-1);frase+=m;}
            frase+=TR(" · probablemente el juego no está dañado");
            BoundedLine(vg,{74,540,1206-74-220,56},19,fg,frase);
            const auto boton=std::string(gfx::getButton(Button::Y))+TR("  Ver qué pasó");
            nexusdialog::Button(vg,{1006,548,200,40},boton.c_str(),true);
        }else if(const auto restos=RestosUsb()){
            // Aviso solo: restos de movimientos cancelados que ocupan el USB.
            violet::Shape(vg,aviso,8);
            auto f=violet::Gold();f.a=0.12f;nvgFillColor(vg,f);nvgFill(vg);
            nvgStrokeColor(vg,violet::Gold());nvgStrokeWidth(vg,2);nvgStroke(vg);
            char gb[32];std::snprintf(gb,sizeof(gb),"%.1f GB",double(restos)/(1024.0*1024*1024));
            violet::Title(vg,74,552,30,violet::Gold(),gb);
            const float nx=74+violet::TitleWidth(vg,30,gb)+16;
            BoundedLine(vg,{nx,540,1206-nx-200,56},19,fg,TR("de restos de movimientos cancelados en el USB · se borran sin tocar tus juegos"));
            const auto boton=std::string(gfx::getButton(Button::Y))+TR("  Limpiar");
            nexusdialog::Button(vg,{1026,548,180,40},boton.c_str(),true);
        }else if(const auto sueltos=SueltosSd()){
            // La eShop instala las actualizaciones en la SD aunque el juego esté en el USB.
            violet::Shape(vg,aviso,8);
            auto f=violet::Accent();f.a=0.14f;nvgFillColor(vg,f);nvgFill(vg);
            nvgStrokeColor(vg,violet::Accent());nvgStrokeWidth(vg,2);nvgStroke(vg);
            char gb[32];std::snprintf(gb,sizeof(gb),"%.1f GB",double(sueltos)/(1024.0*1024*1024));
            violet::Title(vg,74,552,30,violet::Accent(),gb);
            const float nx=74+violet::TitleWidth(vg,30,gb)+16;
            BoundedLine(vg,{nx,540,1206-nx-220,56},19,fg,TR("de actualizaciones o DLC de juegos del USB quedaron en la SD · pásalos con el juego"));
            const auto boton=std::string(gfx::getButton(Button::Y))+TR("  Pasar al USB");
            nexusdialog::Button(vg,{1006,548,200,40},boton.c_str(),true);
        }
        nvgRestore(vg);
    }else if(page==Page::More){
        violet::TitleText(vg,54,116,30,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,"More");
        gfx::drawText(vg,54+violet::TitleWidth(vg,30,TR("MÁS"))+18,123,18,muted,TR("Herramientas, apps y ayuda"));
        const char* names[]={"PC transfer","Cartridges","Homebrew apps","Save backups","Game mods","Help & recovery"};
        const char* desc[]={TR("Pasa archivos entre tu PC y la consola, por cable o Wi-Fi."),TR("Mira tu cartucho o guarda una copia."),TR("Abre apps del USB y crea accesos en el HOME."),TR("Respalda tus partidas o restaura un respaldo."),TR("Revisa y administra mods de juegos."),TR("Guías, reparaciones y temas.")};
        const view::MenuIcon symbols[]={view::MenuIcon::MorePc,view::MenuIcon::MoreCartridge,view::MenuIcon::Homebrew,view::MenuIcon::MoreSave,view::MenuIcon::Mods,view::MenuIcon::MoreHelp};
        static_assert(std::size(names)==view::MoreCount && std::size(desc)==view::MoreCount && std::size(symbols)==view::MoreCount);
        for(size_t i=0;i<view::MoreCount;++i){
            const auto r=view::MoreCard(i);const bool focus=i==selected;
            violet::Card(vg,{r.x,r.y,r.w,r.h},focus);
            IconoCirculo(vg,symbols[i],r.x+22,r.y+20,60);
            TituloTarjeta(vg,{r.x+98,r.y+20,r.w-116,60},22,fg,TR(kMasNombres[i]));
            nvgSave(vg);nvgTextLineHeight(vg,1.35f);
            gfx::drawTextBox(vg,r.x+22,r.y+104,18,r.w-44,muted,desc[i]);
            nvgRestore(vg);
        }
        BoundedLine(vg,{54,602,1172,31},17,muted,"Open a tool with A. Press B to return home.");
    }else if(page==Page::Mods || page==Page::ModFolders){
        const bool choosing=page==Page::ModFolders;
        violet::TitleText(vg,54,114,30,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,choosing?"Choose an Atmosphere folder":"Game mods on USB");
        path_line(choosing?path:mod_folder);
        const size_t start=selected/7*7;
        for(size_t i=start;i<std::min(Count(),start+7);++i){const float y=174+(i-start)*60;const Vec4 row{54,y,1172,56};
            violet::Card(vg,row,i==selected,true);
            const auto name=choosing?files[i].name:(mods[i].ips?"IPS / ":"Game / ")+mods[i].name;
            const auto state=choosing?std::string("Open"):std::string(mods[i].registered?"Registered":"New")+" / "+(mods[i].ips?"IPS":mods[i].romfs?(mods[i].exefs?"RomFS + ExeFS":"RomFS"):"ExeFS");
            if(choosing)MenuIcon(vg,view::MenuIcon::Folder,70,y+8,40,accent);
            const float text_x=choosing?120:72;
            name_line({text_x,y,832-text_x,56},20,name,i==selected);
            BoundedLine(vg,{856,y,352,56},17,accent,state,true);
        }
        if(!Count())Text(vg,640,320,23,NVG_ALIGN_CENTER,fg,choosing?"No subfolders. X selects this folder.":"No supported mods here. Y: choose another Atmosphere folder.");
        BoundedLine(vg,{54,602,1172,31},16,muted,choosing?"Enter the folder containing contents or exefs_patches, then press X.":"Review before applying. Game data stays on USB; boot files and system modules are excluded.");
    }else if(page==Page::Installed){
        violet::TitleText(vg,54,114,30,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,"Installed games");
        float fin_filtros=54;
        {
            // Filtros como pestañas (L/R), con cuántos hay en cada uno.
            const char* nombres[]={TR("Todos"),TR("Juegos"),"SD","USB","Apps",TR("NSP y XCI")};
            float tx=54+violet::TitleWidth(vg,30,TR("TUS JUEGOS"))+26;
            gfx::drawText(vg,tx,122,15,muted,gfx::getButton(Button::L));
            tx+=30;
            const int tabs=DpJugables()?6:5;
            for(int f=0;f<tabs;++f){
                size_t n=0;for(const auto& g:games)n+=Visible(g,f);
                char t[48];std::snprintf(t,sizeof(t),"%s %zu",nombres[f],n);
                nvgSave(vg);nvgFontSize(vg,16);float bb[4]{};nvgTextBounds(vg,0,0,t,nullptr,bb);nvgRestore(vg);
                const float w=bb[2]-bb[0]+22;
                const bool on=f==filtro;
                violet::Shape(vg,{tx,114,w,32},16);
                if(on){nvgFillColor(vg,violet::Accent());nvgFill(vg);}
                else{nvgStrokeColor(vg,violet::Line());nvgStrokeWidth(vg,1);nvgStroke(vg);}
                gfx::drawText(vg,tx+w/2,130,16,on?violet::OnAccent():muted,t,NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
                tx+=w+8;
            }
            gfx::drawText(vg,tx+2,122,15,muted,gfx::getButton(Button::R));
            fin_filtros=tx+36;
        }
        if(!games.empty() && vista.empty()){
            violet::TitleText(vg,412,300,24,NVG_ALIGN_CENTER,fg,TR("Nada en este filtro"));
            Text(vg,412,344,18,NVG_ALIGN_CENTER,muted,TR("Usa L o R para ver otro filtro."));return;
        }
        if(games.empty()){
            violet::TitleText(vg,640,296,28,NVG_ALIGN_CENTER,fg,"Your game library is empty");
            Text(vg,640,340,20,NVG_ALIGN_CENTER,muted,"Already have games installed on USB? Choose Repair USB games.");
            Text(vg,640,376,18,NVG_ALIGN_CENTER,muted,"For NSP, NSZ, XCI or XCZ files, go back to Install games.");return;
        }
        desliz_tj.paso(float(vista.size())*kFilaTj-6-kAltoTj,float(selected)*kFilaTj,float(selected)*kFilaTj+66,kAltoTj);
        const auto [start,end]=VisiblesTj();
        auto page_label=TR("Página ")+std::to_string(selected/view::PageSize+1)+"/"+std::to_string((vista.size()+view::PageSize-1)/view::PageSize);
        // Sin pisar los filtros: mientras revisa, «Revisando N de M» y el orden (sin la página).
        {const char* ord[]={"",TR("Más pesados"),TR("Menos usados"),TR("Por nombre")};
         const bool hay_orden=orden_tj>0&&orden_tj<4;
         if(det_running)page_label=TR("Revisando ")+std::to_string(det_hechos.load())+"/"+std::to_string(det_ids.size());
         else if(hay_orden)page_label=std::string(ord[orden_tj])+"  ·  "+page_label;}
        if(por_agregar){
            const auto t=std::string(TR("El USB trae "))+std::to_string(por_agregar)+(por_agregar==1?TR(" juego para agregar"):TR(" juegos para agregar"));
            violet::Pill(vg,1226,130,t.c_str(),violet::Accent());
        }else if(const auto restos=RestosUsb()){
            char t[80];std::snprintf(t,sizeof(t),TR("%.1f GB de restos en el USB"),double(restos)/(1024.0*1024*1024));
            violet::Pill(vg,1226,130,t,violet::Gold());
        }else if(fin_filtros<1226-60)BoundedLine(vg,{fin_filtros,114,1226-fin_filtros,32},16,muted,page_label,true);
        // Dónde está cada juego, como píldora: SD en dorado, USB en el acento.
        const auto pill_of=[this](const nexusapp::Game& g,std::string& text,NVGcolor& colour)->bool{
            colour=violet::Lilac();
            if(g.EnOtroUsb()){text=TR("OTRO USB");return true;}
            // Sin instalar: se abre desde su archivo en el USB.
            if(dp_juegos.contains(g.id)){const auto t=TipoDp(g);text=t.empty()?std::string("USB NSP/XCI"):"USB "+t;colour=violet::Accent();return true;}
            if(!g.homebrew_path.empty()){text="APP";return true;}
            if(g.faltan){text=TR("INCOMPLETO");colour=violet::Red();return true;}
            if(g.usb_sin_conectar && !g.bytes[0] && !g.bytes[1]){text="USB";return true;}
            // Accesos directos a ports: gris, no son juegos instalados.
            if(!g.forwarder_path.empty()){text=g.usb_forwarder?"USB":"SD";return true;}
            if(!g.location_checked){if(g.badge_state==1){text="USB";colour=violet::Accent();return true;}return false;}
            const bool sd=g.bytes[0],in=g.bytes[1],usb=g.bytes[2];
            if(sd+in+usb>1){text=std::string(sd?"SD":"")+(sd&&(in||usb)?" + ":"")+(in?TR("CONSOLA"):"")+(in&&usb?" + ":"")+(usb?"USB":"");colour=violet::AccentStrong();return true;}
            if(usb){text="USB";colour=violet::Accent();return true;}
            if(sd){text="SD";colour=violet::AccentStrong();return true;}   // el color de la barra de la SD
            if(in){text=TR("CONSOLA");return true;}
            return false;
        };
        const auto size_of=[this](const nexusapp::Game& g)->std::string{
            const u64 total=g.bytes[0]+g.bytes[1]+g.bytes[2];
            if(g.EnOtroUsb())return TR("No está en este USB · conecta el suyo");
            if(dp_juegos.contains(g.id)){const auto t=TipoDp(g);return std::string(TR("Se abre desde su "))+(t.empty()?std::string("NSP/XCI"):t)+TR(" en el USB");}
            if(!g.homebrew_path.empty())return TR("App homebrew en el USB");
            if(!g.forwarder_path.empty())return g.usb_forwarder?TR("Acceso a un port · en el USB"):TR("Acceso a un port · en la SD");
            if(g.faltan){char b[96];std::snprintf(b,sizeof(b),TR("Faltan archivos · %.1f GB no están"),double(g.bytes_faltan)/(1024.0*1024*1024));return b;}
            if(g.usb_sin_conectar && !g.bytes[0] && !g.bytes[1])return TR("En el USB · conéctalo para jugarlo");
            if(!g.location_checked)return TR("Revisando dónde está…");
            if(!total)return TR("Sin archivos instalados");
            // Tres estados con el mismo nombre en todas partes: «En la SD»,
            // «Instalado en el USB» y «Sin instalar» (arriba).
            const bool sd=g.bytes[0],in=g.bytes[1],usb=g.bytes[2];
            const char* donde=sd+in+usb>1?TR("En varios lugares"):usb?TR("Instalado en el USB"):sd?TR("En la SD"):TR("En la consola");
            char b[128];
            if(JuegosOunce().contains(g.id))std::snprintf(b,sizeof(b),TR("Port de Ounce2NX · %.1f GB en la SD"),double(total+PesoOunce(g.id))/(1024.0*1024*1024));
            else std::snprintf(b,sizeof(b),"%s · %.1f GB",donde,double(total)/(1024.0*1024*1024));
            return b;
        };
        nvgSave(vg);nvgIntersectScissor(vg,40,158,780,kAltoTj+12);
        for(size_t i=start;i<end;++i){
            if(vista[i]==kVarios){
                // Fila «Mover varios al USB» (maqueta «Elegir qué mover»).
                const auto r=FilaTj(i);
                violet::Card(vg,{r.x,r.y,r.w,r.h},i==selected);
                violet::Card(vg,{r.x+8,r.y+7,52,52},false,true);
                MenuIcon(vg,view::MenuIcon::HomeLibrary,r.x+14,r.y+13,40,violet::Accent());
                name_line({r.x+76,r.y+7,r.w-76-22,28},22,TR("Mover varios al USB"),i==selected);
                BoundedLine(vg,{r.x+76,r.y+36,r.w-76-22,24},16,muted,TR("Con casillas, ordenados por peso o por uso"));
                continue;
            }
            const auto& game=games[vista[i]];const auto r=FilaTj(i);
            violet::Card(vg,{r.x,r.y,r.w,r.h},i==selected);
            const auto it=icons.find(game.CacheKey());
            gfx::drawImage(vg,r.x+8,r.y+7,52,52,it==icons.end()?App::GetDefaultImage():it->second,8);
            std::string pill;NVGcolor pill_colour;
            const bool has_pill=pill_of(game,pill,pill_colour);
            const float right=has_pill?150:22;
            name_line({r.x+76,r.y+7,r.w-76-right,28},22,game.name,i==selected);
            BoundedLine(vg,{r.x+76,r.y+36,r.w-76-right,24},16,muted,size_of(game));
            if(has_pill)violet::Pill(vg,r.x+r.w-18,r.y+r.h/2,pill.c_str(),pill_colour);
        }
        nvgRestore(vg);
        if(EnVarios()){
            const auto detail=view::DetailPanel();
            violet::Card(vg,{detail.x,detail.y,detail.w,detail.h},false,true);
            violet::TitleText(vg,detail.x+22,detail.y+24,24,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,TR("Mover varios"));
            nvgSave(vg);nvgTextLineHeight(vg,1.4f);
            gfx::drawTextBox(vg,detail.x+22,detail.y+70,18,detail.w-44,muted,
                TR("Todos los juegos de la SD con su casilla, cuánto pesan y hace cuánto no los abres.\n\nOrdénalos por peso o por uso, marca uno por uno o en lote, y mira cuánto cabe en el USB antes de moverlos."));
            nvgRestore(vg);
            const auto pa=view::PrimaryAction();
            // Una sola señal: A en el pie y A en el botón hacen lo mismo.
            const auto label=std::string(gfx::getButton(Button::A))+TR("  Elegir juegos");
            nexusdialog::Button(vg,{pa.x,pa.y,pa.w,pa.h},label.c_str(),true);
            return;
        }
        const auto& game=*Elegido();const auto detail=view::DetailPanel();
        violet::Card(vg,{detail.x,detail.y,detail.w,detail.h},false,true);
        const auto icon=icons.find(game.CacheKey());
        gfx::drawImage(vg,detail.x+20,detail.y+20,96,96,icon==icons.end()?App::GetDefaultImage():icon->second,10);
        {
            // Nombre en Upheaval, achicado hasta que entre; si es muy largo, en dos líneas normales.
            const float nw=detail.w-152;
            float size=24;
            const auto ancho=[&](float s){nvgFontSize(vg,s);float b[4]{};return nvgTextBounds(vg,0,0,game.name.c_str(),nullptr,b);};
            nvgSave(vg);
            while(size>17 && ancho(size)>nw)size-=1;
            // Dos líneas caben arriba del tipo sin pisarlo.
            const bool una=ancho(size)<=nw;
            nvgRestore(vg);
            if(una)TituloTarjeta(vg,{detail.x+132,detail.y+18,nw,34},size,fg,game.name);
            else nexusdialog::Body(vg,{detail.x+132,detail.y+16,nw,44},game.name.c_str(),17);
            // Qué es, en una palabra (el ID queda en Manage › información).
            const char* tipo=!game.homebrew_path.empty()?TR("app del USB"):!game.forwarder_path.empty()?(Protegido(game)?TR("app o herramienta"):"port"):
                JuegosOunce().contains(game.id)?TR("port de Ounce2NX (NSP)"):TR("juego");
            gfx::drawText(vg,detail.x+132,detail.y+(una?60:66),15,muted,tipo);
            std::string pill;NVGcolor pill_colour;
            if(pill_of(game,pill,pill_colour)){
                nvgSave(vg);nvgFontSize(vg,15);float b[4]{};nvgTextBounds(vg,0,0,pill.c_str(),nullptr,b);nvgRestore(vg);
                violet::Pill(vg,detail.x+132+(b[2]-b[0])+20,detail.y+100,pill.c_str(),pill_colour);
            }
        }
        // Antes y después del espacio libre, cuando se sabe a dónde iría.
        const auto route=view::PrimaryRoute(game.bytes,game.location_checked);
        float hint_y=detail.y+140;
        if(route.available && game.homebrew_path.empty() && game.forwarder_path.empty()){
            const auto p=GetPolledData();
            const u64 total=game.bytes[0]+game.bytes[1]+game.bytes[2];
            const auto src=static_cast<size_t>(route.source),dst=static_cast<size_t>(route.destination);
            const auto free_of=[&](size_t t,bool& ok)->double{
                ok=true;
                if(t==0){ok=p.sd_valid;return double(p.sd_free);}
                if(t==1){ok=p.emmc_valid;return double(p.emmc_free);}
                ok=p.usb_state==1;return double(p.usb_free);
            };
            const char* names[]={"SD free","Console free","USB free"};
            const auto box=[&](size_t t,float x,double delta,bool good){
                bool ok;const double now=free_of(t,ok);
                violet::Card(vg,{x,hint_y,178,74},false,true);
                gfx::drawText(vg,x+12,hint_y+10,14,muted,names[t]);
                char b[64];
                if(ok)std::snprintf(b,sizeof(b),"%.1f → %.1f GB",now/(1024.0*1024*1024),(now+delta)/(1024.0*1024*1024));
                else std::snprintf(b,sizeof(b),"%s",t==2?TR("Conecta el USB"):TR("Sin leer"));
                gfx::drawText(vg,x+12,hint_y+38,18,!ok?violet::Gold():good?violet::Accent():fg,b);
            };
            // Menos de 100 MB: en lugar de «15.6 → 15.6 GB», dicho con palabras.
            if(game.bytes[src]<100ULL*1024*1024){
                violet::Card(vg,{detail.x+20,hint_y,364,74},false,true);
                BoundedLine(vg,{detail.x+32,hint_y+10,340,24},17,fg,TR("Pesa muy poco"));
                BoundedLine(vg,{detail.x+32,hint_y+38,340,24},15,muted,TR("Moverlo casi no libera espacio."));
            }else{
                box(src,detail.x+20,double(game.bytes[src]),true);
                box(dst,detail.x+206,-double(game.bytes[src]),false);
            }
            hint_y+=92;
        }
        char faltan_txt[320];
        std::snprintf(faltan_txt,sizeof(faltan_txt),TR("Faltan %u archivos de este juego (%.1f GB): la consola lo tiene registrado, pero los archivos no están. No se puede mover así. Reinstálalo o bórralo desde Configuración > Gestión de datos."),
            unsigned(game.faltan),double(game.bytes_faltan)/(1024.0*1024*1024));
        char restos_txt[300];
        std::snprintf(restos_txt,sizeof(restos_txt),TR("Quedaron %.1f GB en el USB de un movimiento cancelado; el juego sigue completo en la SD. Se borran con Ayuda y opciones > Tu USB > Reparar."),double(game.restos[2])/(1024.0*1024*1024));
        const char* hint=!game.homebrew_path.empty()?"Open this app or create a HOME shortcut.":
            (game.restos[2] && !game.faltan && (game.bytes[0]||game.bytes[1]))?restos_txt:
            game.faltan?faltan_txt:
            game.EnOtroUsb()?TR("No está en el USB conectado. Lo más probable es que esté en otro: conéctalo para jugarlo. Si lo borraste de ese USB, vuelve a instalarlo."):
            (game.usb_sin_conectar && !game.bytes[0] && !game.bytes[1])?TR("Este juego quedó en el USB la última vez. Conecta el USB para jugarlo o moverlo."):
            Protegido(game)?TR("Es del sistema o una herramienta: se queda en la SD para que el Álbum y la app sigan funcionando."):
            NoVaAlUsb(game)?TR("Es un port o una app empaquetada como juego: se queda en la SD, porque desde el USB el menú HOME no lo puede abrir."):
            !game.forwarder_path.empty()?TR("Es un acceso directo a un port: se mueve el port, no un juego instalado. Tus partidas no se tocan."):
            game.location_checked?"The game, its update and DLC move together. Your saves stay on the console.":"Press A or X to check where this game is. Nothing is moved yet.";
        nexusdialog::Body(vg,{detail.x+20,hint_y,detail.w-40,80},hint,18);
        const auto action=view::PrimaryAction();const auto label=std::string("X  ")+(dp_juegos.contains(game.id)?std::string(TR("Opciones del USB")):PrimaryLabel(game));
        const bool bloqueado=Protegido(game)||game.faltan;
        nexusdialog::Button(vg,{action.x,action.y,action.w,action.h},bloqueado?(game.faltan?TR("Faltan archivos"):TR("Se queda en la SD")):label.c_str(),!bloqueado);
    }else if(page==Page::Queue || page==Page::Results){
        const bool results=page==Page::Results;
        const char* heading=results?(batch_result && batch_result->result?"Batch stopped":"Batch complete"):"Install queue";
        violet::TitleText(vg,54,114,30,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,heading);
        std::string subtitle;
        if(results && batch_result){
            subtitle=std::to_string(batch_result->Count(nexus::batch::State::Installed))+" installed / "+
                std::to_string(batch_result->Count(nexus::batch::State::Failed))+" failed / "+
                std::to_string(batch_result->Count(nexus::batch::State::Cancelled))+" cancelled / "+
                std::to_string(batch_result->Count(nexus::batch::State::Pending))+" not attempted   |   "+batch_source+" to "+nexus::TargetName(batch_result->target);
        }else subtitle="Selection order is install order. Use L/R to arrange base, update, then DLC.";
        BoundedLine(vg,{54,142,1172,28},16,muted,subtitle);
        const size_t start=selected/7*7;
        for(size_t i=start;i<std::min(Count(),start+7);++i){
            const auto& e=results?batch_result->items[i].entry:packages.Entries()[i];
            const float y=174+(i-start)*60;const Vec4 row{54,y,1172,56};
            violet::Card(vg,row,i==selected,true);
            BoundedLine(vg,{72,y,44,56},18,accent,std::to_string(i+1));
            name_line({128,y,736,56},20,e.name,i==selected);
            const auto status=results?(batch_result->items[i].state==nexus::batch::State::Installed &&
                batch_result->items[i].detail.find("icon refresh pending")!=std::string::npos?
                std::string("Installed - icon refresh pending"):std::string(nexus::batch::StateName(batch_result->items[i].state))):utils::formatSizeStorage(e.size);
            auto color=muted;
            if(results){const auto state=batch_result->items[i].state;color=state==nexus::batch::State::Installed?accent:state==nexus::batch::State::Failed?violet::Red():muted;}
            BoundedLine(vg,{888,y,320,56},17,color,status,true);
        }
        if(!Count())Text(vg,640,320,25,NVG_ALIGN_CENTER,fg,"No packages selected");
        const auto detail=results && batch_result?"Stage: "+batch_result->stage+"  /  A: file result  /  Saved: switch/nexusmanager/batch-last.log":
            "Source files: "+utils::formatSizeStorage(packages.Bytes())+" (not installed size)  /  +: choose SD, Internal Storage or USB";
        BoundedLine(vg,{54,602,1172,31},16,muted,detail);
    }else if(VistaJuegos()){
        // Nexus Bacán: juegos encontrados, agrupados; las carpetas con X.
        size_t juegos=0;for(const auto& e:encontrados)juegos+=e.primero;
        violet::TitleText(vg,54,114,30,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,usb_source?"Instalar desde el USB":"Instalar desde la SD");
        BoundedLine(vg,{54,142,1172,28},16,muted,juegos==1?std::string("1 juego encontrado"):std::to_string(juegos)+" juegos encontrados");
        if(!Count()){
            Text(vg,640,300,25,NVG_ALIGN_CENTER,fg,"No encontré juegos aquí");
            Text(vg,640,340,18,NVG_ALIGN_CENTER,muted,"Busca NSP, XCI, NSZ y XCZ hasta 3 carpetas adentro. Pulsa X para ver las carpetas.");
            return;
        }
        const size_t start=selected/7*7;
        for(size_t i=start;i<std::min(Count(),start+7);++i){
            const float y=174+(i-start)*60;const Vec4 row{54,y,1172,56};
            violet::Card(vg,row,i==selected,true);
            const auto& f=files[i];const Encontrado e=i<encontrados.size()?encontrados[i]:Encontrado{f.name,0,false,true};
            const bool marked=packages.Contains(f.path);
            gfx::drawRect(vg,72,y+14,30,28,marked?violet::AccentStrong():violet::Line(),6);
            if(marked)Text(vg,87,y+20,13,NVG_ALIGN_CENTER|NVG_ALIGN_TOP,accent,std::to_string(packages.Index(f.path)+1).c_str());
            // Las actualizaciones y DLC van un poco adentro, debajo de su juego.
            const float tx=e.primero?120.f:148.f;
            if(e.primero)name_line({tx,y,820-tx,56},21,e.juego,i==selected);
            else{
                if(i==selected)name_line({tx,y,820-tx,56},19,e.juego,true);
                else BoundedLine(vg,{tx,y,820-tx,56},19,muted,e.juego);
            }
            const auto punto=f.name.find_last_of('.');
            std::string ext=punto==std::string::npos?"":f.name.substr(punto+1);
            for(auto& c:ext)if(c>='a'&&c<='z')c-=32;
            const char* tipo=e.tipo==0?"BASE":e.tipo==1?"ACT.":"DLC";
            violet::Pill(vg,990,y+28,(std::string(tipo)+" · "+ext).c_str(),e.tipo==0?accent:e.tipo==1?violet::AccentStrong():muted);
            BoundedLine(vg,{1000,y,208,56},17,e.instalado&&e.tipo==0?accent:muted,
                e.instalado&&e.tipo==0?"Ya instalado":utils::formatSizeStorage(f.size),true);
        }
        // ¿Cabe? Lo elegido contra el espacio libre de cada destino.
        const auto& d=GetPolledData();
        std::string pie;
        if(packages.Empty())pie=TR("A instala el juego elegido. Para varios: márcalos con Y (o todos con R) y + los instala juntos.");
        else{
            const u64 b=packages.Bytes();
            const auto cabe=[&](const char* n,u64 libre,bool ok){return ok?std::string(n)+(b<=libre?" sí":" no")+" ("+utils::formatSizeStorage(libre)+" libres)":std::string();};
            pie=std::to_string(packages.Entries().size())+" elegidos, "+utils::formatSizeStorage(b)+".  Cabe en: "+
                cabe("SD",d.sd_valid?u64(d.sd_free):0,d.sd_valid);
            if(d.usb_state==1)pie+=" · "+cabe("USB",d.usb_free,true);
            pie+="   + para instalar";
        }
        BoundedLine(vg,{54,602,1172,31},16,muted,pie);
    }else{
        const bool browsing=page==Page::Files || page==Page::Homebrew;
        const auto heading=page==Page::Cleanup?std::string("Unfinished installations"):page==Page::Homebrew?std::string(usb_source?"Homebrew apps on USB":"SD apps for startup timing"):std::string(package_game_id?"Link to "_nx+package_game_name:direct_nsp?std::string("Direct NSP Link"_nx):usb_source?"Install from USB":"Install from SD");
        violet::TitleText(vg,54,114,30,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,heading.c_str());
        path_line(page==Page::Cleanup?"Review one file at a time; registered games are excluded.":path);
        if(!Count()){Text(vg,640,320,25,NVG_ALIGN_CENTER,fg,page==Page::Cleanup?"Nothing to clean up":"This folder is empty. Press B to go back.");return;}
        const size_t start=selected/7*7;
        for(size_t i=start;i<std::min(Count(),start+7);++i){
            const float y=174+(i-start)*60;const Vec4 row{54,y,1172,56};
            violet::Card(vg,row,i==selected,true);
            const bool folder=browsing && files[i].directory;
            const std::string name=browsing?files[i].name:nexusapp::HexId(&placeholders[i].id);
            const u64 size=browsing?files[i].size:placeholders[i].size;
            const bool selectable=page==Page::Files && !files[i].directory && nexus::batch::ValidEntry({files[i].name,files[i].path,files[i].size});
            if(selectable){
                const bool marked=packages.Contains(files[i].path);
                gfx::drawRect(vg,72,y+14,30,28,marked?violet::AccentStrong():violet::Line(),6);
                if(marked)Text(vg,87,y+20,13,NVG_ALIGN_CENTER|NVG_ALIGN_TOP,accent,std::to_string(packages.Index(files[i].path)+1).c_str());
            }
            if(folder)MenuIcon(vg,view::MenuIcon::Folder,70,y+8,40,accent);
            const float text_x=browsing?120:72;
            name_line({text_x,y,(selectable?915.f:976.f)-text_x,56},21,name,i==selected);
            if(selectable){
                const auto punto=files[i].name.find_last_of('.');
                std::string ext=punto==std::string::npos?"":files[i].name.substr(punto+1);
                for(auto& c:ext)if(c>='a'&&c<='z')c-=32;
                if(!ext.empty())violet::Pill(vg,990,y+28,ext.c_str(),ext[0]=='X'?violet::AccentStrong():accent);
            }
            const auto label=folder?std::string("Open folder"):page==Page::Homebrew && files[i].path.empty()?std::string("Built-in"):
                browsing && usb_source && !files[i].directory && nexus_vsd::Nro(files[i].path)?std::string(envIsNso()?"NRO / Shortcut":"NRO / Launch"):utils::formatSizeStorage(size);
            BoundedLine(vg,{1000,y,208,56},18,muted,label,true);
        }
        if(page==Page::Files && (direct_nsp || package_game_id))BoundedLine(vg,{54,602,1172,31},16,muted,CanLinkFolder()?"Press L to link this game folder, or select individual files with Y."_nx:
            package_game_id?"Select just the new update or DLC. Use Y for multiple files."_nx:"Open a game's folder to link its base, updates and DLC together."_nx);
        else if(page==Page::Files)BoundedLine(vg,{54,602,1172,31},16,muted,"A: open folder or choose file. For several files: Y to select, then + to review and choose where to install.");
        if(page==Page::Homebrew)BoundedLine(vg,{54,602,1172,31},16,muted,!usb_source?"Choose an app to create a timed SD HOME shortcut. Use the same app version and test steps as USB.":envIsNso()?"Choose an app to create a HOME shortcut. Its files stay on USB; keep the drive connected.":"Choose an app to open it or create a HOME shortcut. Keep its data files together on USB.");
    }
}
}

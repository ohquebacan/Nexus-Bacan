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
    if(!game.forwarder_path.empty())return game.usb_forwarder?"Move port to SD":"Move port to USB";
    const auto route=view::PrimaryRoute(game.bytes,game.location_checked);
    return route.available?std::string("Move to ")+nexus::TargetName(route.destination):"Move game";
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
    SetAction(Button::LEFT,Action{[this]{if(page==Page::Installed)selected=selected>=view::PageSize?selected-view::PageSize:0;else if(selected)--selected;}});
    SetAction(Button::RIGHT,Action{[this]{if(Count())selected=std::min(selected+(page==Page::Installed?view::PageSize:1),Count()-1);}});
    SetAction(Button::UP,Action{[this]{if(page==Page::Installed)selected=view::Vertical(selected,Count(),false);else if(page==Page::Home)selected=view::HomeVertical(selected,false);else if(page==Page::More)selected=view::MoreVertical(selected,false);else if(selected)--selected;}});
    SetAction(Button::DOWN,Action{[this]{if(page==Page::Installed)selected=view::Vertical(selected,Count(),true);else if(page==Page::Home)selected=view::HomeVertical(selected,true);else if(page==Page::More)selected=view::MoreVertical(selected,true);else if(selected+1<Count())++selected;}});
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
        if(!g.homebrew_path.empty()||!g.id)return;
        if(std::find(det_ids.begin(),det_ids.end(),g.id)==det_ids.end())det_ids.push_back(g.id);
    };
    const auto inicio=view::PageStart(selected);
    for(size_t i=inicio;i<std::min(vista.size(),inicio+view::PageSize);++i)if(vista[i]!=kVarios)agregar(games[vista[i]]);
    for(const auto& g:games)agregar(g);
    if(det_ids.empty())return;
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
// Un juego de menos de 1 GB casi no libera nada: no se propone (sí se puede marcar).
static constexpr u64 kMinimoSugerido=1024ULL*1024*1024;
// Qué juegos están en la SD, cuánto ocupan y cuándo se abrieron. Se usa en
// segundo plano (Inicio) y con barra de progreso (Tus juegos › Mover varios).
void Menu::RevisarSd(const std::atomic_bool& stop,std::vector<SugJuego>& out,bool& registro_ok,ProgressBox* p){
    out.clear();registro_ok=false;
    std::vector<u64> ids;
    if(R_SUCCEEDED(nsInitialize())){
        std::array<NsApplicationRecord,64> rec{};s32 off=0,n=0;
        do{
            if(R_FAILED(nsListApplicationRecord(rec.data(),rec.size(),off,&n))||n<0)break;
            for(s32 i=0;i<n;++i){const u64 id=rec[i].application_id;
                if((id>>56)!=1||std::find(ids.begin(),ids.end(),id)!=ids.end())continue;
                // Rápido: solo se revisa a fondo lo que tiene algo registrado en la SD
                // (lo del USB también figura así; lo de la consola sola, no).
                std::array<NsApplicationContentMetaStatus,16> st{};s32 k=0;bool sd=true;
                if(R_SUCCEEDED(nsListApplicationContentMetaStatus(id,0,st.data(),st.size(),&k))&&k>0&&k<=s32(st.size())){
                    sd=false;for(s32 j=0;j<k;++j)sd|=st[j].storageID==NcmStorageId_SdCard;
                }
                if(sd)ids.push_back(id);
            }
            off+=n;
        }while(n==s32(rec.size())&&!stop&&off<16384);
        nsExit();
    }
    for(size_t i=0;i<ids.size();++i){
        if(stop||(p&&p->ShouldExit()))break;
        if(p){p->UpdateTransfer(i,ids.size());}
        // Igual que la revisión de Tus juegos: nada mientras la consola duerme o hay un traspaso.
        while(!stop&&!nexus::lifecycle::CanPoll())svcSleepThread(200'000'000ULL);
        if(stop)break;
        nexusapp::Game g;
        if(R_FAILED(nexusapp::InspectGameQuiet(ids[i],g))||g.faltan||!g.forwarder_path.empty()||!g.homebrew_path.empty())continue;
        SugJuego j;j.id=ids[i];j.sd=g.bytes[size_t(Target::Sd)];
        j.fuera=g.bytes[size_t(Target::Internal)]||g.bytes[size_t(Target::Usb)]||g.usb_sin_conectar;
        if(j.sd)out.push_back(j);
    }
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
    std::vector<SugJuego> out;bool registro=false;
    RevisarSd(m->sug_stop,out,registro,nullptr);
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
    }
    sug_intentada=true;sug_stop=false;sug_listo_hilo=false;
    if(R_FAILED(utils::CreateThread(&sug_thread,SugWorker,this)))return;
    if(R_FAILED(threadStart(&sug_thread))){threadClose(&sug_thread);return;}
    sug_running=true;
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
    if(p.usb_state!=1){s.caso=2;return s;}
    if(!sug_listo){s.caso=3;return s;}
    std::vector<const SugJuego*> c;
    for(const auto& j:sug_juegos)
        if(j.sd>=kMinimoSugerido&&!j.fuera&&j.id!=sug_jugando&&!sug_rechazados.contains(j.id)&&(!j.minutos_ok||j.minutos>=14u*24*60))c.push_back(&j);
    std::sort(c.begin(),c.end(),[](const SugJuego* a,const SugJuego* b){return a->sd>b->sd;});
    for(const auto* j:c)s.candidatos.push_back(j->id);
    const double gb=1024.0*1024*1024;
    const double objetivo=0.25*double(p.sd_total)-double(p.sd_free);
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
    sug_iconos[id]=h;return h;
}
void Menu::AbrirLiberar(int orden){
    if(App::IsApplet()){Report(nexus::Unavailable,"Open Nexus Manager in full-memory mode (hold R while starting a game), not through Album.");return;}
    const auto sg=CalcularSugerencia();
    const auto p=GetPolledData();
    if(p.usb_state!=1){App::Push<OptionBox>(TR("Conecta el USB\n\nPara mover juegos hace falta el USB conectado. No se cambió nada."),TR("Entendido"),[](auto){});return;}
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
        filas.push_back(std::move(f));
    }
    nexusapp::DisplayLiberarSd(std::move(filas),p.sd_free,p.usb_free,sug_pdm_ok,orden,[this](std::vector<u64> ids,std::vector<u64> rechazados){
        for(const u64 id:rechazados)sug_rechazados.insert(id);
        for(const u64 id:ids)sug_rechazados.erase(id);
        if(FILE* f=std::fopen(kNoSugerir,"wb")){for(const u64 id:sug_rechazados)std::fprintf(f,"%016lX\n",id);std::fclose(f);}
        MoverVarios(std::move(ids));
    });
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
    if(sug_listo&&!sug_running){AbrirLiberar(0);return;}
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
void Menu::ChooseSource(bool usb){packages.Clear();usb_source=usb;generation=0;path="/";selected=0;page=Page::Files;Refresh();}
void Menu::Back(){
    actions_dirty=true;
    if(page==Page::ModFolders){
        if(path!="/"){auto pos=path.find_last_of('/');path=pos?path.substr(0,pos):"/";Refresh();}
        else {page=Page::Mods;Refresh();}return;
    }
    if(page==Page::Queue || page==Page::Results){page=Page::Files;selected=0;return;}
    if((page==Page::Files || page==Page::Homebrew) && path!="/") {
        const auto end=path.find_last_of('/');path=end?path.substr(0,end):"/";selected=0;Refresh();
    } else if(page==Page::Files && !packages.Empty()){
        App::Push<OptionBox>("Leave this source?\n\nThe selected-package queue will be cleared. No files will be deleted.","Stay","Clear queue + leave",0,[this](auto choice){if(choice && *choice==1){packages.Clear();page=Page::Home;selected=0;actions_dirty=true;}});
    } else if(page==Page::Homebrew || page==Page::Mods){selected=page==Page::Homebrew?2:4;page=Page::More;
    } else {page=Page::Home;selected=0;}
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
            games=std::move(*result);
            uso_cargado=false;uso.clear();
            ArmarVista();
            const auto previous=std::find_if(vista.begin(),vista.end(),[&](size_t i){return i<games.size()&&games[i].CacheKey()==previous_key;});
            selected=previous!=vista.end()?size_t(previous-vista.begin()):vista.empty()?0:std::min(previous_index,vista.size()-1);
            actions_dirty=true;
            for(const auto& [key,image]:icons)nvgDeleteImage(App::GetVg(),image);
            icons.clear();icon_checked.clear();
            // Nexus Bacán: revisa solo dónde está cada juego, sin esperar a que pulses A.
            IniciarDetalles();
            // The visible page queues names/icons in Update. Do not queue the
            // entire library ahead of the game the user is trying to select.
        },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
    } else if(page==Page::Files || page==Page::Homebrew || page==Page::ModFolders){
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
    auto sidebar=std::make_unique<Sidebar>("Where to install?","The original file is kept",Sidebar::Side::RIGHT);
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
    if(!usb){
        sidebar->Add<SidebarEntryCallback>("Create SD timing shortcut",[this,item]{CreateSdTimingForwarder(item);});
        App::Push(std::move(sidebar));return;
    }
    if(!envIsNso())sidebar->Add<SidebarEntryCallback>("Open app",[this,item,gen]{LaunchHomebrew(item,gen);});
    sidebar->Add<SidebarEntryCallback>("Create HOME shortcut",[this,item,gen]{CreateForwarder(item,gen);});
    sidebar->Add<SidebarEntryCallback>("Create USB timing shortcut",[this,item,gen]{CreateForwarder(item,gen,true);});
    App::Push(std::move(sidebar));
}
void Menu::CreateSdTimingForwarder(const nexusapp::Item& item){
    if(R_FAILED(nexusapp::CheckStartupTimingSupport())){
        Report(nexus::Unavailable,"Startup timing needs SD8 firmware. Install SD8 and reboot first.");return;
    }
    App::Push<OptionBox>("Create a separate SD timing shortcut?\n\n"+item.name+"\n"+item.path+"\n\nLaunch it from HOME, follow the same steps as the USB test, and leave it running for at least 60 seconds. Close the game and export startup captures with X in the benchmark app before rebooting.\n\nBoth timing shortcuts use the same memory and CPU settings. The launcher is installed internally; app files stay on SD.","Cancel","Create",0,[this,item](auto choice){
        if(!choice || *choice!=1)return;
        App::Push<ProgressBox>(0,"Create SD timing shortcut",item.name,[item](ProgressBox* p){
            return nexusapp::CreateSdTimingForwarder(p,item);
        },[this](Result rc){Report(rc,R_SUCCEEDED(rc)?"SD timing shortcut installed. Exit Nexus Manager and launch it from HOME.":"Could not create SD timing shortcut. Existing titles and app files were not replaced. If this timing shortcut exists, remove it in System Settings before recreating it.");refresh_pending=true;});
    });
}
void Menu::CreateForwarder(const nexusapp::Item& item,u64 gen,bool timing){
    if(timing && R_FAILED(nexusapp::CheckStartupTimingSupport())){
        Report(nexus::Unavailable,"Startup timing needs SD8 firmware. Install SD8 and reboot first.");return;
    }
    const auto timing_help=timing?std::string("\n\nThis separate timing shortcut captures the first 60 seconds of filesystem activity. Follow the same steps as the SD test, then close the game and export startup captures with X in the benchmark app before rebooting."):std::string{};
    App::Push<OptionBox>("Create a HOME shortcut?\n\n"+item.name+"\n"+item.path+"\n\nA small launcher is installed to Internal Storage. The app, data and saves stay on USB.\n\nOnly use trusted homebrew: it can write to the USB drive. Keep USB connected. After replacing the app's NRO file, remove the shortcut and recreate it. Existing titles are never replaced."+timing_help,"Cancel","Create",0,[this,item,gen,timing](auto choice){
        if(!choice || *choice!=1)return;
        App::Push<ProgressBox>(0,"Create USB forwarder",item.name,[item,gen,timing](ProgressBox* p){
            const auto rc=nexusapp::CreateHomebrewForwarder(p,item,gen,timing);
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
    SetAction(Button::B,page==Page::Home?Action{[this]{Back();}}:Action{"Back",[this]{Back();}});
    if(page==Page::Installed){
        SetAction(Button::A,Action{"Manage",[this]{GameActions();}});
        // El botón ya está dibujado en el panel: no se repite en el pie.
        SetAction(Button::X,Action{[this]{GameActions(true);}});
        SetAction(Button::R2,Action{TR("Ordenar"),[this]{OrdenarYMostrar();}});
        // Nexus Bacán (maqueta 2): L/R cambian el filtro, Y revisa el USB.
        SetAction(Button::L,Action{[this]{filtro=(filtro+4)%5;selected=0;ArmarVista();actions_dirty=true;}});
        SetAction(Button::R,Action{TR("Filtro"),[this]{filtro=(filtro+1)%5;selected=0;ArmarVista();actions_dirty=true;}});
        if(!por_agregar&&RestosUsb())SetAction(Button::Y,Action{TR("Limpiar restos"),[this]{LimpiarRestos();}});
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
    }else if(page==Page::Files){
        SetAction(Button::Y,Action{"Select",[this]{TogglePackage();}});
        SetAction(Button::X,Action{"Select all",[this]{SelectAllPackages();}});
        SetAction(Button::START,Action{"Review",[this]{ReviewBatch();}});
        SetAction(Button::SELECT,Action{"Refresh",[this]{Refresh();}});
    }else if(page==Page::Queue){
        SetAction(Button::Y,Action{"Remove",[this]{if(selected<Count()){const auto path=packages.Entries()[selected].path;packages.Remove(path);selected=Count()?std::min(selected,Count()-1):0;}}});
        SetAction(Button::L,Action{"Earlier",[this]{if(packages.Move(selected,false))--selected;}});
        SetAction(Button::R,Action{"Later",[this]{if(packages.Move(selected,true))++selected;}});
        SetAction(Button::START,Action{"Install",[this]{ChooseBatchDestination();}});
    }else if(page==Page::Results){
        SetAction(Button::START,Action{"Remaining",[this]{ReviewBatch();}});
    }else{
        SetAction(Button::X,page==Page::Home || page==Page::More?Action{[this]{Refresh();}}:Action{"Refresh",[this]{Refresh();}});
        if(page!=Page::More)SetAction(Button::SELECT,Action{"Help & options",[this]{Updates();}});
        SetAction(Button::START,Action{"Exit",App::Exit});
        // Y: refrescar el menú HOME (marcas USB e íconos). El tema está en Ayuda y opciones.
        // Y sigue a la franja de abajo: agregar lo que trae el USB, limpiar restos o, si no hay aviso, actualizar el HOME.
        if(page==Page::Home)SetAction(Button::Y,por_agregar?Action{[this]{por_agregar=0;actions_dirty=true;OpenUsbRepair();}}:
            CierresNuevos()?Action{[this]{VerCierres(true);}}:
            RestosUsb()?Action{[this]{LimpiarRestos();}}:SueltosSd()?Action{[this]{PasarSueltosAlUsb();}}:
            sug_caso==1?Action{[this]{AbrirLiberar(2);}}:Action{TR("Actualizar HOME"),[this]{RefreshBadges();}});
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
    auto sidebar=std::make_unique<Sidebar>("Where to install?",std::to_string(entries.size())+" selected files",Sidebar::Side::RIGHT);
    for(auto target:{Target::Sd,Target::Internal,Target::Usb})
        sidebar->Add<SidebarEntryCallback>(nexus::TargetName(target),[this,target,entries]{StartBatch(target,entries);});
    App::Push(std::move(sidebar));
}
void Menu::StartBatch(Target target,const std::vector<nexus::batch::Entry>& entries){
    if(App::IsApplet()){Report(nexus::Unavailable,"Use full-memory homebrew mode before installing, not Album applet mode.");return;}
    const bool from_usb=usb_source;const u64 source_generation=generation;
    const auto message="Install "+std::to_string(entries.size())+" package(s) to "+nexus::TargetName(target)+"?\n\n"+
        "All selected packages use this destination and the reviewed queue order. Select base, update, then DLC.\n\nThe queue stops on the first error or cancellation. Completed installs stay installed; a stopped package may be incomplete. Source files are kept.\n\nKeep the drive connected and other installers closed.";
    App::Push<OptionBox>(message,"Cancel","Install",0,[this,target,entries,from_usb,source_generation](auto choice){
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
        g->Add<SidebarEntryCallback>(TR("Actualizar los íconos"),[this]{RefreshBadges();});
        App::Push(std::move(g));
    },false,TR("Mostrar, ocultar o actualizar la marca USB"));
    options->Add<SidebarEntryCallback>(TR("Tema y colores"),[]{App::Push<TemasPicker>();},true,TR("Cambia los colores de la app"));
    options->Add<SidebarEntryCallback>(TR("Red (SMB / NFS)"),[]{devoptab::DisplayNetworkLocations();},false,TR("Carpetas de la PC para instalar desde la red"));
    options->Add<SidebarEntryCallback>(TR("Ayuda"),[this]{
        auto g=std::make_unique<Sidebar>(TR("Ayuda"),TR("Cómo se usa y versión"),Sidebar::Side::RIGHT);
        g->Add<SidebarEntryCallback>(TR("Cómo usar Nexus Bacán"),[]{
            App::Push<OptionBox>(TR("Cómo se usa\n\nInicio: la franja de abajo te avisa lo que haga falta y Y lo hace: agregar los juegos que trae el USB, limpiar restos o actualizar los íconos del HOME.\n\nTus juegos: X mueve el juego elegido y A abre más opciones. L y R cambian el filtro: Juegos (con los ports), SD, USB y Apps (herramientas).\n\nAgregar juegos del USB: A marca o desmarca cada juego; solo se agregan los marcados.\n\nInstalar: busca un NSP, NSZ, XCI o XCZ en la SD o el USB y elige dónde instalarlo. El archivo original se queda.\n\nArchivos: copia, corta, pega o borra en la SD y el USB. X abre las acciones.\n\nMás: pasar a la PC, cartuchos, homebrew, respaldos, mods y ayuda.\n\nB vuelve y + sale. No desconectes nada durante un traspaso."),TR("Cerrar"),[](auto){});
        });
        g->Add<SidebarEntryCallback>(TR("Un USB, varias consolas"),[]{App::Push<PantallaVariasConsolas>();});
        g->Add<SidebarEntryCallback>(TR("Cómo mover un juego"),[]{
            App::Push<OptionBox>(TR("Mover un juego al USB\n\n1. Entra a Tus juegos. Con L y R eliges el filtro; «SD» muestra lo que puedes pasar. Los ports se mueven igual.\n2. Elige el juego y pulsa X. Primero se revisa dónde está.\n3. Mira el espacio antes y después y pulsa A para moverlo.\n\nSe copia, se comprueba la copia y recién ahí se borra de la SD. Tus partidas no se mueven. Al terminar, el juego queda listo para usarse también en tus otras consolas.\n\nPara otro destino o para quedarte con las dos copias, pulsa A en el juego.\n\nB detiene el traspaso: espera a que termine lo que se está escribiendo antes de sacar nada."),TR("Cerrar"),[](auto){});
        });
        g->Add<SidebarEntryCallback>(TR("Si algo deja de abrir"),[]{
            App::Push<OptionBox>(TR("Si algo deja de abrir\n\n1. Abre un juego de la memoria de la consola. Si abre y los de la SD no, probablemente es la SD: revísala en la PC y, si puede ser falsa, pruébala con h2testw o F3.\n2. Si solo fallan los del USB, desconéctalo, vuelve a conectarlo y entra a Tu USB → Revisar la conexión. Un disco duro necesita su propia fuente de corriente.\n3. Si se queda en el logo de Nintendo, arranca sin el USB. Si así arranca, probablemente es el disco; si no, la SD o el pack.\n\nLa lista de qué juego está en el USB se guarda en la SD: si la SD falla, los del USB tampoco abren.\n\nPara pedir ayuda: Ayuda y opciones › Ayuda › Enviar un reporte a OQB. Llega directo al equipo de OQB con lo que necesitamos para revisarlo."),TR("Cerrar"),[](auto){});
        });
        g->Add<SidebarEntryCallback>(TR("Enviar un reporte a OQB"),[this]{EnviarReporteOqb();},false,TR("Si algo falla, nos llega directo"));
        g->Add<SidebarEntryCallback>(TR("Acerca de Nexus Bacán"),[]{
            App::Push<OptionBox>(VersionBacan()+TR(", de OH! QUÉ BACÁN\n\nBasado en Nexus Manager ")+nexus::updates::Version+TR(" de TR4UNEXUS y en Sphaira (GPL).\n\nSe actualiza con OQB Updater: la app no busca actualizaciones por su cuenta y no cambia tu firmware ni tus ajustes."),TR("Cerrar"),[](auto){});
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
    if(!result.pending&&R_SUCCEEDED(result.result)&&!result.repairable_games&&!result.missing_ticket_games)return false;
    // Maqueta: si solo hay juegos para agregar, no se abre una ventana: avisa la
    // franja de Inicio (Y Agregar) y la etiqueta de Tus juegos.
    if(!result.pending&&R_SUCCEEDED(result.result)&&result.repairable_games&&!result.missing_ticket_games){
        por_agregar=result.repairable_games;actions_dirty=true;return false;
    }
    std::string text;
    if(result.pending){
        text="A USB game repair needs recovery\n\nAn earlier operation left a saved recovery journal. Review the backup before adding, installing or moving games.\n\nYour USB game files and saves remain in place. No automatic repair has been made.";
    }else if(R_FAILED(result.result)){
        text="The USB check could not finish\n\n"+(result.detail.empty()?std::string("Review a fresh scan to see what needs attention. Keep any existing repair backup folders."):result.detail)+
            "\n\nNo automatic repair has been made.";
        char code[40]{};snprintf(code,sizeof(code),"\n\nDiagnostic code: 0x%08X",result.result);text+=code;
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
    if(!startup_update_started){startup_update_started=true;startup_update_handled=true;}
    if(startup_update_handled)return false;
    // Never interrupt a browser, transfer, repair or another dialog. If the
    // check finishes while navigating, keep its result until Home is visible.
    if(startup_update_handled || page!=Page::Home)return false;
    nexus::updates::Release release;
    if(!nexus::updates::TakeStartupRelease(release))return false;
    startup_update_handled=true;
    ShowUpdatePrompt(release);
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
        sources->Add<SidebarEntryCallback>("SD apps for startup timing",[this]{packages.Clear();usb_source=false;generation=0;path="/";selected=0;page=Page::Homebrew;Refresh();});
        App::Push(std::move(sources));
    }else if(selected==3)App::Push<managertools::Menu>(managertools::Mode::Saves);
    else if(selected==4){selected=0;page=Page::Mods;Refresh();}
    else if(selected==5)Updates();
}
void Menu::Activate(){
    if(App::IsApplet() && page!=Page::Home && page!=Page::More){Report(nexus::Unavailable,"Open Nexus Manager in full-memory mode (hold R while starting a game), not through Album.");return;}
    if(page==Page::Home){
        if(selected==0){page=Page::Installed;Refresh();}
        else if(selected==1){
            App::Push<InstallSourcesSidebar>([this](Sidebar& sources){
                sources.Add<SidebarEntryCallback>("SD card",[this]{ChooseSource(false);});
                sources.Add<SidebarEntryCallback>("USB drive",[this]{ChooseSource(true);});
                sources.Add<SidebarEntryCallback>("SMB",[]{devoptab::DisplayNetworkInstallLocations("SMB");},"Browse SMB and stream NSP, NSZ, XCI or XCZ installs to SD Card or USB Drive.");
                sources.Add<SidebarEntryCallback>("NFS",[]{devoptab::DisplayNetworkInstallLocations("NFS");},"Browse NFS and stream NSP, NSZ, XCI or XCZ installs to SD Card or USB Drive.");
                devoptab::AddNetworkInstallShortcuts(sources);
            });
        }
        else if(selected==2)App::Push<managertools::Menu>(managertools::Mode::Volumes);
        else if(selected==3)MoreOptions();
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
        App::Push<OptionBox>(std::string("Remove this unfinished placeholder from ")+nexus::TargetName(item.target)+"?\n\n"+nexusapp::HexId(&item.id)+"\n"+utils::formatSizeStorage(item.size)+"\n\nOnly proceed if all installers/downloads are stopped and this is a failed install you no longer need. Size alone does not prove it is stale. Registered games, saves and tickets are excluded.","Cancel","Remove this file",0,[this,item](auto choice){if(choice && *choice==1){
            App::Push<ProgressBox>(0,"Remove reviewed placeholder",nexusapp::HexId(&item.id),[item](ProgressBox*){return nexusapp::RemovePlaceholder(item);},[this,item](Result rc){
                Report(rc,R_SUCCEEDED(rc)?"Unfinished file removed (not recoverable); package can be reinstalled":"Cleanup stopped. Candidate changed or storage unavailable.");
                if(R_SUCCEEDED(rc))std::erase_if(placeholders,[&](const auto& v){return !memcmp(&v.id,&item.id,sizeof(item.id));});
                selected=0;
            });
        }});
    }
}
void Menu::Update(Controller* c,TouchInfo* touch){
    if(PollStartupUpdate())return;
    if(PollUsbLibraryStartup())return;
    if(det_running){
        RecogerDetalles();
        if(page!=Page::Installed || det_hechos>=det_ids.size())DetenerDetalles();
    }
    // Sugerencia de Inicio: se revisa en segundo plano mientras se ve Inicio.
    if(sug_running&&sug_listo_hilo){
        threadWaitForExit(&sug_thread);threadClose(&sug_thread);sug_running=false;
        mutexLock(&sug_mutex);sug_juegos=std::move(sug_out);mutexUnlock(&sug_mutex);
        sug_listo=true;
        if(!title_service_ready&&R_SUCCEEDED(title::Init()))title_service_ready=true;
    }
    {   // Al volver a conectar el USB se revisa de nuevo (cambia qué juegos están fuera de la SD).
        const auto usb=GetPolledData().usb_state;
        if(usb==1&&sug_usb_antes==2){DetenerSugerencia();sug_intentada=false;}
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
    if(HasFocus() && touch->is_clicked){
        if(page==Page::Home){
            for(size_t i=0;i<view::HomeCount;++i){const auto r=view::HomeCard(i);if(touch->in_range({r.x,r.y,r.w,r.h})){selected=i;Activate();break;}}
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
            const auto start=view::PageStart(selected);
            const auto action=view::PrimaryAction();
            if(!games.empty() && touch->in_range({action.x,action.y,action.w,action.h}))GameActions(true);
            for(size_t i=start;i<std::min(Count(),start+view::PageSize);++i){
                const auto r=view::Card(i);
                if(touch->in_range({r.x,r.y,r.w,r.h})){if(selected==i)GameActions();else selected=i;break;}
            }
        }
    }
    if(selected!=previous_selection)actions_dirty=true;
    if(refresh_pending && HasFocus()){refresh_pending=false;Refresh();}
    SetSubHeading(page==Page::Home?"Home":page==Page::More?"More":page==Page::Files?std::to_string(packages.Entries().size())+" selected":
        std::to_string(Count()?selected+1:0)+" / "+std::to_string(Count()));
    if(page==Page::More)SetTitleSubHeading("More / Tools, apps and help");
    else if(page==Page::Files)SetTitleSubHeading(std::string(usb_source?"USB: ":"SD: ")+path);
    else if(page==Page::Homebrew)SetTitleSubHeading(std::string(usb_source?"USB Homebrew  /  ":"SD timing apps  /  ")+path);
    else if(page==Page::Mods)SetTitleSubHeading("USB Mods  /  "+mod_folder);
    else if(page==Page::ModFolders)SetTitleSubHeading("Choose USB Atmosphere folder  /  X: Use folder");
    else if(page==Page::Installed)SetTitleSubHeading("Installed games  /  R Repair USB games  /  Left and right change page");
    else if(page==Page::Cleanup)SetTitleSubHeading("Unfinished placeholders only  /  select one to review  /  no automatic deletion");
    else SetTitleSubHeading(VersionBacan());
    PollIcon();
    if(page==Page::Installed && HasFocus()){
        const auto start=view::PageStart(selected),end=std::min(vista.size(),start+view::PageSize);
        for(size_t i=start;i<end;++i){
            if(vista[i]==kVarios)continue;
            auto& game=games[vista[i]];const auto key=game.CacheKey();
            const std::vector<u8>* data=nullptr;
            if(!game.homebrew_path.empty()){
                QueueIcon(game);continue;
            }else{
                if(title_requested.insert(game.id).second)title::PushAsync(game.id);
                const auto* result=title::GetAsync(game.id);
                if(!result || result->status!=title::NacpLoadStatus::Loaded)continue;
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
        // Nexus Bacán: tres caminos y Más, el espacio arriba y un aviso abajo.
        const char* names[]={"Installed games","Install games","File manager","More"};
        const char* desc[]={"See where each game is and move it between the SD and the USB.","Install NSP, NSZ, XCI or XCZ from the SD, the USB or your network.","Copy, move and delete files on the SD and the USB.","Cartridges, save backups, mods, PC transfer and help."};
        const view::MenuIcon symbols[]={view::MenuIcon::HomeLibrary,view::MenuIcon::HomeInstall,view::MenuIcon::FileManager,view::MenuIcon::More};
        static_assert(std::size(names)==view::HomeCount && std::size(desc)==view::HomeCount && std::size(symbols)==view::HomeCount);
        for(size_t i=0;i<view::HomeCount;++i){
            const auto r=view::HomeCard(i);const float x=r.x,y=r.y;
            const bool focus=i==selected;
            violet::Card(vg,{x,y,r.w,r.h},focus);
            violet::Card(vg,{x+24,y+26,76,76},false,true);
            MenuIcon(vg,symbols[i],x+32,y+34,60,focus?violet::Accent():violet::Lilac());
            violet::TitleText(vg,x+24,y+128,26,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,names[i]);
            nvgSave(vg);
            nvgTextLineHeight(vg,1.4f);
            gfx::drawTextBox(vg,x+24,y+172,19,r.w-48,muted,desc[i]);
            nvgRestore(vg);
            size_t solo_juegos=0;
            if(i==0)for(const auto& g:games)solo_juegos+=PasaFiltro(g,1);
            if(i==0 && solo_juegos){
                const auto count=std::to_string(solo_juegos);
                violet::Title(vg,x+24,y+r.h-74,46,violet::Accent(),count.c_str());
                gfx::drawText(vg,x+24+violet::TitleWidth(vg,46,count.c_str())+10,y+r.h-50,17,muted,TR("juegos"));
            }
        }
        // Aviso: dorado si la SD está casi llena; si no, la sugerencia de siempre.
        const auto p=GetPolledData();
        const bool sd_llena=p.sd_valid && p.sd_total>0 && double(p.sd_free)/double(p.sd_total)<0.10;
        const Vec4 aviso{54,540,1172,56};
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
        }else if(const auto sg=CalcularSugerencia();sg.caso>=0){
            // Maqueta «Inicio que te dice qué hacer»: una franja según el caso.
            const double gb=1024.0*1024*1024;
            char libres[32];std::snprintf(libres,sizeof(libres),"%.1f GB",double(p.sd_free)/gb);
            if(sg.caso==1){
                const Vec4 caja{54,532,1172,72};
                const auto col=sg.por_usb?violet::Gold():violet::Accent();
                violet::Shape(vg,caja,8);
                auto f=col;f.a=0.14f;nvgFillColor(vg,f);nvgFill(vg);
                nvgStrokeColor(vg,col);nvgStrokeWidth(vg,2);nvgStroke(vg);
                float x=72;
                for(size_t i=0;i<sg.ids.size();++i){const int img=IconoSug(sg.ids[i]);gfx::drawImage(vg,x+i*30,546,44,44,img>0?img:App::GetDefaultImage(),6);}
                x+=float(sg.ids.size()-1)*30+44+18;
                char cifra[32];std::snprintf(cifra,sizeof(cifra),"%.1f GB",double(sg.bytes)/gb);
                violet::Title(vg,x,551,30,col,cifra);
                x+=violet::TitleWidth(vg,30,cifra)+18;
                const size_t n=sg.ids.size();
                char l1[220];std::snprintf(l1,sizeof(l1),TR("Moviendo %s al USB pasas de %.1f a %.1f GB libres en la SD"),
                    n==1?TR("este juego"):n==2?TR("estos 2 juegos"):TR("estos 3 juegos"),double(p.sd_free)/gb,double(p.sd_free+s64(sg.bytes))/gb);
                std::string l2;
                for(size_t i=0;i<n;++i)l2+=(i?(i+1==n?TR(" y "):", "):"")+NombreSug(sg.ids[i]);
                l2+=sg.por_usb?TR("  ·  es lo que cabe en el USB"):!sug_pdm_ok?TR("  ·  los más pesados de la SD"):n==1?TR("  ·  no lo abriste en las últimas 2 semanas"):TR("  ·  no los abriste en las últimas 2 semanas");
                const float w=1206-x-216;
                BoundedLine(vg,{x,538,w,30},18,fg,l1);
                BoundedLine(vg,{x,566,w,28},15,muted,l2);
                const auto boton=std::string(gfx::getButton(Button::Y))+TR("  Ver y mover");
                nexusdialog::Button(vg,{1006,548,200,40},boton.c_str(),true);
            }else{
                violet::Shape(vg,aviso,8);
                const bool dorado=sg.caso!=0&&sg.caso!=3;
                auto fondo=dorado?violet::Gold():violet::Accent();fondo.a=sg.caso==0?0.06f:0.10f;
                nvgFillColor(vg,fondo);nvgFill(vg);
                nvgStrokeColor(vg,dorado?violet::Gold():violet::Line());nvgStrokeWidth(vg,1);nvgStroke(vg);
                if(sg.caso==0){
                    violet::Title(vg,74,554,26,violet::Accent(),libres);
                    const float nx=74+violet::TitleWidth(vg,26,libres)+16;
                    BoundedLine(vg,{nx,540,700,56},19,fg,TR("libres en la SD  ·  todo en orden"));
                    BoundedLine(vg,{760,540,446,56},16,muted,std::string(gfx::getButton(Button::Y))+TR(" actualiza los íconos del HOME"),true);
                }else{
                    std::string t=TR("Tu SD tiene ")+std::string(libres)+TR(" libres. ");
                    if(sg.caso==2)t+=TR("Conecta el USB y te digo qué juegos mover.");
                    else if(sg.caso==3)t+=TR("Revisando qué juegos conviene mover…");
                    else if(sg.caso==4)t+=TR("No hay juegos para proponer: los de la SD los abriste hace poco. Elige en Tus juegos.");
                    else{char u[32];std::snprintf(u,sizeof(u),"%.1f GB",double(p.usb_free)/gb);t+=TR("El USB tiene ")+std::string(u)+TR(" libres: no cabe ningún juego de la SD. Libera espacio en el USB.");}
                    BoundedLine(vg,{74,540,1132,56},19,dorado?violet::Gold():muted,t);
                }
            }
        }else{
        violet::Shape(vg,aviso,8);
        auto fondo=sd_llena?violet::Gold():violet::Accent();fondo.a=0.10f;
        nvgFillColor(vg,fondo);nvgFill(vg);
        nvgStrokeColor(vg,sd_llena?violet::Gold():violet::Line());nvgStrokeWidth(vg,1);nvgStroke(vg);
        BoundedLine(vg,{74,540,1132,56},19,sd_llena?violet::Gold():violet::Accent(),
            sd_llena?"Your SD is almost full. Move games to the USB to free space: your saves stay on the console.":"Start with Installed games to free space on your SD card.");
        }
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
            violet::Card(vg,{r.x+20,r.y+18,68,68},false,true);
            MenuIcon(vg,symbols[i],r.x+28,r.y+26,52,focus?violet::Accent():violet::Lilac());
            violet::TitleText(vg,r.x+104,r.y+30,22,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,names[i]);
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
        {
            // Filtros como pestañas (L/R), con cuántos hay en cada uno.
            const char* nombres[]={TR("Todos"),TR("Juegos"),"SD","USB","Apps"};
            float tx=54+violet::TitleWidth(vg,30,TR("TUS JUEGOS"))+26;
            gfx::drawText(vg,tx,122,15,muted,gfx::getButton(Button::L));
            tx+=30;
            for(int f=0;f<5;++f){
                size_t n=0;for(const auto& g:games)n+=Visible(g,f);
                char t[48];std::snprintf(t,sizeof(t),"%s %zu",nombres[f],n);
                nvgSave(vg);nvgFontSize(vg,16);float bb[4]{};nvgTextBounds(vg,0,0,t,nullptr,bb);nvgRestore(vg);
                const float w=bb[2]-bb[0]+22;
                const bool on=f==filtro;
                violet::Shape(vg,{tx,114,w,32},16);
                if(on){nvgFillColor(vg,violet::Accent());nvgFill(vg);}
                else{nvgStrokeColor(vg,violet::Line());nvgStrokeWidth(vg,1);nvgStroke(vg);}
                gfx::drawText(vg,tx+w/2,130,16,on?violet::Background():muted,t,NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
                tx+=w+8;
            }
            gfx::drawText(vg,tx+2,122,15,muted,gfx::getButton(Button::R));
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
        const auto start=view::PageStart(selected),end=std::min(vista.size(),start+view::PageSize);
        auto page_label=TR("Página ")+std::to_string(selected/view::PageSize+1)+TR(" de ")+std::to_string((vista.size()+view::PageSize-1)/view::PageSize);
        // Sin pisar los filtros: mientras revisa, «Revisando N de M» y el orden (sin la página).
        {const char* ord[]={"",TR("Más pesados"),TR("Menos usados"),TR("Por nombre")};
         const bool hay_orden=orden_tj>0&&orden_tj<4;
         if(det_running)page_label=TR("Revisando ")+std::to_string(det_hechos.load())+TR(" de ")+std::to_string(det_ids.size())+(hay_orden?std::string("  ·  ")+ord[orden_tj]:std::string());
         else if(hay_orden)page_label=std::string(ord[orden_tj])+"  ·  "+page_label;}
        if(por_agregar){
            const auto t=std::string(TR("El USB trae "))+std::to_string(por_agregar)+(por_agregar==1?TR(" juego para agregar"):TR(" juegos para agregar"));
            violet::Pill(vg,1226,130,t.c_str(),violet::Accent());
        }else if(const auto restos=RestosUsb()){
            char t[80];std::snprintf(t,sizeof(t),TR("%.1f GB de restos en el USB"),double(restos)/(1024.0*1024*1024));
            violet::Pill(vg,1226,130,t,violet::Gold());
        }else Text(vg,1226,121,18,NVG_ALIGN_RIGHT|NVG_ALIGN_TOP,muted,page_label.c_str());
        // Dónde está cada juego, como píldora: SD en dorado, USB en el acento.
        const auto pill_of=[](const nexusapp::Game& g,std::string& text,NVGcolor& colour)->bool{
            colour=violet::Lilac();
            if(!g.homebrew_path.empty()){text="APP";return true;}
            if(g.faltan){text=TR("INCOMPLETO");colour=violet::Red();return true;}
            if(g.usb_sin_conectar && !g.bytes[0] && !g.bytes[1]){text="USB";return true;}
            // Accesos directos a ports: gris, no son juegos instalados.
            if(!g.forwarder_path.empty()){text=g.usb_forwarder?"USB":"SD";return true;}
            if(!g.location_checked){if(g.badge_state==1){text="USB";colour=violet::Accent();return true;}return false;}
            const bool sd=g.bytes[0],in=g.bytes[1],usb=g.bytes[2];
            if(sd+in+usb>1){text=std::string(sd?"SD":"")+(sd&&(in||usb)?" + ":"")+(in?"CONSOLE":"")+(in&&usb?" + ":"")+(usb?"USB":"");colour=violet::Gold();return true;}
            if(usb){text="USB";colour=violet::Accent();return true;}
            if(sd){text="SD";colour=violet::Gold();return true;}
            if(in){text="CONSOLE";return true;}
            return false;
        };
        const auto size_of=[](const nexusapp::Game& g)->std::string{
            const u64 total=g.bytes[0]+g.bytes[1]+g.bytes[2];
            if(!g.homebrew_path.empty())return "Homebrew app on the USB";
            if(!g.forwarder_path.empty())return g.usb_forwarder?"USB port shortcut":"SD port shortcut";
            if(g.faltan){char b[96];std::snprintf(b,sizeof(b),TR("Faltan archivos · %.1f GB no están"),double(g.bytes_faltan)/(1024.0*1024*1024));return b;}
            if(g.usb_sin_conectar && !g.bytes[0] && !g.bytes[1])return TR("En el USB · conéctalo para jugarlo");
            if(!g.location_checked)return TR("Revisando dónde está…");
            if(!total)return TR("Sin archivos instalados");
            char b[32];std::snprintf(b,sizeof(b),"%.1f GB",double(total)/(1024.0*1024*1024));return b;
        };
        for(size_t i=start;i<end;++i){
            if(vista[i]==kVarios){
                // Fila «Mover varios al USB» (maqueta «Elegir qué mover»).
                const auto r=view::Card(i);
                violet::Card(vg,{r.x,r.y,r.w,r.h},i==selected);
                violet::Card(vg,{r.x+8,r.y+7,52,52},false,true);
                MenuIcon(vg,view::MenuIcon::HomeLibrary,r.x+14,r.y+13,40,violet::Accent());
                name_line({r.x+76,r.y+7,r.w-76-150,28},22,TR("Mover varios al USB"),i==selected);
                BoundedLine(vg,{r.x+76,r.y+36,r.w-76-150,24},16,muted,TR("Con casillas, ordenados por peso o por uso"));
                violet::Pill(vg,r.x+r.w-18,r.y+r.h/2,TR("ABRIR"),violet::Accent());
                continue;
            }
            const auto& game=games[vista[i]];const auto r=view::Card(i);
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
        if(EnVarios()){
            const auto detail=view::DetailPanel();
            violet::Card(vg,{detail.x,detail.y,detail.w,detail.h},false,true);
            violet::TitleText(vg,detail.x+22,detail.y+24,24,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,TR("Mover varios"));
            nvgSave(vg);nvgTextLineHeight(vg,1.4f);
            gfx::drawTextBox(vg,detail.x+22,detail.y+70,18,detail.w-44,muted,
                TR("Todos los juegos de la SD con su casilla, cuánto pesan y hace cuánto no los abres.\n\nOrdénalos por peso o por uso, marca uno por uno o en lote, y mira cuánto cabe en el USB antes de moverlos."));
            nvgRestore(vg);
            const auto pa=view::PrimaryAction();
            const auto label=std::string(gfx::getButton(Button::X))+TR("  Elegir juegos");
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
            std::string upper=game.name;
            for(auto& c:upper)if(c>='a'&&c<='z')c-=32;
            while(size>15 && violet::TitleWidth(vg,size,upper.c_str())>nw)size-=1;
            if(violet::TitleWidth(vg,size,upper.c_str())<=nw)violet::TitleText(vg,detail.x+132,detail.y+24,size,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,game.name);
            else nexusdialog::Body(vg,{detail.x+132,detail.y+20,nw,54},game.name.c_str(),19);
            // Qué es, en una palabra (el ID queda en Manage › información).
            const char* tipo=!game.homebrew_path.empty()?TR("app del USB"):!game.forwarder_path.empty()?(Protegido(game)?TR("app o herramienta"):"port"):TR("juego");
            gfx::drawText(vg,detail.x+132,detail.y+60,15,muted,tipo);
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
                else std::snprintf(b,sizeof(b),"—");
                gfx::drawText(vg,x+12,hint_y+38,18,good?violet::Accent():fg,b);
            };
            box(src,detail.x+20,double(game.bytes[src]),true);
            box(dst,detail.x+206,-double(game.bytes[src]),false);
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
            (game.usb_sin_conectar && !game.bytes[0] && !game.bytes[1])?TR("Este juego quedó en el USB la última vez. Conecta el USB para jugarlo o moverlo."):
            Protegido(game)?TR("Es del sistema o una herramienta: se queda en la SD para que el Álbum y la app sigan funcionando."):
            NoVaAlUsb(game)?TR("Es un port o una app empaquetada como juego: se queda en la SD, porque desde el USB el menú HOME no lo puede abrir."):
            !game.forwarder_path.empty()?TR("Es un acceso directo a un port: se mueve el port, no un juego instalado. Tus partidas no se tocan."):
            game.location_checked?"The game, its update and DLC move together. Your saves stay on the console.":"Press A or X to check where this game is. Nothing is moved yet.";
        nexusdialog::Body(vg,{detail.x+20,hint_y,detail.w-40,80},hint,18);
        const auto action=view::PrimaryAction();const auto label=std::string("X  ")+PrimaryLabel(game);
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
    }else{
        const bool browsing=page==Page::Files || page==Page::Homebrew;
        const auto heading=page==Page::Cleanup?std::string("Unfinished installations"):page==Page::Homebrew?std::string(usb_source?"Homebrew apps on USB":"SD apps for startup timing"):std::string(usb_source?"Install from USB":"Install from SD");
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
                if(!ext.empty())violet::Pill(vg,990,y+28,ext.c_str(),ext[0]=='X'?violet::Gold():accent);
            }
            const auto label=folder?std::string("Open folder"):page==Page::Homebrew && files[i].path.empty()?std::string("Built-in"):
                browsing && usb_source && !files[i].directory && nexus_vsd::Nro(files[i].path)?std::string(envIsNso()?"NRO / Shortcut":"NRO / Launch"):utils::formatSizeStorage(size);
            BoundedLine(vg,{1000,y,208,56},18,muted,label,true);
        }
        if(page==Page::Files)BoundedLine(vg,{54,602,1172,31},16,muted,"A: open folder or choose file. For several files: Y to select, then + to review and choose where to install.");
        if(page==Page::Homebrew)BoundedLine(vg,{54,602,1172,31},16,muted,!usb_source?"Choose an app to create a timed SD HOME shortcut. Use the same app version and test steps as USB.":envIsNso()?"Choose an app to create a HOME shortcut. Its files stay on USB; keep the drive connected.":"Choose an app to open it or create a HOME shortcut. Keep its data files together on USB.");
    }
}
}

#include "nexus/localize.hpp"
#include "nexus/library_exchange.hpp"
#include "nexus/direct_upload.hpp"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/menus/extended_tools_menu.hpp"
#include "nexus_traduccion.hpp"
#include "ui/menus/manager_tools_menu.hpp"
#include "ui/nexus_violet.hpp"
#include "ui/nexus_iconos_bacan.hpp"
#include "ui/nexus_dialog.hpp"
#include "ui/nvg_util.hpp"
#include "ui/option_box.hpp"
#include "ui/sidebar.hpp"
#include "ui/paired_activity.hpp"
#include "nexus/cartridge.hpp"
#include "nexus/transfer.hpp"
#include "nexus/transfer_exports.hpp"
#include "app.hpp"
#include <algorithm>
#include <cstdio>
#include "nexus/wifi_link.hpp"
namespace sphaira::ui::menu::extended {
namespace {
const char* const cards[]={"Cartridge information","Export trimmed XCI","Export full XCI","Browse cartridge exports"};
const char* const transfers[]={"USB cable","Wi-Fi / FTP"};
const char* const transferHelp[]={"Connect directly to your PC and open its file browser (MTP).","Connect on the same network. No login details needed."};
// Nexus Bacán: qué hace cada opción, para la fila y el panel de la derecha.
// Funciones y no arreglos: así TR traduce con el idioma ya cargado.
const char* cardHelp(size_t i){const char* const t[]={TR("Mira qué cartucho está puesto y cuánto ocupa."),TR("Guarda una copia sin el espacio vacío del final: ocupa menos."),TR("Guarda una copia del tamaño exacto del cartucho."),TR("Abre la carpeta con las copias que ya guardaste.")};return t[i<4?i:0];}
const char* cardPanel(size_t i){const char* const t[]={TR("Solo se lee el cartucho: no se cambia nada."),TR("Recomendado. Se instala igual que la copia completa y ocupa menos en la SD."),TR("Úsala si necesitas la imagen exacta, por ejemplo para otro programa."),TR("Desde ahí puedes pasarlas a la PC o instalarlas con Instalar > Tarjeta SD.")};return t[i<4?i:0];}
Vec4 Row(Mode mode,size_t i){return mode==Mode::Transfer?Vec4{54,164+i*92.f,748,84}:Vec4{54,164+i*92.f,748,84};}
struct Pintor {
    NVGcontext* vg;NVGcolor color{};
    void Path(std::initializer_list<nexusview::Point> pts,bool close){nvgBeginPath(vg);bool f=true;for(auto p:pts){if(f)nvgMoveTo(vg,p.x,p.y);else nvgLineTo(vg,p.x,p.y);f=false;}if(close)nvgClosePath(vg);nvgStroke(vg);}
    void Rect(float x,float y,float w,float h,float r){nvgBeginPath(vg);nvgRoundedRect(vg,x,y,w,h,r);nvgStroke(vg);}
    void Circle(float x,float y,float r){nvgBeginPath(vg);nvgCircle(vg,x,y,r);nvgStroke(vg);}
    void Dot(float x,float y,float r){nvgBeginPath(vg);nvgCircle(vg,x,y,r);nvgFillColor(vg,color);nvgFill(vg);}
    void Arc(float cx,float cy,float r,float a0,float a1){nvgBeginPath(vg);nvgArc(vg,cx,cy,r,nvgDegToRad(a0),nvgDegToRad(a1),NVG_CW);nvgStroke(vg);}
};
void Icono(NVGcontext* vg,nexusview::MenuIcon icon,float x,float y,float size,NVGcolor c){
    nvgSave(vg);nvgTranslate(vg,x,y);nvgScale(vg,size/96,size/96);
    nvgStrokeColor(vg,c);nvgStrokeWidth(vg,4.6f);nvgLineCap(vg,NVG_ROUND);nvgLineJoin(vg,NVG_ROUND);
    Pintor p{vg,c};nexusview::PaintIconBacan(p,icon);nvgRestore(vg);
}
void Text(NVGcontext* vg,float x,float y,float size,NVGcolor colour,const std::string& text){gfx::drawText(vg,x,y,size,colour,text.c_str(),NVG_ALIGN_LEFT|NVG_ALIGN_TOP);}
void Browse(const char* p){App::Push<managertools::Menu>(managertools::Mode::Files,p);}
}
Menu::Menu(Mode m,bool share,bool auto_connect):MenuBase("Nexus Manager",MenuFlag_None),mode(m),share_library(share),automatic(auto_connect){
    if(share_library)nexus::wifi::PauseReconnect(false);
    SetAction(Button::A,Action{"Open"_nx,[this]{Open();}});SetAction(Button::B,Action{"Back"_nx,[this]{Back();}});
    SetAction(Button::UP,Action{[this]{if(activity_visible)activity_cursor.Scroll(nexus::transfer::activity::Get().Read(),-1);else if(selected)--selected;}});
    SetAction(Button::DOWN,Action{[this]{if(activity_visible)activity_cursor.Scroll(nexus::transfer::activity::Get().Read(),1);else if(selected+1<Count())++selected;}});
    SetAction(Button::Y,Action{[this]{activity_cursor.Follow();}});
    SetAction(Button::START,Action{"Exit"_nx,[this]{nexus::transfer::Stop();App::Exit();}});
}
Menu::~Menu(){if(mode==Mode::Transfer){nexus::wifi::CancelPairing();nexus::transfer::Stop();}}
size_t Menu::Count()const{return mode==Mode::Transfer?std::size(transfers)+(share_library?1:0):std::size(cards);}
void Menu::Back(){if(mode==Mode::Transfer){if(share_library)nexus::wifi::PauseReconnect(true);nexus::transfer::Stop();}SetPop();}
void Menu::Card(bool dump,bool trim){
    auto run=[dump,trim]{auto detail=std::make_shared<std::string>();
        App::Push<ProgressBox>(0,dump?"Cartridge export"_nx:"Cartridge information"_nx,"Keep the cartridge inserted"_nx,[detail,dump,trim](ProgressBox* p){auto rc=nexusmanager::Cartridge(p,dump,trim,*detail);nexus::Log("manager-cartridge",rc);return rc;},[detail](Result rc){if(R_FAILED(rc))App::PushErrorBox(rc,*detail);else App::Push<OptionBox>(*detail,"Close",[](auto){});},ProgressBoxOption::None,dump?nexus::safety::Operation::MayWrite:nexus::safety::Operation::ReadOnly);
    };
    if(!dump){run();return;}
    App::Push<OptionBox>("Export your own cartridge to SD?\n\nClose the game first and leave the cartridge inserted. The original is unchanged. The private card certificate is removed. Copy and full readback verification can take time.\n\nIf HOME no longer shows the cartridge afterwards, remove and reinsert it. Cancellation keeps an unfinished .partial file."_nx,"Cancel"_nx,"Export"_nx,0,[run](auto choice){if(choice && *choice==1)run();});
}
void Menu::Open(){
    if(App::IsApplet()){App::Push<OptionBox>("Use the standalone HOME app or full-memory NRO mode (hold R while starting a game). These tools are disabled in Album mode."_nx,"Close"_nx,[](auto){});return;}
    if(mode==Mode::Transfer&&share_library&&selected==0&&nexus::transfer::Active()==nexus::transfer::Mode::Off){
        if(nexus::wifi::Paired())App::Push<OptionBox>("Forget this PC? It will need a new pairing code to reconnect."_nx,"Cancel"_nx,"Forget PC"_nx,0,[](auto choice){if(choice&&*choice==1&&!nexus::wifi::Forget())App::Notify("The pairing could not be removed."_nx);});
        else nexus::wifi::BeginPairing();return;
    }
    if(mode==Mode::Cartridge){if(selected==3)Browse("/switch/nexusmanager/transfers/exports");else Card(selected!=0,selected!=2);return;}
    if(nexus::transfer::Active()!=nexus::transfer::Mode::Off){App::Push<OptionBox>("Your connection is already running.\n\nFinish transferring on your PC, then press B to disconnect and return. Open PC transfer again to choose a different connection."_nx,"Close"_nx,[](auto){});return;}
    const auto cable=selected==(share_library?1:0);
    std::string help="Install games from your PC\n\nOpen 1 - Install to SD or 2 - Install to USB and drag in your NSP, NSZ, XCI or XCZ files. Each completed upload installs automatically. Wait for the result on the Switch.\n\nSTART HERE inside each install folder explains what to do. Allow space for the package and installed game.\n\nYou can also browse SD files, export installed games or transfer save backups. Restoring a save still needs confirmation on the Switch."_nx;
    help+=cable?"\n\nUse a data cable directly to the PC. For a USB drive connected to the Switch, use Wi-Fi / FTP."_nx:"\n\nUse one simultaneous upload in your FTP app. Connect as Anonymous on a trusted network. Changes in SD Card Files change the real files on your card."_nx;
    if(share_library) help=cable
        ?"Connect a data cable to your PC. In Nexus Manager for PC, open Connected Switch and choose USB cable. Use Wi-Fi if your drive needs the same USB port."_nx
        :"Use a trusted network. In Nexus Manager for PC, open Connected Switch and enter the address shown here. You confirm deletion requests on your Switch."_nx;
    App::Push<OptionBox>(help,"Cancel"_nx,"Connect"_nx,0,[cable,share=share_library](auto answer){
        if(!answer || *answer!=1)return;
        App::Push<ProgressBox>(0,"Preparing PC destinations"_nx,"SD, USB, game exports and save backups"_nx,[share](ProgressBox* p){return nexus::transfer::PrepareSession(p,share?nexus::transfer::SessionView::Library:nexus::transfer::SessionView::Files);},[cable](Result rc){
            if(R_SUCCEEDED(rc))rc=nexus::transfer::Start(cable?nexus::transfer::Mode::Cable:nexus::transfer::Mode::Ftp);
            if(R_FAILED(rc)){nexus::Log("pc-connect-failed",rc);nexus::transfer::Stop();App::PushErrorBox(rc,nexus::transfer::StartupMessage());}
        });
    });
}
void Menu::Update(Controller* c,TouchInfo* touch){
    if(mode==Mode::Transfer&&share_library&&HasFocus()){
        if(nexus::transfer::Active()==nexus::transfer::Mode::Off&&(automatic||nexus::wifi::WantsLibrary())){
            automatic=false;
            App::Push<ProgressBox>(0,"Connecting your PC"_nx,"Reading your library"_nx,[](ProgressBox* p){return nexus::transfer::PrepareSession(p,nexus::transfer::SessionView::Paired);},[](Result rc){
                if(R_SUCCEEDED(rc))rc=nexus::transfer::Start(nexus::transfer::Mode::PairedWifi);
                if(R_FAILED(rc)){nexus::transfer::Stop();App::PushErrorBox(rc,"Could not prepare the library for your PC."_nx);}
            });return;
        }
    }
    if(mode==Mode::Transfer&&HasFocus()&&nexus::transfer::Active()==nexus::transfer::Mode::PairedWifi){
        if(auto job=nexus::directupload::links.Take()){
            auto detail=std::make_shared<std::string>();
            App::Push<ProgressBox>(0,job->save_job?"Game saves"_nx:(job->cleanup_scan||job->cleanup_apply)?"Clean up"_nx:(job->paste||job->remove_file)?"File manager"_nx:(job->mod||job->remove_mod)?"Game mods"_nx:"Direct Play"_nx,job->save_job?(job->save_read?"Finding saves and backups"_nx:"Processing the selected save"_nx):job->cleanup_scan?"Checking unused game files and tickets"_nx:job->cleanup_apply?"Removing selected items"_nx:job->remove_file?"Deleting selected files"_nx:job->paste?"Pasting files"_nx:job->remove_mod?"Deleting selected mod"_nx:job->mod?"Registering game mod"_nx:"Adding game to HOME"_nx,[job=*job,detail](ProgressBox* p)->Result{
                if(job.save_job)return nexus::transfer::PairedSave(p,job.folder,*detail);
                if(job.cleanup_scan||job.cleanup_apply)return nexus::transfer::PairedCleanup(p,job.folder,job.cleanup_scan,*detail);
                if(job.remove_file)return nexus::transfer::RemoveBrowserItem(p,job.folder,*detail);
                if(job.paste)return nexus::transfer::PasteFiles(p,job.folder,*detail);
                if(job.remove_mod)return nexus::transfer::RemoveListedMod(p,job.folder,*detail);
                if(job.mod)return nexus::transfer::RegisterUploadedMod(p,job.folder,job.family,job.generation,*detail);
                return nexus::transfer::LinkUploadedFolder(p,job.folder,job.family,job.generation,*detail);
            },[detail](Result rc){
                char status[32];std::snprintf(status,sizeof(status),"FAILED %08X",unsigned(rc));
                nexus::directupload::links.Finish(R_SUCCEEDED(rc)?"DONE":status);
                if(R_FAILED(rc))App::PushErrorBox(rc,*detail);
            },ProgressBoxOption::None,(job->cleanup_scan||job->save_read)?nexus::safety::Operation::ReadOnly:nexus::safety::Operation::MayWrite);
            return;
        }
        if(auto item=nexusapp::exchange::TakePairedRemoval()){
            auto status=std::make_shared<std::string>("FAILED");
            App::Push<ProgressBox>(0,"Deleting game"_nx,item->name,[item=*item,status](ProgressBox* p)->Result{
                return nexus::transfer::RunPairedGameRemoval(p,item,*status);
            },[status](Result){
                nexusapp::exchange::FinishPairedRemoval(*status);
            });
            return;
        }
    }
    if(mode==Mode::Transfer){
        const bool connected=nexus::transfer::Active()!=nexus::transfer::Mode::Off;
        if(connected)activity_visible=true;
        if(connected!=activity_connected){
            activity_connected=connected;
            if(connected)activity_cursor.Follow();
            SetAction(Button::A,Action{connected?"Connection info"_nx:"Reconnect"_nx,[this]{Open();}});
            SetAction(Button::B,Action{connected?"Disconnect"_nx:"Back"_nx,[this]{Back();}});
        }
    }
    MenuBase::Update(c,touch);
    if(HasFocus()&&touch->is_clicked&&!activity_visible)for(size_t i=0;i<Count();++i)if(touch->in_range(Row(mode,i))){if(selected==i)Open();else selected=i;break;}
    if(mode==Mode::Transfer&&HasFocus()){
        if(nexus::transfer::Active()==nexus::transfer::Mode::PairedWifi&&nexusapp::exchange::WifiReviewPending()){
            SetPop();return;
        }
        nexus::transfer::ShowNextInstall();
    }
}
void Menu::Draw(NVGcontext* vg,Theme* theme){
    MenuBase::Draw(vg,theme);
    const auto fg=violet::Text(),muted=violet::Lilac();
    const bool pc=mode==Mode::Transfer;
    violet::TitleText(vg,54,114,30,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,pc?TR("Pasar a la PC"):TR("Cartuchos"));
    const char* sub=pc?TR("Por cable o por Wi-Fi"):TR("Copias de tu propio cartucho");
    gfx::drawText(vg,54+violet::TitleWidth(vg,30,pc?TR("PASAR A LA PC"):TR("CARTUCHOS"))+18,121,18,muted,sub);
    auto rows=pc?transfers:cards;
    const nexusview::MenuIcon iconos_pc[]={nexusview::MenuIcon::Usb,nexusview::MenuIcon::MorePc};
    const nexusview::MenuIcon iconos_card[]={nexusview::MenuIcon::MoreCartridge,nexusview::MenuIcon::HomeInstall,nexusview::MenuIcon::HomeInstall,nexusview::MenuIcon::Folder};
    for(size_t i=0;i<Count();++i){
        const auto row=Row(mode,i);const bool on=selected==i;
        violet::Card(vg,row,on,true);
        violet::Card(vg,{row.x+14,row.y+12,60,60},false,true);
        Icono(vg,pc?iconos_pc[i]:iconos_card[i],row.x+20,row.y+18,48,on?violet::Accent():muted);
        Text(vg,row.x+92,row.y+14,22,fg,rows[i]);
        Text(vg,row.x+92,row.y+46,16,muted,pc?transferHelp[i]:cardHelp(i));
    }
    // Panel de la derecha: estado de la conexión, o qué hace la opción elegida.
    const Vec4 det{822,164,404,426};
    violet::Card(vg,det,false,true);
    nvgSave(vg);nvgIntersectScissor(vg,det.x+20,det.y+16,det.w-40,det.h-32);
    if(pc){
        violet::TitleText(vg,det.x+22,det.y+22,22,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,"Connection");
        const std::string text=nexus::transfer::Status();
        float y=det.y+62;size_t start=0;
        do{auto end=text.find('\n',start);const auto line=text.substr(start,end==text.npos?text.size()-start:end-start);
            nvgTextLineHeight(vg,1.3f);gfx::drawTextBox(vg,det.x+22,y,start?16:20,det.w-44,start?muted:fg,line.c_str());
            float b[4]{};nvgFontSize(vg,start?16:20);nvgTextBoxBounds(vg,0,0,det.w-44,line.c_str(),nullptr,b);y+=(b[3]-b[1])+10;
            if(end==text.npos)break;start=end+1;}while(y<det.y+det.h-60);
        nvgTextLineHeight(vg,1.3f);
        gfx::drawTextBox(vg,det.x+22,det.y+det.h-62,14,det.w-44,muted,nexus::transfer::Active()==nexus::transfer::Mode::Off?"Sphaira SD and Games browser. Choose install destinations on your PC.":nexus::transfer::SharedFolder().c_str());
    }else{
        violet::TitleText(vg,det.x+22,det.y+22,22,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,cards[selected<Count()?selected:0]);
        nvgTextLineHeight(vg,1.35f);
        gfx::drawTextBox(vg,det.x+22,det.y+66,18,det.w-44,fg,cardPanel(selected<Count()?selected:0));
        gfx::drawTextBox(vg,det.x+22,det.y+200,16,det.w-44,muted,TR("El cartucho solo se lee: nunca se cambia. Antes de terminar, cada copia se comprueba completa. Se quita el certificado privado del cartucho."));
    }
    nvgRestore(vg);
}
}

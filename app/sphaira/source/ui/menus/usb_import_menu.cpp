// SPDX-License-Identifier: GPL-3.0-or-later
#include "nexus/usb_import.hpp"
#include "nexus/usb_library_startup.hpp"
#include "nexus/usb_ticket_prepare.hpp"
#include "nexus/progress_safety.hpp"
#include "app.hpp"
#include "title_info.hpp"
#include "image.hpp"
#include <map>
#include <set>
#include "ui/menus/menu_base.hpp"
#include "ui/nexus_dialog.hpp"
#include "ui/nexus_confirmar.hpp"
#include "ui/option_box.hpp"
#include "ui/progress_box.hpp"
#include "ui/usb_import_view.hpp"
#include "ui/nexus_violet.hpp"
#include <map>
#include <algorithm>
#include <functional>
#include <memory>

namespace sphaira::nexusapp {
std::function<void()> g_ports_usb;
std::function<std::vector<std::string>()> g_ports_en_usb;
// Preparar solos al mover al USB: activado salvo que exista este archivo.
bool PrepararAlMover(){
    FILE* f=std::fopen("sdmc:/config/nexusmanager/no-preparar-al-mover","rb");if(f){std::fclose(f);return false;}return true;
}
void FijarPrepararAlMover(bool si){
    if(si)std::remove("sdmc:/config/nexusmanager/no-preparar-al-mover");
    else if(FILE* f=std::fopen("sdmc:/config/nexusmanager/no-preparar-al-mover","wb"))std::fclose(f);
}
namespace {
using namespace ui;
namespace view=ui::usbimportview;
std::string Diagnostic(Result rc){char text[40]{};snprintf(text,sizeof(text),"Diagnostic code: 0x%08X",rc);return text;}
std::string Failure(const char* heading,const std::string& detail,Result rc,const char* fallback){
    auto text=std::string(heading)+"\n\n"+(detail.empty()?fallback:detail);
    if(R_FAILED(rc))text+="\n\n"+Diagnostic(rc);
    return text;
}
// Nexus Bacán: cada fila puede llevar una etiqueta de estado (LISTO, YA ESTÁ, REVISAR...).
enum class Tono {Ninguno,Acento,Dorado,Gris,Rojo};
struct ReviewRow {std::string title,subtitle,detail;std::string pill{};Tono tono{Tono::Ninguno};std::function<void()> accion{};
    u64 icono{};          // juego cuyo ícono se muestra a la izquierda (0 = sin ícono)
    std::string resumen{}; // texto del panel derecho cuando esta fila está elegida
};
void DrawLine(NVGcontext* vg,float x,float y,float size,const NVGcolor& colour,const std::string& text,float width){
    nvgFontSize(vg,size);
    const auto fitted=view::FitLineText(text,width,[&](std::string_view value){return nvgTextBounds(vg,0,0,value.data(),value.data()+value.size(),nullptr);});
    gfx::drawText(vg,x,y,size,colour,fitted.c_str());
}

// One browse surface: each row opens one existing, scrollable detail panel.
class ReviewMenu final:public ui::menu::MenuBase {
    static constexpr size_t PageRows=6;
    std::string heading,summary,note,panel;
    std::vector<ReviewRow> rows;
    size_t selected{};
    std::string primary_label;
    std::function<void()> primary;
    std::string etiqueta;Tono etiqueta_tono{Tono::Acento};
    // Íconos de los juegos (como en Tus juegos): se piden al sistema y se crea uno por cuadro.
    std::map<u64,int> imagenes;std::set<u64> pedidos;
    static Vec4 Row(size_t index){return {54,164+float(index%PageRows)*72,748,64};}
    bool Active() const{return HasFocus()&&!ShouldPop();}
    void Open(){if(!Active()||selected>=rows.size())return;if(rows[selected].accion){rows[selected].accion();return;}App::Push<OptionBox>(rows[selected].detail,"Back",[](auto){});}
public:
    ReviewMenu(std::string title,std::string counts,std::string guidance,std::vector<ReviewRow> items)
        :MenuBase("USB games",ui::menu::MenuFlag_None),heading(std::move(title)),summary(std::move(counts)),note(std::move(guidance)),rows(std::move(items)){
        SetAction(Button::A,Action{"Details",[this]{Open();}});
        SetAction(Button::B,Action{"Back",[this]{if(Active())SetPop();}});
        SetAction(Button::UP,Action{[this]{if(Active()&&selected)--selected;}});
        SetAction(Button::DOWN,Action{[this]{if(Active()&&selected+1<rows.size())++selected;}});
        SetAction(Button::LEFT,Action{[this]{if(Active())selected=selected>=PageRows?selected-PageRows:0;}});
        SetAction(Button::RIGHT,Action{[this]{if(Active()&&!rows.empty())selected=std::min(selected+PageRows,rows.size()-1);}});
    }
    ~ReviewMenu() override{for(auto& [id,img]:imagenes)if(img>0)nvgDeleteImage(App::GetVg(),img);}
    const char* GetShortTitle() const override{return "USB games";}
    // Etiqueta arriba a la derecha («3 se pueden agregar», «Listo para viajar»).
    void SetEtiqueta(std::string texto,Tono tono){etiqueta=std::move(texto);etiqueta_tono=tono;}
    void SetRowAction(size_t i,std::function<void()> accion){if(i<rows.size())rows[i].accion=std::move(accion);}
    void SetRowPill(size_t i,std::string pill,Tono tono,std::string resumen){if(i<rows.size()){rows[i].pill=std::move(pill);rows[i].tono=tono;rows[i].resumen=std::move(resumen);}}
    // Texto grande del panel de la derecha (por defecto, el resumen).
    void SetPanel(std::string text){panel=std::move(text);}
    void SetPrimary(std::string label,std::function<void()> callback){
        primary_label=std::move(label);primary=std::move(callback);
        SetAction(Button::X,Action{primary_label,[this]{if(Active()&&primary)primary();}});
    }
    void SetSecondary(const std::string& label,std::function<void()> callback){SetAction(Button::Y,Action{label,[this,callback=std::move(callback)]{if(Active())callback();}});}
    void Update(Controller* controller,TouchInfo* touch) override{
        if(!Active())return;
        MenuBase::Update(controller,touch);
        if(!Active())return;
        if(touch->is_clicked){
            if(primary&&touch->in_range({842,518,364,52})){primary();return;}
            const auto first=selected/PageRows*PageRows;
            for(size_t i=first;i<std::min(rows.size(),first+PageRows);++i){
                if(touch->in_range(Row(i))){if(selected==i)Open();else selected=i;break;}
            }
        }
        SetSubHeading(std::to_string(rows.empty()?0:selected+1)+" / "+std::to_string(rows.size()));
    }
    void Draw(NVGcontext* vg,Theme* theme) override{
        MenuBase::Draw(vg,theme);
        const auto fg=violet::Text(),muted=violet::Lilac();
        // Título en Upheaval y, al lado, el resumen corto.
        violet::TitleText(vg,54,114,30,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,heading);
        const float tw=violet::TitleWidth(vg,30,heading.c_str());
        nvgSave(vg);nvgIntersectScissor(vg,54+tw+18,110,1226-(54+tw+18),40);
        const float etiqueta_w=etiqueta.empty()?0.f:[&]{float bb[4]{};nvgFontSize(vg,15);nvgTextBounds(vg,0,0,etiqueta.c_str(),nullptr,bb);return bb[2]-bb[0]+60.f;}();
        DrawLine(vg,54+tw+18,121,18,muted,summary,1226-(54+tw+18)-etiqueta_w);nvgRestore(vg);
        if(!etiqueta.empty())violet::Pill(vg,1226,130,etiqueta.c_str(),etiqueta_tono==Tono::Dorado?violet::Gold():etiqueta_tono==Tono::Gris?muted:violet::Green());
        // Lista a la izquierda.
        const auto first=selected/PageRows*PageRows;
        for(size_t i=first;i<std::min(rows.size(),first+PageRows);++i){
            const auto box=Row(i);violet::Card(vg,box,i==selected,true);
            // Espacio para la etiqueta de la derecha según su largo («NECESITA SU ARCHIVO»).
            const float derecha=rows[i].pill.empty()?22:std::max(170.f,[&]{float bb[4]{};nvgFontSize(vg,15);nvgTextBounds(vg,0,0,rows[i].pill.c_str(),nullptr,bb);return bb[2]-bb[0]+70.f;}());
            float tx=box.x+18;
            if(rows[i].icono){
                if(pedidos.insert(rows[i].icono).second)title::PushAsync(rows[i].icono);
                auto it=imagenes.find(rows[i].icono);
                if(it==imagenes.end()){
                    const auto* r=title::GetAsync(rows[i].icono);
                    if(r&&r->status==title::NacpLoadStatus::Loaded&&!r->icon.empty()){
                        auto img=ImageLoadIcon(r->icon);
                        imagenes[rows[i].icono]=img.data.empty()?0:nvgCreateImageRGBA(vg,img.w,img.h,0,img.data.data());
                    }
                }
                it=imagenes.find(rows[i].icono);
                gfx::drawImage(vg,box.x+8,box.y+6,52,52,it==imagenes.end()||it->second<=0?App::GetDefaultImage():it->second,8);
                tx=box.x+72;
            }
            nvgSave(vg);nvgIntersectScissor(vg,tx,box.y+4,box.x+box.w-derecha-tx,box.h-8);
            DrawLine(vg,tx,box.y+8,22,fg,rows[i].title,box.x+box.w-derecha-tx);
            DrawLine(vg,tx,box.y+37,16,muted,rows[i].subtitle,box.x+box.w-derecha-tx);nvgRestore(vg);
            if(!rows[i].pill.empty()){
                const auto c=rows[i].tono==Tono::Acento?violet::Accent():rows[i].tono==Tono::Dorado?violet::Gold():rows[i].tono==Tono::Rojo?violet::Red():muted;
                violet::Pill(vg,box.x+box.w-18,box.y+box.h/2,rows[i].pill.c_str(),c);
            }
        }
        // Panel a la derecha: el estado en grande, qué pasa y el botón principal.
        const Vec4 det{822,164,404,426};
        violet::Card(vg,det,false,true);
        if(selected<rows.size()&&!rows[selected].resumen.empty()){
            // Maqueta: el panel habla del juego elegido.
            nvgSave(vg);nvgTextLineHeight(vg,1.25f);
            gfx::drawTextBox(vg,det.x+22,det.y+22,24,det.w-44,fg,rows[selected].title.c_str());
            float bb[4]{};nvgFontSize(vg,24);nvgTextBoxBounds(vg,det.x+22,det.y+22,det.w-44,rows[selected].title.c_str(),nullptr,bb);
            nvgTextLineHeight(vg,1.4f);
            nvgIntersectScissor(vg,det.x+22,bb[3]+14,det.w-44,(primary?500.f:det.y+det.h-16)-(bb[3]+14));
            gfx::drawTextBox(vg,det.x+22,bb[3]+16,18,det.w-44,muted,rows[selected].resumen.c_str());
            nvgRestore(vg);
            if(primary){const auto label=std::string(gfx::getButton(Button::X))+"  "+primary_label;nexusdialog::Button(vg,{842,518,364,52},label.c_str(),true);}
            return;
        }
        // Se traduce entero antes de partirlo: los pedazos sueltos ya no
        // coincidirían con la tabla y quedarían en inglés.
        std::string grande=panel.empty()?summary:panel;
        if(nvgTranslateHook){const char* fin=nullptr;if(const char* tr=nvgTranslateHook(grande.c_str(),nullptr,&fin))grande.assign(tr,fin);}
        nvgSave(vg);nvgTextLineHeight(vg,1.15f);
        size_t ini=0;float y=det.y+22;
        // Cada línea se parte por palabras para que no se salga del panel.
        const float ancho=det.w-44;
        while(ini<=grande.size()){
            auto fin=grande.find('\n',ini);if(fin==std::string::npos)fin=grande.size();
            const std::string linea=grande.substr(ini,fin-ini);
            std::string actual;size_t a=0;
            while(a<=linea.size()){
                auto b=linea.find(' ',a);if(b==std::string::npos)b=linea.size();
                const std::string palabra=linea.substr(a,b-a);
                const std::string prueba=actual.empty()?palabra:actual+" "+palabra;
                if(!actual.empty()&&violet::TitleWidth(vg,24,prueba.c_str())>ancho){
                    violet::TitleText(vg,det.x+22,y,24,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,actual);y+=32;actual=palabra;
                } else actual=prueba;
                if(b==linea.size())break;a=b+1;
            }
            violet::TitleText(vg,det.x+22,y,24,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,actual);
            y+=32;if(fin==grande.size())break;ini=fin+1;
        }
        nvgRestore(vg);
        nvgSave(vg);nvgTextLineHeight(vg,1.35f);nvgIntersectScissor(vg,det.x+22,y+10,det.w-44,(primary?500.f:det.y+det.h-16)-(y+10));
        gfx::drawTextBox(vg,det.x+22,y+12,18,det.w-44,muted,note.c_str());nvgRestore(vg);
        if(primary){
            const auto label=std::string(gfx::getButton(Button::X))+"  "+primary_label;
            nexusdialog::Button(vg,{842,518,364,52},label.c_str(),true);
        }
    }
};

view::Kind Kind(unsigned type){
    if(type==NcmContentMetaType_Application)return view::Kind::Game;
    if(type==NcmContentMetaType_Patch)return view::Kind::Update;
    if(type==NcmContentMetaType_AddOnContent)return view::Kind::AddOn;
    if(type==NcmContentMetaType_DataPatch)return view::Kind::AddOnUpdate;
    return view::Kind::Unknown;
}
view::Preview CountPreview(const UsbImportScan& scan,const UsbLibraryPlan& plan){
    std::vector<view::Item> items;
    for(size_t i=0;i<scan.titles.size();++i){
        const auto& row=scan.titles[i];
        view::State state=view::State::Incomplete;
        switch(row.status){case UsbImportStatus::Ready:state=view::State::Ready;break;
            case UsbImportStatus::AlreadyRegistered:state=view::State::AlreadyHere;break;
            case UsbImportStatus::TicketMissing:state=view::State::MissingPermission;break;
            case UsbImportStatus::Incomplete:break;}
        if(i<plan.family_reason.size()&&!plan.family_reason[i].empty()&&state!=view::State::MissingPermission)state=view::State::Incomplete;
        items.push_back({row.record.key.id,row.record.application_id,row.record.key.version,unsigned(row.record.key.type),state,Kind(row.record.key.type),row.name});
    }
    // Selection belongs to the backend's complete-family plan. In particular,
    // already-healthy USB siblings can be included with the member needing repair.
    return view::Build(items,&plan.selected);
}
const char* FriendlyStatus(UsbImportStatus status,bool selected){
    switch(status){case UsbImportStatus::Ready:return selected?"Ready to repair":"Not selected";
        case UsbImportStatus::AlreadyRegistered:return selected?"Included in family repair":"Already on this system";
        case UsbImportStatus::Incomplete:return "Needs checking";
        case UsbImportStatus::TicketMissing:return "Needs game permissions";}
    return "Needs checking";
}
std::string ItemDetails(const UsbImportTitle& item,bool selected,const std::string& family_reason){
    char id[32]{};snprintf(id,sizeof(id),"%016llX",static_cast<unsigned long long>(item.record.key.id));
    std::string text=item.name+"\n"+view::KindName(Kind(item.record.key.type))+" / "+FriendlyStatus(item.status,selected)+"\n\n";
    switch(item.status){
        case UsbImportStatus::Ready:text+=selected?"Ready to verify and repair with this game's USB updates and DLC. The existing USB files will be reused.":family_reason.empty()?"This item is not part of the current repair plan. A newer version or a native registration can take priority.":"This item is ready individually, but its whole game family must pass the checks before any member is repaired.";break;
        case UsbImportStatus::AlreadyRegistered:text+=selected?"This USB item is already healthy. It is included so the base game, updates and DLC stay together while this family is repaired.":"This item is already registered on this system. Its current registration will be kept.";break;
        case UsbImportStatus::Incomplete:text+="This item cannot be added safely yet. Read the check below before retrying.";break;
        case UsbImportStatus::TicketMissing:text+="The files are present, but this system needs their game permissions. On the original SD card/system where the game works, use Prepare USB. If that system is unavailable or preparation cannot provide the permission, reinstall from your original backup.";break;
    }
    if(!family_reason.empty())text+="\n\nGame family not selected: "+family_reason;
    if(!item.reason.empty())text+="\n\nCheck: "+item.reason;
    text+="\n\nTitle ID: "+std::string(id)+"\nVersion: "+std::to_string(item.record.key.version);
    if(!item.meta_path.empty())text+="\nMetadata file: "+item.meta_path;
    return text;
}
void ResultPage(std::shared_ptr<UsbImportResult> result,Result rc);
void RestoreBackup(ReviewMenu* owner){
    auto consumed=std::make_shared<bool>();
    App::Push<OptionBox>("Restore the saved USB import backup?\n\nThis restores the interrupted game's registration and routing. USB game files and saves stay in place. Any game permissions already added remain installed.\n\nKeep the SD and USB connected. Fully restart the Switch after restoration.","Cancel","Restore backup",0,[owner,consumed](auto choice){
        if(*consumed)return;*consumed=true;
        if(!choice||*choice!=1||owner->ShouldPop())return;
        owner->SetPop();auto result=std::make_shared<UsbImportResult>();
        App::Push<ProgressBox>(0,"Restore import backup","Restoring previous game registration",[result](ProgressBox* p){return RestoreUsbImport(p,*result);},[result](Result rc){
            if(R_FAILED(rc)&&result->detail.empty())result->detail="Restoration could not finish. Keep the backup folders and avoid further installs until recovery completes.";
            ResultPage(result,rc);
        },ProgressBoxOption::None,nexus::safety::Operation::MayWrite);
    });
}
void ResultDetails(std::shared_ptr<UsbImportResult> result,Result rc);
// Maqueta «Un USB, varias consolas»: si salió bien, una pantalla de listo con
// reiniciar ahora; el detalle técnico queda a un botón.
void ResultPage(std::shared_ptr<UsbImportResult> result,Result rc){
    if(R_SUCCEEDED(rc)&&!result->pending&&!result->rolled_back&&result->imported){
        // Maqueta: LISTO, qué se agregó, y Reiniciar ahora / Después.
        std::string frase=std::to_string(result->imported)+(result->imported==1?" elemento agregado":" elementos agregados")+" a esta consola";
        std::string detalle="Ya están en el menú HOME con la marca USB. Reinicia una vez para que se puedan abrir.";
        if(result->skipped)detalle+="\n"+std::to_string(result->skipped)+(result->skipped==1?" no se agregó: está en Detalles.":" no se agregaron: están en Detalles.");
        App::Push<ui::PantallaListo>(true,frase,detalle,"No se copió ni se borró ningún juego ni partida.","Reiniciar ahora",[]{if(R_SUCCEEDED(spsmInitialize()))spsmShutdown(true);},
            result->skipped?"Ver detalles":"Después",result->skipped?std::function<void()>([result,rc]{ResultDetails(result,rc);}):nullptr);
        return;
    }
    ResultDetails(result,rc);
}
void ResultDetails(std::shared_ptr<UsbImportResult> result,Result rc){
    const auto heading=result->pending?"Recovery needed":result->rolled_back?"Previous registration restored":R_FAILED(rc)?"Adding games stopped":"USB import complete";
    const auto summary="Added: "+std::to_string(result->imported)+" items  /  Not added: "+std::to_string(result->skipped)+" items";
    const auto note=result->pending?"Keep the backups. Restore them before installing or moving anything.":result->restart?"Fully restart the Switch before playing or making more changes.":"Choose a result below to see exactly what happened.";
    std::string detail=result->detail;
    if(R_FAILED(rc))detail+="\n\n"+Diagnostic(rc);
    detail+="\n\n"+summary;
    if(result->rolled_back&&result->imported)detail+="\nThe interrupted game's changes were restored. Earlier completed imports are kept.";
    detail+="\n\nGame files and saves were not copied or deleted. Game permissions already added remain installed after a rollback.";
    if(!result->report_path.empty())detail+="\n\nSaved report:\n"+result->report_path;
    std::vector<ReviewRow> rows{{"Summary and saved report",note,detail}};
    for(size_t i=0;i<result->entries.size();++i)rows.push_back({view::OutcomeTitle(result->entries[i]),"Outcome "+std::to_string(i+1)+" / "+std::to_string(result->entries.size()),result->entries[i]});
    auto menu=std::make_unique<ReviewMenu>(heading,summary,note,std::move(rows));
    menu->SetAction(Button::B,Action{"Done",[ptr=menu.get()]{if(ptr->HasFocus()&&!ptr->ShouldPop())ptr->SetPop();}});
    if(result->pending)menu->SetPrimary("Restore backup",[ptr=menu.get()]{RestoreBackup(ptr);});
    else if(result->restart)menu->SetPrimary("Exit Manager",[]{App::Exit();});
    App::Push(std::move(menu));
}
void PreparationReport(std::shared_ptr<UsbTicketPrepareResult> result,Result rc){
    const auto heading=R_FAILED(rc)?"Preparation stopped":"USB preparation complete";
    const auto summary="Prepared: "+std::to_string(result->prepared)+"  /  Already prepared: "+std::to_string(result->already_prepared)+"  /  Need backup: "+std::to_string(result->needs_backup);
    const auto note=R_FAILED(rc)?"Open the summary and outcomes before retrying.":"Next: boot the new SD card/system and scan this USB again.";
    std::string detail=result->detail+"\n\n"+summary+"\nSkipped: "+std::to_string(result->skipped)+"\n\nGame files, saves and the current game list were not changed.";
    if(R_FAILED(rc))detail+="\n\n"+Diagnostic(rc);
    if(result->needs_backup)detail+="\n\nItems without usable permissions must be reinstalled from your original backup.";
    if(!result->report_path.empty())detail+="\n\nSaved report:\n"+result->report_path;
    std::vector<ReviewRow> rows{{"Summary and saved report",note,detail}};
    for(size_t i=0;i<result->entries.size();++i)rows.push_back({view::OutcomeTitle(result->entries[i]),"Preparation outcome "+std::to_string(i+1),result->entries[i]});
    App::Push<ReviewMenu>(heading,summary,note,std::move(rows));
}
void PrepareForAnotherCard(std::shared_ptr<UsbImportScan> scan){
    auto plan=std::make_shared<UsbTicketPreparePlan>();
    App::Push<ProgressBox>(0,"Check USB preparation","Reading permissions from this system; no changes",[scan,plan](ProgressBox* p){return PlanUsbTicketPreparation(p,*scan,*plan);},[plan](Result rc){
        if(R_FAILED(rc)||!plan->complete){App::Push<OptionBox>(Failure("Preparation check could not finish.",plan->detail,rc,"No setup files were saved. Keep the original game backup and review the diagnostic before retrying."),"Back",[](auto){});return;}
        std::vector<ReviewRow> rows{{"What preparation does","Use the original SD card/system where these games work",UsbTicketPreparePreview(*plan)+"\n\nPreparation copies only supported game-permission files. It does not copy games or saves. Games that cannot be prepared need your original backup."}};
        // Arriba, el interruptor de la maqueta: preparar solos al mover.
        {ReviewRow t{"Preparar solos los juegos que muevo al USB","Al mover un juego al USB, su permiso se guarda ahí mismo. Recomendado.","",PrepararAlMover()?"SÍ":"NO",PrepararAlMover()?Tono::Acento:Tono::Gris};
         t.resumen="Con esto encendido, cada juego que mueves al USB queda listo para llevarlo a otra consola, sin pasar por aquí.\n\nA lo enciende o lo apaga.";rows.push_back(std::move(t));}
        size_t viajan=0,total=0;
        for(const auto& item:plan->titles){
            const char* pill="INCOMPLETO";Tono tono=Tono::Gris;std::string resumen;
            switch(item.status){
                case UsbTicketPrepareStatus::Ready:pill="SE PUEDE PREPARAR";tono=Tono::Acento;resumen="Su permiso está en esta consola y se puede guardar en el USB. X «Preparar los que faltan» lo guarda.";++viajan;break;
                case UsbTicketPrepareStatus::AlreadyPrepared:pill="LISTO PARA VIAJAR";tono=Tono::Acento;resumen="Ya está listo: en la otra consola aparece para agregar.";++viajan;break;
                case UsbTicketPrepareStatus::NeedsBackup:pill="SOLO AQUÍ";tono=Tono::Dorado;resumen="Probablemente comprado en la eShop de esta consola: su permiso solo sirve aquí. En la otra consola hará falta su archivo original.";break;
                case UsbTicketPrepareStatus::Incomplete:resumen="En el USB solo hay restos de un movimiento cancelado. Se quitan en Tu USB › Limpiar restos.";break;
            }
            ++total;
            ReviewRow fila{view::OutcomeTitle(item.name),UsbTicketPrepareStatusText(item.status),item.name+"\n"+UsbTicketPrepareStatusText(item.status)+"\n\n"+item.reason+"\n\n"+item.identity,pill,tono};
            fila.resumen=resumen;rows.push_back(std::move(fila));
        }
        // Ports: su carpeta ya está en el USB; en la otra consola se les crea el acceso.
        if(g_ports_en_usb)for(const auto& nombre:g_ports_en_usb()){++viajan;++total;rows.push_back({nombre+" - Port","Listo para viajar",nombre+"\nPort en el USB\n\nNo hace falta preparar nada: su carpeta ya está en el USB. En la otra consola, abre Juegos del USB › Ports del USB y se crea su acceso en el HOME. Sus partidas y ajustes viajan dentro de la carpeta.","LISTO PARA VIAJAR",Tono::Acento,{},0,"Su carpeta ya está en el USB con sus partidas y ajustes. En la otra consola: Juegos del USB › Ports del USB le crea el acceso."});}
        auto menu=std::make_unique<ReviewMenu>("Llevar el USB a otra consola",std::to_string(plan->tickets_to_save)+(plan->tickets_to_save==1?" permiso por guardar":" permisos por guardar"),"Se guarda en el USB el permiso de cada juego. Los juegos y las partidas no se mueven. «Solo en esta consola»: en la otra hará falta su archivo original.",std::move(rows));
        menu->SetPanel(std::to_string(viajan)+" DE "+std::to_string(total)+"\nPUEDEN VIAJAR");
        if(!plan->tickets_to_save)menu->SetEtiqueta("Listo para viajar",Tono::Acento);
        menu->SetRowAction(0,[ptr=menu.get()]{
            FijarPrepararAlMover(!PrepararAlMover());
            ptr->SetRowPill(0,PrepararAlMover()?"SÍ":"NO",PrepararAlMover()?Tono::Acento:Tono::Gris,
                "Con esto encendido, cada juego que mueves al USB queda listo para llevarlo a otra consola, sin pasar por aquí.\n\nA lo enciende o lo apaga.");
        });
        if(plan->tickets_to_save)menu->SetPrimary("Preparar los que faltan",[plan,ptr=menu.get()]{
            auto consumed=std::make_shared<bool>();
            App::Push<OptionBox>("Save "+std::to_string(plan->tickets_to_save)+" supported permission files on USB?\n\nUse the original SD card/system where the games work. Existing copies are kept. Game files, saves and current registrations are unchanged.\n\nKeep the USB connected until it finishes.","Cancel","Save on USB",0,[plan,ptr,consumed](auto choice){
                if(*consumed)return;*consumed=true;
                if(!choice||*choice!=1||ptr->ShouldPop())return;ptr->SetPop();auto result=std::make_shared<UsbTicketPrepareResult>();
                App::Push<ProgressBox>(0,"Prepare USB","Saving supported game permissions",[plan,result](ProgressBox* p){return PrepareUsbTickets(p,*plan,*result);},[result](Result rc){
                    if(R_FAILED(rc)&&result->detail.empty())result->detail="Preparation could not finish. Review the outcomes before retrying; some permission files may already have been saved.";
                    PreparationReport(result,rc);
                },ProgressBoxOption::None,nexus::safety::Operation::MayWrite);
            });
        });
        App::Push(std::move(menu));
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
void PreparationHelp(std::shared_ptr<UsbImportScan> scan){
    // Maqueta «Un USB, varias consolas»: primero el dibujo de cómo funciona; X sigue.
    App::Push<ui::PantallaVariasConsolas>("Revisar la preparación",[scan]{PrepareForAnotherCard(scan);});
}
void Preview(std::shared_ptr<UsbImportScan> scan){
    const auto plan=PlanUsbLibrary(*scan);
    const auto counts=CountPreview(*scan,plan);
    std::vector<ReviewRow> rows;
    std::string details="Games ready: "+std::to_string(plan.summary.repairable_games)+"  /  "+std::to_string(counts.ready)+" items to verify\n\nNeed checking: "+std::to_string(plan.summary.blocked_games)+"  /  "+view::ReadyBreakdown(counts)+"\n\nOther items: "+view::OtherBreakdown(counts)+"\n\nBase games, updates and DLC are checked and repaired together as game families. Healthy USB members are included when another member needs repair. A missing or unsafe member blocks that family's changes. Native registrations are kept and newer installed versions are not downgraded. DLC items include DLC updates.\n\nYour USB game files and saves stay in place.";
    if(!scan->detail.empty())details+="\n\nScan details:\n"+scan->detail;
    // Nexus Bacán (maqueta 6): una fila por juego, con su estado en una etiqueta.
    struct Familia{std::string nombre;int estado=4;bool juego{},act{},dlc{};std::string detalle;};
    // estado: 0 listo, 1 falta permiso, 2 revisar, 3 ya está, 4 sin definir
    std::map<u64,Familia> familias;std::vector<u64> orden;
    for(const auto index:counts.order){
        const auto& item=scan->titles[index];
        const auto app=item.record.application_id?item.record.application_id:item.record.key.id;
        const bool known=item.record.key.id&&Kind(item.record.key.type)!=view::Kind::Unknown;
        const auto reason=index<plan.family_reason.size()?plan.family_reason[index]:std::string{};
        auto [it,nuevo]=familias.try_emplace(app);
        auto& f=it->second;if(nuevo)orden.push_back(app);
        if(f.nombre.empty())f.nombre=known?(counts.family[index].empty()?item.name:counts.family[index]):"Contenido que no se reconoce";
        const auto k=Kind(item.record.key.type);
        if(k==view::Kind::Game)f.juego=true;else if(k==view::Kind::Update)f.act=true;else if(k==view::Kind::AddOn||k==view::Kind::AddOnUpdate)f.dlc=true;
        int e=3;
        if(!known||!reason.empty()||item.status==UsbImportStatus::Incomplete)e=2;
        else if(item.status==UsbImportStatus::TicketMissing)e=1;
        else if(item.status==UsbImportStatus::Ready&&counts.selected[index])e=0;
        else if(item.status==UsbImportStatus::Ready)e=2;
        f.estado=std::min(f.estado,e);
        if(!f.detalle.empty())f.detalle+="\n\n";
        f.detalle+=ItemDetails(item,counts.selected[index],reason);
    }
    size_t n[4]{};
    for(const auto app:orden)++n[std::min(familias[app].estado,3)];
    std::stable_sort(orden.begin(),orden.end(),[&](u64 a,u64 b){return familias[a].estado<familias[b].estado;});
    for(const auto app:orden){
        const auto& f=familias[app];
        std::string partes=f.juego?"juego":"";
        if(f.act)partes+=partes.empty()?"actualización":" + actualización";
        if(f.dlc)partes+=partes.empty()?"DLC":" + DLC";
        // Maqueta «Un USB, varias consolas»: tres palabras claras; lo técnico, en Detalles.
        static const char* pill[]={"SE PUEDE AGREGAR","NECESITA SU ARCHIVO","INCOMPLETO","YA ESTÁ"};
        static const char* sub[]={"se agrega sin copiar nada y se juega desde el USB","probablemente comprado en la eShop de otra consola: A para ver qué hacer","falta algo en el USB: A para ver qué","ya aparece en esta consola"};
        static const Tono tono[]={Tono::Acento,Tono::Dorado,Tono::Dorado,Tono::Gris};
        static const char* resumen[]={
            "Se registra en esta consola con su permiso, que viene en el USB. No se copia nada: el juego sigue en el USB.\n\nTus partidas de esta consola no cambian.",
            "Probablemente se compró en la eShop de otra consola: su permiso está atado a esa consola. Instálalo aquí desde su archivo original.\n\nA muestra el detalle.",
            "Falta algo de este juego en el USB, muchas veces restos de un movimiento cancelado. Si el juego está completo en la SD, no pasa nada: Ayuda y opciones › Tu USB › Limpiar restos.\n\nA muestra qué falta.",
            "Ya está en esta consola. No hace falta hacer nada."};
        const int e=std::min(f.estado,3);
        ReviewRow fila{f.nombre,(partes.empty()?std::string():partes+"  ·  ")+sub[e],f.detalle,pill[e],tono[e]};
        if(f.nombre!="Contenido que no se reconoce")fila.icono=app;
        fila.resumen=resumen[e];
        rows.push_back(std::move(fila));
    }
    // Ports con forwarder (carpeta .nro en el USB): no se registran como juego;
    // en otra consola se les crea el acceso del HOME. Lo resuelve el menú principal.
    if(g_ports_usb){ReviewRow fila{"Ports del USB","Crea en esta consola el acceso de los ports que están en el USB","","ABRIR",Tono::Acento,g_ports_usb};
        fila.resumen="Los ports con acceso directo (FIFA Street, Sheep Raider…) viajan dentro del USB con sus partidas y ajustes.\n\nA busca los que esta consola todavía no tiene y les crea el acceso en el HOME.";rows.push_back(std::move(fila));}
    rows.push_back({"Detalles técnicos de la revisión","Para soporte: lo que encontró la revisión, tal cual",details});
    std::string summary,note,panel;
    if(scan->titles.empty()){
        summary=(scan->nca_files||scan->unreadable_ncas)?"hay archivos, pero ningún juego que se pueda leer":"no hay juegos instalados en el USB";
        panel="NADA QUE\nAGREGAR";
        note="Esto sirve para juegos que ya están instalados en el USB, por ejemplo desde otra SD o consola. Para archivos NSP, NSZ, XCI o XCZ usa Instalar.";
    }else{
        char t[160];std::snprintf(t,sizeof(t),"%zu se pueden agregar  ·  %zu no  ·  %zu ya están",n[0],n[1]+n[2],n[3]);summary=t;
        if(n[0]){panel=std::to_string(n[0])+(n[0]==1?" SE PUEDE\nAGREGAR":" SE PUEDEN\nAGREGAR");
            note="Se registran en esta consola con el permiso que viene en el USB. No se copia nada: siguen en el USB. Al terminar se reinicia una vez. Tus partidas de esta consola no cambian.";}
        else if(n[1]+n[2]){panel=std::to_string(n[1]+n[2])+" POR REVISAR";
            note="Tienen algo incompleto en el USB, muchas veces restos de un movimiento cancelado. Si el juego está completo en la SD, no pasa nada: puedes borrar esos restos en Ayuda y opciones > Limpiar restos.";
            if(n[1])note+=" Los que dicen NECESITA SU ARCHIVO: en la consola donde funcionan, usa Y Llevar a otra consola; si no se puede, instálalos desde su archivo original.";}
        else{panel="TODO\nEN ORDEN";note="Todo lo que hay en el USB ya aparece en esta consola. No hace falta hacer nada.";}
    }
    auto menu=std::make_unique<ReviewMenu>("Juegos del USB",summary,note,std::move(rows));
    menu->SetPanel(panel);
    if(n[0])menu->SetEtiqueta(std::to_string(n[0])+(n[0]==1?" se puede agregar":" se pueden agregar"),Tono::Acento);
    else if(!scan->titles.empty()&&!(n[1]+n[2]))menu->SetEtiqueta("Todo en orden",Tono::Acento);
    menu->SetSecondary("Llevar a otra consola",[scan]{PreparationHelp(scan);});
    if(counts.ready&&plan.summary.repairable_games)menu->SetPrimary(plan.summary.repairable_games==1?std::string("Agregar 1 juego"):"Agregar "+std::to_string(plan.summary.repairable_games)+" juegos",[scan,counts,families=plan.summary.repairable_games,ptr=menu.get()]{
        auto consumed=std::make_shared<bool>();
        App::Push<OptionBox>("¿Agregar "+std::to_string(families)+(families==1?" juego al HOME?\n\n":" juegos al HOME?\n\n")+"Primero se comprueban los archivos del USB y se respaldan los registros de esta consola. No se copia ni se borra ningún juego ni partida. Lo que no esté completo se salta y aparece en el reporte.\n\nNo saques la SD ni el USB. Al terminar, reinicia la consola una vez.","Cancelar","Agregar",0,[scan,ptr,consumed](auto choice){
            if(*consumed)return;*consumed=true;
            if(!choice||*choice!=1||ptr->ShouldPop())return;ptr->SetPop();auto result=std::make_shared<UsbImportResult>();
            App::Push<ProgressBox>(0,"Add games to HOME","Verifying and registering existing files",[scan,result](ProgressBox* p){return ImportUsbLibrary(p,*scan,*result);},[result](Result rc){
                if(R_FAILED(rc)&&result->detail.empty())result->detail="The import could not finish. Review the diagnostic and per-item outcomes before trying again.";
                ResultPage(result,rc);
            },ProgressBoxOption::None,nexus::safety::Operation::MayWrite);
        });
    });
    App::Push(std::move(menu));
}
void ScanAndPreview(bool preparar=false){
    auto scan=std::make_shared<UsbImportScan>();auto pending=std::make_shared<bool>();
    App::Push<ProgressBox>(0,"Scan USB games","Checking previous setup, then reading installed games",[scan,pending](ProgressBox* p)->Result{
        R_TRY(p->ShouldExitResult());
        const auto checked=UsbImportPending(*pending);
        if(R_FAILED(checked)){scan->detail="Could not check for an interrupted import on this SD card. No library changes were made. Keep any existing import backup folders.";return checked;}
        if(*pending)return 0;
        return ScanUsbImports(p,*scan);
    },[scan,pending,preparar](Result rc){
        if(*pending){
            auto menu=std::make_unique<ReviewMenu>("Finish recovery first","An earlier USB import was interrupted","Restore its backup before adding, installing or moving games.",std::vector<ReviewRow>{{"Why recovery is needed","Your USB game files and saves remain in place","An earlier import has a saved recovery journal. Restore the previous registration and routing before making more changes. Keep all import backup folders.\n\nFully restart the Switch after restoration. Game permissions already installed remain installed."}});
            menu->SetPrimary("Restore backup",[ptr=menu.get()]{RestoreBackup(ptr);});App::Push(std::move(menu));return;
        }
        if(R_FAILED(rc)||!scan->complete){App::Push<OptionBox>(Failure("The USB scan could not finish.",scan->detail,rc,"No library changes were made. Review the diagnostic before retrying."),"Back",[](auto){});return;}
        if(preparar)PrepareForAnotherCard(scan);else Preview(scan);
    },ProgressBoxOption::None,nexus::safety::Operation::ReadOnly);
}
}
void DisplayUsbImport(){
    StopUsbLibraryStartupCheck();
    if(App::IsApplet()){App::Push<ui::OptionBox>("Open the Nexus Manager HOME app, or hold R while starting a game for full-memory mode, then scan USB again.","Back",[](auto){});return;}
    ScanAndPreview();
}
// Nexus Bacán: «Llevar el USB a otra consola», directo desde Ayuda y opciones.
void DisplayUsbPrepare(){
    StopUsbLibraryStartupCheck();
    if(App::IsApplet()){App::Push<ui::OptionBox>("Open the Nexus Manager HOME app, or hold R while starting a game for full-memory mode, then scan USB again.","Back",[](auto){});return;}
    ScanAndPreview(true);
}
}

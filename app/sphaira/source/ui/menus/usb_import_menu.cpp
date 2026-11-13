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
bool PrepararAlMover(){return true;}  // siempre: es lo que hace que un juego pueda viajar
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
    int check{-1};         // casilla a la izquierda (maqueta): -1 sin casilla, 0 sin marcar, 1 marcada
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
    void SetPrimaryLabel(std::string label){primary_label=std::move(label);}
    // Y abre el detalle de la fila aunque A haga otra cosa (marcar/desmarcar).
    void SetDetallesEnY(){SetAction(Button::Y,Action{"Detalles",[this]{if(Active()&&selected<rows.size()&&!rows[selected].detail.empty())App::Push<OptionBox>(rows[selected].detail,"Volver",[](auto){});}});}
    void SetBoton(Button b,const std::string& label,std::function<void()> fn){SetAction(b,Action{label,[this,fn=std::move(fn)]{if(Active())fn();}});}
    void SetRowCheck(size_t i,bool si){if(i<rows.size())rows[i].check=si?1:0;}
    void SetRowPill(size_t i,std::string pill,Tono tono,std::string resumen){if(i<rows.size()){rows[i].pill=std::move(pill);rows[i].tono=tono;rows[i].resumen=std::move(resumen);}}
    // Texto grande del panel de la derecha (por defecto, el resumen).
    void SetPanel(std::string text){panel=std::move(text);}
    void SetNota(std::string text){note=std::move(text);}
    // Cuando A marca o desmarca, el pie lo dice (no «Detalles»).
    void SetEtiquetaA(const std::string& label){SetAction(Button::A,Action{label,[this]{Open();}});}
    void SetPrimary(std::string label,std::function<void()> callback){
        primary_label=std::move(label);primary=std::move(callback);
        // El botón ya está dibujado en el panel: no se repite en la barra de abajo.
        SetAction(Button::X,Action{[this]{if(Active()&&primary)primary();}});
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
            float tx=box.x+18,ix=box.x+8;
            if(rows[i].check>=0){
                // Casilla como en la maqueta: llena con ✓ si se marca, solo el borde si no.
                const float cx=box.x+16,cy=box.y+box.h/2-13;
                nvgBeginPath(vg);nvgRoundedRect(vg,cx,cy,26,26,6);
                if(rows[i].check){
                    nvgFillColor(vg,violet::Accent());nvgFill(vg);
                    nvgBeginPath(vg);nvgMoveTo(vg,cx+6,cy+13.5f);nvgLineTo(vg,cx+11,cy+18.5f);nvgLineTo(vg,cx+20,cy+8);
                    nvgStrokeColor(vg,nvgRGB(20,15,31));nvgStrokeWidth(vg,3);nvgLineCap(vg,NVG_ROUND);nvgLineJoin(vg,NVG_ROUND);nvgStroke(vg);
                }else{nvgStrokeColor(vg,muted);nvgStrokeWidth(vg,2);nvgStroke(vg);}
                ix+=42;tx+=42;
            }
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
                gfx::drawImage(vg,ix,box.y+6,52,52,it==imagenes.end()||it->second<=0?App::GetDefaultImage():it->second,8);
                tx=ix+64;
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
// «Llevar el USB a otra consola»: sin pasos. Se revisa qué tiene el USB, se
// copian solos los permisos que falten (lo que antes era «Preparar») y se
// muestra un juego por fila con lo que puede viajar.
void PrepareForAnotherCard(std::shared_ptr<UsbImportScan> scan){
    auto plan=std::make_shared<UsbTicketPreparePlan>();auto result=std::make_shared<UsbTicketPrepareResult>();
    auto guardo=std::make_shared<Result>(0);
    App::Push<ProgressBox>(0,"Llevar el USB a otra consola","Revisando qué puede viajar",[scan,plan,result,guardo](ProgressBox* p)->Result{
        R_TRY(PlanUsbTicketPreparation(p,*scan,*plan));
        // Los permisos que faltan se guardan ya: es lo único que hace falta para que viajen.
        if(plan->complete&&plan->tickets_to_save)*guardo=PrepareUsbTickets(p,*plan,*result);
        return 0;
    },[plan,result,guardo](Result rc){
        if(R_FAILED(rc)||!plan->complete){App::Push<OptionBox>(Failure("No se pudo revisar el USB.",plan->detail,rc,"No se cambió nada. Probablemente el USB se desconectó: conéctalo y vuelve a intentarlo."),"Volver",[](auto){});return;}
        const bool guardado=R_SUCCEEDED(*guardo);
        // Un juego por fila (juego, actualización y DLC juntos), con el peor estado.
        struct Juego{std::string nombre;u64 id{};int estado=0;bool base{},act{},dlc{};};
        // estado: 0 listo para viajar, 1 solo aquí, 2 incompleto
        std::map<u64,Juego> juegos;std::vector<u64> orden;
        for(const auto& item:plan->titles){
            const u64 id=std::strtoull(item.identity.substr(0,16).c_str(),nullptr,16);
            const u64 base=id&~0x1FFFULL;
            auto [it,nuevo]=juegos.try_emplace(base);auto& g=it->second;if(nuevo){orden.push_back(base);g.id=base;}
            const auto corte=item.name.rfind(" - ");
            if(g.nombre.empty())g.nombre=corte==std::string::npos?item.name:item.name.substr(0,corte);
            const std::string tipo=corte==std::string::npos?"":item.name.substr(corte+3);
            if(tipo=="Base game")g.base=true;else if(tipo=="Update")g.act=true;else g.dlc=true;
            int e=0;
            switch(item.status){
                case UsbTicketPrepareStatus::Ready:e=guardado?0:1;break;
                case UsbTicketPrepareStatus::AlreadyPrepared:e=0;break;
                case UsbTicketPrepareStatus::NeedsBackup:e=1;break;
                case UsbTicketPrepareStatus::Incomplete:e=2;break;
            }
            g.estado=std::max(g.estado,e);
        }
        std::vector<ReviewRow> rows;size_t viajan=0;
        static const char* pill[]={"LISTO PARA VIAJAR","SOLO AQUÍ","INCOMPLETO"};
        static const Tono tono[]={Tono::Acento,Tono::Dorado,Tono::Gris};
        static const char* resumen[]={
            "Listo: en la otra consola aparece para agregar. Conecta el USB ahí y elige Agregar.\n\nViajan el juego, su actualización y su DLC. Las partidas se quedan en cada consola.",
            "Probablemente comprado en la eShop de esta consola: su permiso solo sirve aquí. En la otra consola hay que instalarlo desde su archivo original.",
            "En el USB solo hay restos de un movimiento cancelado. Si el juego está completo en la SD, muévelo otra vez al USB. Los restos se quitan en Tu USB › Limpiar restos."};
        for(const auto base:orden){
            const auto& g=juegos[base];
            std::string partes=g.base?"juego":"";
            if(g.act)partes+=partes.empty()?"actualización":" + actualización";
            if(g.dlc)partes+=partes.empty()?"DLC":" + DLC";
            viajan+=g.estado==0;
            ReviewRow fila{g.nombre,partes,"",pill[g.estado],tono[g.estado]};
            fila.icono=base;fila.resumen=resumen[g.estado];rows.push_back(std::move(fila));
        }
        // Ports: su carpeta ya está en el USB; en la otra consola se les crea el acceso.
        size_t total=orden.size();
        if(g_ports_en_usb)for(const auto& nombre:g_ports_en_usb()){
            ++viajan;++total;
            ReviewRow fila{nombre,"port con su carpeta en el USB","","LISTO PARA VIAJAR",Tono::Acento};
            fila.resumen="Su carpeta, sus partidas y ajustes ya están en el USB. En la otra consola: Juegos del USB › Ports del USB le crea el acceso en el HOME.";
            rows.push_back(std::move(fila));
        }
        std::stable_sort(rows.begin(),rows.end(),[](const ReviewRow& a,const ReviewRow& b){return a.tono==Tono::Acento&&b.tono!=Tono::Acento;});
        const std::string resumen_total=std::to_string(viajan)+" de "+std::to_string(total)+(viajan==1?" puede viajar":" pueden viajar");
        auto menu=std::make_unique<ReviewMenu>("Llevar el USB a otra consola",resumen_total,
            guardado?"Todo lo que dice LISTO PARA VIAJAR aparece en la otra consola para agregar: conecta el USB ahí, abre Nexus Bacán y elige Agregar.":
            "No se pudieron guardar algunos permisos. Probablemente el USB se desconectó: vuelve a abrir esta pantalla para reintentar.",std::move(rows));
        menu->SetPanel(std::to_string(viajan)+" DE "+std::to_string(total)+"\nPUEDEN VIAJAR");
        if(viajan==total&&total)menu->SetEtiqueta("Todo listo para viajar",Tono::Acento);
        else if(viajan)menu->SetEtiqueta(std::to_string(viajan)+" listos para viajar",Tono::Acento);
        App::Push(std::move(menu));
    },ProgressBoxOption::None,nexus::safety::Operation::MayWrite);
}
void PreparationHelp(std::shared_ptr<UsbImportScan> scan){
    // Maqueta «Un USB, varias consolas»: primero el dibujo de cómo funciona; X sigue.
    App::Push<ui::PantallaVariasConsolas>("Ver qué puede viajar",[scan]{PrepareForAnotherCard(scan);});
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
    size_t ocultos=0;std::vector<std::pair<size_t,u64>> agregables;  // fila y juego de lo que se puede agregar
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
            "Se registra en esta consola con su permiso, que viene en el USB. No se copia nada: el juego sigue en el USB.\n\nA lo marca o desmarca. Tus partidas de esta consola no cambian.",
            "Probablemente se compró en la eShop de otra consola: su permiso está atado a esa consola. Instálalo aquí desde su archivo original.\n\nY muestra el detalle.",
            "Falta algo de este juego en el USB, muchas veces restos de un movimiento cancelado. Si el juego está completo en la SD, no pasa nada: Ayuda y opciones › Tu USB › Limpiar restos.\n\nY muestra qué falta.",
            "Ya está en esta consola. No hace falta hacer nada."};
        const int e=std::min(f.estado,3);
        // Lo que no se reconoce no es un juego que se pueda agregar: va solo al informe técnico (R).
        if(f.nombre=="Contenido que no se reconoce"){++ocultos;continue;}
        ReviewRow fila{f.nombre,(partes.empty()?std::string():partes+"  ·  ")+sub[e],f.detalle,pill[e],tono[e]};
        fila.icono=app;
        fila.resumen=resumen[e];
        if(e==0)agregables.push_back({rows.size(),app});
        rows.push_back(std::move(fila));
    }
    // Ports con forwarder (carpeta .nro en el USB): no se registran como juego;
    // en otra consola se les crea el acceso del HOME. Lo resuelve el menú principal.
    if(g_ports_usb){ReviewRow fila{"Ports del USB","Crea en esta consola el acceso de los ports que están en el USB","","ABRIR",Tono::Acento,g_ports_usb};
        fila.resumen="Los ports con acceso directo (FIFA Street, Sheep Raider…) viajan dentro del USB con sus partidas y ajustes.\n\nA busca los que esta consola todavía no tiene y les crea el acceso en el HOME.";rows.push_back(std::move(fila));}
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
    // Maqueta: A marca o desmarca, Y detalles, X agrega (botón del panel), L lleva a otra consola, R el informe técnico.
    menu->SetDetallesEnY();
    if(!agregables.empty())menu->SetEtiquetaA("Marcar");
    menu->SetBoton(Button::L,"Llevar a otra consola",[scan]{PreparationHelp(scan);});
    if(ocultos)details+="\n\nContenido que no se reconoce: "+std::to_string(ocultos)+" (no se muestra en la lista).";
    menu->SetBoton(Button::R,"Informe técnico",[details]{App::Push<OptionBox>(details,"Volver",[](auto){});});
    auto elegidos=std::make_shared<std::set<u64>>();
    for(const auto& [fila,app]:agregables){elegidos->insert(app);menu->SetRowCheck(fila,true);}
    const auto etiqueta=[](size_t n){return n==1?std::string("Agregar 1 juego"):"Agregar "+std::to_string(n)+" juegos";};
    for(const auto& [fila,app]:agregables){
        menu->SetRowAction(fila,[ptr=menu.get(),elegidos,fila=fila,app=app,etiqueta]{
            const bool si=!elegidos->contains(app);
            if(si)elegidos->insert(app);else elegidos->erase(app);
            ptr->SetRowCheck(fila,si);
            ptr->SetRowPill(fila,si?"SE PUEDE AGREGAR":"SIN MARCAR",si?Tono::Acento:Tono::Gris,si?
                "Se registra en esta consola con su permiso, que viene en el USB. No se copia nada: el juego sigue en el USB.\n\nA lo marca o desmarca. Tus partidas de esta consola no cambian.":
                "No se va a agregar. A lo vuelve a marcar.");
            ptr->SetPrimaryLabel(etiqueta(elegidos->size()));
        });
    }
    auto todos=std::make_shared<std::vector<u64>>();for(const auto& [fila,app]:agregables)todos->push_back(app);
    if(counts.ready&&plan.summary.repairable_games)menu->SetPrimary(etiqueta(elegidos->size()),[scan,counts,elegidos,todos,ptr=menu.get()]{
        if(elegidos->empty()){App::Push<OptionBox>("No hay ningún juego marcado. Marca con A los que quieras agregar.","Entendido",[](auto){});return;}
        auto excluir=std::make_shared<std::set<u64>>();for(const auto app:*todos)if(!elegidos->contains(app))excluir->insert(app);
        const size_t families=elegidos->size();
        auto consumed=std::make_shared<bool>();
        App::Push<OptionBox>("¿Agregar "+std::to_string(families)+(families==1?" juego al HOME?\n\n":" juegos al HOME?\n\n")+"Primero se comprueban los archivos del USB y se respaldan los registros de esta consola. No se copia ni se borra ningún juego ni partida. Lo que no esté completo se salta y aparece en el reporte.\n\nNo saques la SD ni el USB. Al terminar, reinicia la consola una vez.","Cancelar","Agregar",0,[scan,ptr,consumed,excluir](auto choice){
            if(*consumed)return;*consumed=true;
            if(!choice||*choice!=1||ptr->ShouldPop())return;ptr->SetPop();auto result=std::make_shared<UsbImportResult>();
            App::Push<ProgressBox>(0,"Add games to HOME","Verifying and registering existing files",[scan,result,excluir](ProgressBox* p){return ImportUsbLibrary(p,*scan,*result,excluir.get());},[result](Result rc){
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
// Nexus Bacán, maqueta «Inicio que te dice qué hacer»: la revisión antes de mover
// varios juegos de la SD al USB. A marca o desmarca, X mueve los marcados.
void DisplayLiberarSd(std::vector<FilaLiberar> filas,s64 sd_libre,u64 usb_libre,
    std::function<void(std::vector<u64>,std::vector<u64>)> mover){
    const double gb=1024.0*1024*1024;
    auto datos=std::make_shared<std::vector<FilaLiberar>>(std::move(filas));
    auto elegidos=std::make_shared<std::set<u64>>();
    std::vector<ReviewRow> rows;
    for(const auto& f:*datos){
        if(f.propuesto)elegidos->insert(f.id);
        char sz[32];std::snprintf(sz,sizeof(sz),"%.1f GB",double(f.bytes)/gb);
        ReviewRow r{f.nombre,f.motivo.empty()?std::string("En la SD"):f.motivo,"",!f.movible?"ABIERTO":sz,f.propuesto?Tono::Acento:Tono::Gris};
        r.icono=f.id;r.check=f.movible?(f.propuesto?1:0):-1;rows.push_back(std::move(r));
    }
    auto menu=std::make_unique<ReviewMenu>("Liberar espacio en la SD","Te proponemos estos  ·  A marca o desmarca","",std::move(rows));
    menu->SetEtiquetaA("Marcar");
    const auto textos=[datos,elegidos,sd_libre,usb_libre,gb](ReviewMenu* m){
        u64 b=0;size_t n=0;for(const auto& f:*datos)if(elegidos->contains(f.id)){b+=f.bytes;++n;}
        char p[64];std::snprintf(p,sizeof(p),"%.1f GB\nSE LIBERAN",double(b)/gb);m->SetPanel(p);
        char t[520];std::snprintf(t,sizeof(t),"La SD pasa de %.1f a %.1f GB libres y el USB de %.1f a %.1f GB. Puedes marcar hasta %.1f GB más.\n\nSe copia cada juego, se comprueba la copia y recién ahí se borra de la SD. Tus partidas no se mueven. Quedan listos para usarse también en tus otras consolas.",
            double(sd_libre)/gb,double(sd_libre+s64(b))/gb,double(usb_libre)/gb,(double(usb_libre)-double(b))/gb,std::max(0.0,double(usb_libre)-gb-double(b))/gb);
        m->SetNota(t);
        m->SetPrimaryLabel(n==1?std::string("Mover 1 juego"):"Mover "+std::to_string(n)+" juegos");
    };
    for(size_t i=0;i<datos->size();++i){
        const auto f=(*datos)[i];
        if(!f.movible){menu->SetRowAction(i,[nombre=f.nombre]{App::Push<OptionBox>(nombre+" está abierto ahora\n\nCiérralo desde el menú HOME y vuelve a abrir Nexus Bacán para moverlo.","Entendido",[](auto){});});continue;}
        menu->SetRowAction(i,[ptr=menu.get(),elegidos,datos,i,id=f.id,bytes=f.bytes,nombre=f.nombre,usb_libre,gb,textos]{
            const bool si=!elegidos->contains(id);
            // Al marcar, primero se mira si cabe junto con lo ya marcado (1 GB de margen en el USB).
            if(si){
                u64 marcado=0;for(const auto& d:*datos)if(elegidos->contains(d.id))marcado+=d.bytes;
                const double cabe=std::max(0.0,double(usb_libre)-gb-double(marcado));
                if(double(bytes)>cabe){
                    char t[600];
                    std::snprintf(t,sizeof(t),"No cabe en el USB\n\n%s ocupa %.1f GB y en el USB solo quedan %.1f GB para lo que marques (ya marcaste %.1f GB y se deja 1 GB libre).\n\nPara moverlo, desmarca otro juego hasta hacerle lugar, o libera espacio en el USB. No se marcó.",
                        nombre.c_str(),double(bytes)/gb,cabe/gb,double(marcado)/gb);
                    App::Push<OptionBox>(t,"Entendido",[](auto){});return;
                }
            }
            if(si)elegidos->insert(id);else elegidos->erase(id);
            char sz[32];std::snprintf(sz,sizeof(sz),"%.1f GB",double(bytes)/(1024.0*1024*1024));
            ptr->SetRowCheck(i,si);
            ptr->SetRowPill(i,sz,si?Tono::Acento:Tono::Gris,"");
            textos(ptr);
        });
    }
    menu->SetPrimary("",[ptr=menu.get(),datos,elegidos,usb_libre,gb,mover]{
        std::vector<u64> ids,rechazados;u64 b=0;
        for(const auto& f:*datos){
            if(elegidos->contains(f.id)){ids.push_back(f.id);b+=f.bytes;}
            else if(f.propuesto)rechazados.push_back(f.id);
        }
        if(ids.empty()){App::Push<OptionBox>("No hay ningún juego marcado. Marca con A los que quieras mover.","Entendido",[](auto){});return;}
        // Se deja 1 GB de margen en el USB.
        if(double(b)>double(usb_libre)-gb){
            char t[200];std::snprintf(t,sizeof(t),"No cabe en el USB\n\nFaltan %.1f GB. Desmarca alguno y vuelve a intentar. No se cambió nada.",(double(b)-double(usb_libre)+gb)/gb);
            App::Push<OptionBox>(t,"Entendido",[](auto){});return;
        }
        ptr->SetPop();
        mover(std::move(ids),std::move(rechazados));
    });
    textos(menu.get());
    App::Push(std::move(menu));
}
// Nexus Bacán: «Llevar el USB a otra consola», directo desde Ayuda y opciones.
void DisplayUsbPrepare(){
    StopUsbLibraryStartupCheck();
    if(App::IsApplet()){App::Push<ui::OptionBox>("Open the Nexus Manager HOME app, or hold R while starting a game for full-memory mode, then scan USB again.","Back",[](auto){});return;}
    ScanAndPreview(true);
}
}

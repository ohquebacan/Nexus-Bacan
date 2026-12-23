// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/nexus_desliz.hpp"
#include <cmath>
#include "nexus/usb_import.hpp"
#include "nexus_traduccion.hpp"
#include "nexus/manager.hpp"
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
#include "ui/sidebar.hpp"
#include "ui/progress_box.hpp"
#include "ui/usb_import_view.hpp"
#include "ui/usb_import_icons.hpp"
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
    u64 borrar{};          // juego que se puede borrar del USB desde Detalles (0 = no)
    u64 borrar_copia{};    // juego que esta consola también tiene: solo se borra la copia del USB
    u64 bytes_copia{};     // lo que ocupan sus archivos en el USB (como máximo se libera esto)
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
    // Los que la consola no tiene: la portada se lee del propio juego en el USB, en segundo plano.
    std::unique_ptr<UsbImportIcons> del_usb;
    static Vec4 Row(size_t index){return {54,164+float(index%PageRows)*72,748,64};}
    bool Active() const{return HasFocus()&&!ShouldPop();}
    void Open(){if(!Active()||selected>=rows.size())return;if(rows[selected].accion){rows[selected].accion();return;}const auto t=TextoDetalle(rows[selected]);if(!t.empty())App::Push<OptionBox>(t,TR("Volver"),[](auto){});}
    // Sin detalle propio, la ventana muestra el nombre y el resumen del panel (antes salía en blanco).
    static std::string TextoDetalle(const ReviewRow& r){if(!r.detail.empty())return r.detail;if(r.resumen.empty())return {};return r.title+"\n\n"+r.resumen;}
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
    void SetIconosDelUsb(std::shared_ptr<const UsbImportScan> scan){del_usb=std::make_unique<UsbImportIcons>(std::move(scan));}
    // Antes de escribir en el USB o en el registro: no queda ninguna lectura en marcha.
    void PararIconos(){if(del_usb)del_usb->Stop();}
    void SetRowAction(size_t i,std::function<void()> accion){if(i<rows.size())rows[i].accion=std::move(accion);}
    void SetPrimaryLabel(std::string label){primary_label=std::move(label);}
    // Y abre el detalle de la fila aunque A haga otra cosa (marcar/desmarcar).
    void SetDetallesEnY(){SetAction(Button::Y,Action{TR("Detalles"),[this]{
        if(!Active()||selected>=rows.size()||TextoDetalle(rows[selected]).empty())return;
        const auto& r=rows[selected];const auto texto=TextoDetalle(r);
        if(r.borrar_copia){
            App::Push<OptionBox>(texto,TR("Volver"),TR("Borrar copia del USB"),0,[this,app=r.borrar_copia,nombre=r.title,bytes=r.bytes_copia](auto c){if(c&&*c==1)ConfirmarBorradoCopia(app,nombre,bytes);});
            return;
        }
        if(!r.borrar){App::Push<OptionBox>(texto,TR("Volver"),[](auto){});return;}
        App::Push<OptionBox>(texto,TR("Volver"),TR("Borrar del USB"),0,[this,app=r.borrar,nombre=r.title](auto c){if(c&&*c==1)ConfirmarBorrado(app,nombre);});
    }});}
    // Nexus Bacán: un juego que esta consola no tiene (por ejemplo, borrado desde
    // HOME) sigue ocupando el USB. Esto borra sus archivos.
    void ConfirmarBorrado(u64 app,std::string nombre){
        App::Push<OptionBox>(TR("¿Borrar ")+nombre+TR(" del USB?\n\nSe borran sus archivos: el juego, sus actualizaciones y DLC. Esta consola no lo tiene, así que el menú HOME no cambia.\n\nTus partidas no se borran."),
            TR("Cancelar"),TR("Borrar"),0,[this,app,nombre](auto c){
            if(!c||*c!=1)return;
            PararIconos();
            auto out=std::make_shared<BorradoUsb>();
            App::Push<ProgressBox>(0,TR("Borrando del USB"),nombre,[app,out](ProgressBox* p){return BorrarFamiliaUsb(p,app,*out);},
            [this,nombre,out](Result rc){
                SetPop();   // la lista ya no vale: se vuelve a revisar al abrirla
                char f[96];std::snprintf(f,sizeof(f),TR("Liberaste %.1f GB en el USB"),double(out->bytes)/(1024.0*1024*1024));
                if(R_FAILED(rc)){
                    std::string d=out->borrados?std::string(f)+TR(", pero no se terminó. "):TR("No se borró nada del USB. ");
                    d+=TR("Probablemente el USB se desconectó o el juego volvió a esta consola. Abre otra vez Juegos del USB y prueba de nuevo.");
                    App::Push<ui::PantallaListo>(false,nombre,d,TR("Tus partidas no se tocaron."));return;
                }
                std::string d=nombre+TR(" ya no está en el USB.");
                if(out->en_uso)d+=TR(" Quedaron ")+std::to_string(out->en_uso)+(out->en_uso==1?TR(" archivo que usa"):TR(" archivos que usa"))+TR(" otro juego.");
                App::Push<ui::PantallaListo>(true,f,d,TR("Tus partidas siguen en la consola."));
            });
        });
    }
    // Nexus Bacán: el juego también está en esta consola (copiado sin borrar, o un USB
    // de otra consola). Se borra solo la copia del USB; la consola sigue igual.
    void ConfirmarBorradoCopia(u64 app,std::string nombre,u64 bytes){
        char t[48];std::snprintf(t,sizeof(t),"%.1f GB",double(bytes)/(1024.0*1024*1024));
        App::Push<OptionBox>(TR("¿Borrar la copia del USB de ")+nombre+TR("?\n\nSe borran del USB sus archivos (hasta ")+t+TR("). El juego sigue en esta consola y se juega igual que ahora.\n\nSi usabas esta copia en otra consola, allá ya no va a estar. Tus partidas no se borran."),
            TR("Cancelar"),TR("Borrar"),0,[this,app,nombre](auto c){
            if(!c||*c!=1)return;
            PararIconos();
            auto out=std::make_shared<BorradoUsb>();
            App::Push<ProgressBox>(0,TR("Borrando la copia del USB"),nombre,[app,out](ProgressBox* p){return BorrarCopiaUsb(p,app,*out);},
            [this,nombre,out](Result rc){
                SetPop();   // la lista ya no vale: se vuelve a revisar al abrirla
                char f[96];std::snprintf(f,sizeof(f),TR("Liberaste %.1f GB en el USB"),double(out->bytes)/(1024.0*1024*1024));
                std::string quedan;
                if(out->en_uso)quedan=TR(" Quedaron ")+std::to_string(out->en_uso)+(out->en_uso==1?TR(" archivo que esta consola lee del USB o que usa otro juego del USB."):TR(" archivos que esta consola lee del USB o que usa otro juego del USB."));
                if(R_FAILED(rc)){
                    std::string d=out->borrados?std::string(f)+TR(", pero no se terminó. "):TR("No se borró nada del USB. ");
                    d+=TR("Probablemente el USB se desconectó. Abre otra vez Juegos del USB y prueba de nuevo.");
                    App::Push<ui::PantallaListo>(false,nombre,d,TR("El juego sigue en esta consola."));return;
                }
                if(!out->borrados){
                    App::Push<ui::PantallaListo>(false,nombre,TR("No se borró nada:")+(quedan.empty()?std::string(TR(" ya no quedaban archivos suyos en el USB.")):quedan),TR("El juego sigue en esta consola."));return;
                }
                App::Push<ui::PantallaListo>(true,f,TR("La copia del USB de ")+nombre+TR(" ya no está.")+quedan,TR("El juego sigue en esta consola."));
            });
        });
    }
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
        if(!etiqueta.empty())violet::Pill(vg,1226,130,etiqueta.c_str(),etiqueta_tono==Tono::Dorado?violet::AccentStrong():etiqueta_tono==Tono::Gris?muted:violet::Accent());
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
                    nvgStrokeColor(vg,violet::OnAccent());nvgStrokeWidth(vg,3);nvgLineCap(vg,NVG_ROUND);nvgLineJoin(vg,NVG_ROUND);nvgStroke(vg);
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
                int portada=it==imagenes.end()?0:it->second;
                if(portada<=0&&del_usb){
                    const auto* r=title::GetAsync(rows[i].icono);
                    if(r&&(r->status==title::NacpLoadStatus::Error||r->status==title::NacpLoadStatus::Loaded))portada=del_usb->Get(vg,rows[i].icono);
                }
                gfx::drawImage(vg,ix,box.y+6,52,52,portada<=0?App::GetDefaultImage():portada,8);
                tx=ix+64;
            }
            nvgSave(vg);nvgIntersectScissor(vg,tx,box.y+4,box.x+box.w-derecha-tx,box.h-8);
            DrawLine(vg,tx,box.y+8,22,fg,rows[i].title,box.x+box.w-derecha-tx);
            DrawLine(vg,tx,box.y+37,16,muted,rows[i].subtitle,box.x+box.w-derecha-tx);nvgRestore(vg);
            if(!rows[i].pill.empty()){
                const auto c=rows[i].tono==Tono::Acento?violet::Accent():rows[i].tono==Tono::Dorado?violet::AccentStrong():rows[i].tono==Tono::Rojo?violet::Red():muted;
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
// Nexus Bacán: el detalle de cada elemento, en español. La revisión del USB
// escribe sus motivos en inglés (los tests los comparan); aquí se muestran traducidos.
const char* FriendlyStatus(UsbImportStatus status,bool selected){
    switch(status){case UsbImportStatus::Ready:return selected?TR("lista para reparar"):TR("sin elegir");
        case UsbImportStatus::AlreadyRegistered:return selected?TR("se incluye para reparar el grupo"):TR("ya está en esta consola");
        case UsbImportStatus::Incomplete:return TR("hay que revisarlo");
        case UsbImportStatus::TicketMissing:return TR("le falta su permiso");}
    return TR("hay que revisarlo");
}
static const char* TipoEs(view::Kind k){
    switch(k){case view::Kind::Game:return TR("Juego");case view::Kind::Update:return TR("Actualización");case view::Kind::AddOn:return "DLC";
        case view::Kind::AddOnUpdate:return TR("Actualización de DLC");default:return TR("Otro contenido");}
}
static std::string VersionEs(u32 v){return v?"v"+std::to_string(v>>16)+" ("+std::to_string(v)+")":"v0";}
static std::string MotivoEs(const UsbImportTitle& item){
    if(item.otra_version)
        return TR("Esta consola tiene la ")+VersionEs(item.version_en_consola)+TR(" de esto y el USB trae la ")+VersionEs(item.record.key.version)+
            TR(". La del USB se queda en el USB; para usarla aquí, instálala con Instalar.");
    static const std::pair<const char*,const char*> tabla[]={
        {"A different version or unsupported storage location is already registered for this item. Use the installer to update it; this repair will not downgrade or move it.",TR("Ya hay registrada otra versión de esto, o en un lugar que no es compatible. Para cambiarla, usa Instalar: la reparación no baja de versión ni lo mueve.")},
        {"More than one native storage record claims this item. Resolve the existing installation before repairing its USB family.",TR("Hay más de un registro en la SD o la consola para esto. Arregla esa instalación antes de reparar el grupo del USB.")},
        {"This exact item is registered on native SD/internal storage with its required files and permissions. It will be preserved; no USB routing or native content will be changed.",TR("Esto ya está registrado en la SD o la consola, con sus archivos y permisos. Se queda así; no se cambia nada.")},
        {"This item has a native SD/internal installation that is incomplete, conflicting, or missing current-system permissions. Use the installer or Move to USB; USB family repair will not repoint native content.",TR("Esto está instalado en la SD o la consola, pero incompleto, en conflicto o sin su permiso. Usa Instalar o Mover al USB; la reparación del USB no cambia lo que está en la SD o la consola.")},
        {"A newer version is already registered in this system. This older USB version will not be published or used to repair the family.",TR("Esta consola ya tiene una versión más nueva. Esta versión del USB, más vieja, no se usa.")},
        {"The existing USB routing entries conflict with this game's content or exceed the safe index limit. Restore the correct backup or resolve the existing installation before repairing this family.",TR("Las rutas del USB no coinciden con el contenido de este juego o pasan el límite seguro. Restaura el respaldo correcto o arregla la instalación antes de reparar.")},
        {"The current system's metadata exceeds the recovery journal's safe size limit. Use the installer for this title.",TR("Los datos de este juego en la consola pasan el tamaño seguro para repararlo. Usa Instalar.")},
        {"This title and version are already registered with different content. Reinstall from your original backup to resolve the conflict.",TR("Esta misma versión ya está registrada con otro contenido. Reinstálalo desde tu respaldo original.")},
        {"Content metadata, HOME records, USB routing and current-system permissions are present. This item can be verified with any other member of its game family that needs repair.",TR("Están sus datos, su registro en el HOME, su ruta al USB y su permiso. Se comprueba junto con el resto de su grupo si algo necesita reparación.")},
        {"Registration and permissions are present, but the HOME USB icon cache is missing or damaged. The whole USB game family will be verified before refreshing it.",TR("Están su registro y su permiso, pero falta o está dañado su ícono del HOME. Se comprueba todo el grupo antes de rehacerlo.")},
        {"This system has a game-family registration that was not found as a complete record on this USB drive. Restore its missing files from your original backup before repairing the family.",TR("Esta consola tiene registrado algo de este grupo que no está completo en el USB. Restaura lo que falta desde tu respaldo original antes de reparar.")},
        {"This family member is already complete on native SD/internal storage with current-system permissions. Its content, records and routing will be preserved.",TR("Esta parte del grupo ya está completa en la SD o la consola, con su permiso. Se queda como está.")},
        {"The native family member is missing current-system permissions. Restore it using the original installer/backup before repairing the USB family.",TR("A esta parte del grupo en la SD o la consola le falta su permiso. Restáurala con tu instalador o respaldo original antes de reparar.")},
        {"The base game is missing from the scanned USB family and has no verified native installation. Restore the base game from your original backup first.",TR("Falta el juego base en el USB y tampoco está en la SD o la consola. Restaura primero el juego base desde tu respaldo original.")},
        {"The base game is not registered in this system, and its latest copy on this drive is not ready to import. Install or repair the base game first.",TR("El juego base no está en esta consola y su copia del USB todavía no se puede agregar. Instala o repara primero el juego base.")},
        {"The metadata file changed or is unreadable. Scan the drive again.",TR("Su archivo de datos cambió o no se puede leer. Revisa el USB otra vez.")},
        {"This metadata is unsupported, too large for recovery, or contains an inconsistent NCA reference.",TR("Sus datos no son compatibles, son demasiado grandes o apuntan a un archivo que no coincide.")},
        {"More than one metadata NCA claims this title and version. Reinstall from your original backup to resolve the conflict.",TR("Hay más de un archivo de datos para esta misma versión. Reinstálalo desde tu respaldo original.")},
        {"Ticket missing: reinstall from your original backup. This system has no ticket and no usable ticket was saved on this USB drive.",TR("Le falta su permiso: reinstálalo desde tu respaldo original. Esta consola no lo tiene y el USB no guarda uno que sirva.")},
        {"Ticket missing: the saved ticket is invalid or belongs to another console. Reinstall from your original backup.",TR("Le falta su permiso: el que trae el USB no sirve o es de otra consola. Reinstálalo desde tu respaldo original.")},
    };
    for(const auto& [en,es]:tabla)if(item.reason==en)return es;
    static const std::string falta="Missing, wrong-size or unreadable content: ";
    if(item.reason.rfind(falta,0)==0)return TR("Falta un archivo, no tiene el tamaño correcto o no se puede leer: ")+item.reason.substr(falta.size());
    return item.reason;
}
// `familia` vacío: el grupo no tiene un motivo que mostrar (por ejemplo, ya está en esta consola).
std::string ItemDetails(const UsbImportTitle& item,bool selected,const std::string& familia){
    char id[32]{};snprintf(id,sizeof(id),"%016llX",static_cast<unsigned long long>(item.record.key.id));
    const char* estado=item.otra_version?TR("otra versión que la de esta consola"):FriendlyStatus(item.status,selected);
    std::string text=item.name+"\n"+TipoEs(Kind(item.record.key.type))+" · "+estado;
    const auto motivo=MotivoEs(item);
    // Si el motivo ya lo explica (ya está en la consola, otra versión), no se repite arriba.
    const bool solo_motivo=!motivo.empty()&&(item.otra_version||(item.status==UsbImportStatus::AlreadyRegistered&&!selected));
    if(!solo_motivo){text+="\n\n";switch(item.status){
        case UsbImportStatus::Ready:text+=selected?TR("Listo para comprobar y reparar junto con las actualizaciones y el DLC de este juego en el USB. Se reutilizan los archivos que ya están en el USB."):familia.empty()?TR("No entra en esta reparación: puede tener prioridad una versión más nueva o lo que ya está en la SD o la consola."):TR("Por sí solo está listo, pero todo su grupo tiene que pasar la revisión antes de reparar cualquier parte.");break;
        case UsbImportStatus::AlreadyRegistered:text+=selected?TR("Esto del USB ya está bien. Se incluye para que el juego, sus actualizaciones y su DLC se reparen juntos."):TR("Esto ya está registrado en esta consola. Su registro actual se queda.");break;
        case UsbImportStatus::Incomplete:text+=TR("Todavía no se puede agregar sin riesgo. Lee el motivo de abajo antes de volver a intentar.");break;
        case UsbImportStatus::TicketMissing:text+=TR("Los archivos están, pero a esta consola le falta su permiso. En la consola donde el juego funciona, usa Llevar el USB a otra consola. Si no tienes esa consola, reinstálalo desde tu respaldo original.");break;
    }}
    if(!familia.empty())text+=TR("\n\nNo se repara el grupo: ")+familia;
    if(!motivo.empty())text+="\n\n"+motivo;
    text+="\n\nID: "+std::string(id)+TR("\nVersión: ")+VersionEs(item.record.key.version);
    if(!item.meta_path.empty())text+=TR("\nArchivo de datos: ")+item.meta_path;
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
        // LISTO y qué se agregó. Sin pedir reinicio: los juegos abren sin reiniciar la consola.
        std::string frase=std::to_string(result->imported)+(result->imported==1?TR(" elemento agregado"):TR(" elementos agregados"))+TR(" a esta consola");
        std::string detalle=TR("Ya están en el menú HOME con la marca USB, listos para jugar.");
        // Solo lo que se intentó y falló: lo que no se marcó o ya estaba no cuenta.
        if(result->failed)detalle+="\n"+std::to_string(result->failed)+(result->failed==1?TR(" no se pudo agregar: está en Detalles."):TR(" no se pudieron agregar: están en Detalles."));
        const char* aviso=TR("No se copió ni se borró ningún juego ni partida.");
        if(result->failed)App::Push<ui::PantallaListo>(true,frase,detalle,aviso,TR("Ver detalles"),[result,rc]{ResultDetails(result,rc);},TR("Aceptar"));
        else App::Push<ui::PantallaListo>(true,frase,detalle,aviso);
        return;
    }
    ResultDetails(result,rc);
}
void ResultDetails(std::shared_ptr<UsbImportResult> result,Result rc){
    const auto heading=result->pending?"Recovery needed":result->rolled_back?"Previous registration restored":R_FAILED(rc)?"Adding games stopped":"USB import complete";
    const auto summary="Added: "+std::to_string(result->imported)+" items  /  Not added: "+std::to_string(result->skipped)+" items";
    const auto note=result->pending?"Keep the backups. Restore them before installing or moving anything.":"Choose a result below to see exactly what happened.";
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
    else if(result->restart&&(R_FAILED(rc)||result->rolled_back))menu->SetPrimary("Exit Manager",[]{App::Exit();});
    App::Push(std::move(menu));
}
// «Llevar el USB a otra consola»: sin pasos. Se revisa qué tiene el USB, se
// copian solos los permisos que falten (lo que antes era «Preparar») y se
// muestra un juego por fila con lo que puede viajar.
void PrepareForAnotherCard(std::shared_ptr<UsbImportScan> scan){
    auto plan=std::make_shared<UsbTicketPreparePlan>();auto result=std::make_shared<UsbTicketPrepareResult>();
    auto guardo=std::make_shared<Result>(0);
    App::Push<ProgressBox>(0,TR("Llevar el USB a otra consola"),TR("Revisando qué puede viajar"),[scan,plan,result,guardo](ProgressBox* p)->Result{
        R_TRY(PlanUsbTicketPreparation(p,*scan,*plan));
        // Los permisos que faltan se guardan ya: es lo único que hace falta para que viajen.
        if(plan->complete&&plan->tickets_to_save)*guardo=PrepareUsbTickets(p,*plan,*result);
        return 0;
    },[plan,result,guardo](Result rc){
        if(R_FAILED(rc)||!plan->complete){App::Push<OptionBox>(Failure(TR("No se pudo revisar el USB."),plan->detail,rc,TR("No se cambió nada. Probablemente el USB se desconectó: conéctalo y vuelve a intentarlo.")),TR("Volver"),[](auto){});return;}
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
        const char* pill[]={TR("LISTO PARA VIAJAR"),TR("SOLO AQUÍ"),TR("INCOMPLETO")};
        static const Tono tono[]={Tono::Acento,Tono::Dorado,Tono::Gris};
        static const char* resumen[]={
            TR("Listo: en la otra consola aparece para agregar. Conecta el USB ahí y elige Agregar.\n\nViajan el juego, su actualización y su DLC. Las partidas se quedan en cada consola."),
            TR("Probablemente comprado en la eShop de esta consola: su permiso solo sirve aquí. En la otra consola hay que instalarlo desde su archivo original."),
            TR("En el USB solo hay restos de un movimiento cancelado. Si el juego está completo en la SD, muévelo otra vez al USB. Los restos se quitan en Tu USB › Reparar.")};
        for(const auto base:orden){
            const auto& g=juegos[base];
            std::string partes=g.base?TR("juego"):"";
            if(g.act)partes+=partes.empty()?TR("actualización"):TR(" + actualización");
            if(g.dlc)partes+=partes.empty()?"DLC":" + DLC";
            viajan+=g.estado==0;
            ReviewRow fila{g.nombre,partes,"",pill[g.estado],tono[g.estado]};
            fila.icono=base;fila.resumen=resumen[g.estado];rows.push_back(std::move(fila));
        }
        // Ports: su carpeta ya está en el USB; en la otra consola se les crea el acceso.
        size_t total=orden.size();
        if(g_ports_en_usb)for(const auto& nombre:g_ports_en_usb()){
            ++viajan;++total;
            ReviewRow fila{nombre,TR("port con su carpeta en el USB"),"",TR("LISTO PARA VIAJAR"),Tono::Acento};
            fila.resumen=TR("Su carpeta, sus partidas y ajustes ya están en el USB. En la otra consola: Juegos del USB › Ports del USB le crea el acceso en el HOME.");
            rows.push_back(std::move(fila));
        }
        std::stable_sort(rows.begin(),rows.end(),[](const ReviewRow& a,const ReviewRow& b){return a.tono==Tono::Acento&&b.tono!=Tono::Acento;});
        const std::string resumen_total=std::to_string(viajan)+TR(" de ")+std::to_string(total)+(viajan==1?TR(" puede viajar"):TR(" pueden viajar"));
        auto menu=std::make_unique<ReviewMenu>(TR("Llevar el USB a otra consola"),resumen_total,
            guardado?TR("Todo lo que dice LISTO PARA VIAJAR aparece en la otra consola para agregar: conecta el USB ahí, abre Nexus Bacán y elige Agregar."):
            TR("No se pudieron guardar algunos permisos. Probablemente el USB se desconectó: vuelve a abrir esta pantalla para reintentar."),std::move(rows));
        menu->SetPanel(std::to_string(viajan)+TR(" DE ")+std::to_string(total)+TR("\nPUEDEN VIAJAR"));
        if(viajan==total&&total)menu->SetEtiqueta(TR("Todo listo para viajar"),Tono::Acento);
        else if(viajan)menu->SetEtiqueta(std::to_string(viajan)+TR(" listos para viajar"),Tono::Acento);
        App::Push(std::move(menu));
    },ProgressBoxOption::None,nexus::safety::Operation::MayWrite);
}
void PreparationHelp(std::shared_ptr<UsbImportScan> scan){
    // Maqueta «Un USB, varias consolas»: primero el dibujo de cómo funciona; X sigue.
    App::Push<ui::PantallaVariasConsolas>(TR("Ver qué puede viajar"),[scan]{PrepareForAnotherCard(scan);});
}
void Preview(std::shared_ptr<UsbImportScan> scan){
    const auto plan=PlanUsbLibrary(*scan);
    const auto counts=CountPreview(*scan,plan);
    std::vector<ReviewRow> rows;
    std::string details="Games ready: "+std::to_string(plan.summary.repairable_games)+"  /  "+std::to_string(counts.ready)+" items to verify\n\nNeed checking: "+std::to_string(plan.summary.blocked_games)+"  /  "+view::ReadyBreakdown(counts)+"\n\nOther items: "+view::OtherBreakdown(counts)+"\n\nBase games, updates and DLC are checked and repaired together as game families. Healthy USB members are included when another member needs repair. A missing or unsafe member blocks that family's changes. Native registrations are kept and newer installed versions are not downgraded. DLC items include DLC updates.\n\nYour USB game files and saves stay in place.";
    if(!scan->detail.empty())details+="\n\nScan details:\n"+scan->detail;
    // Nexus Bacán (maqueta 6): una fila por juego, con su estado en una etiqueta.
    struct Familia{std::string nombre;int estado=4;bool juego{},act{},dlc{};std::string detalle;
        // También en esta consola: lo que no está registrado es solo otra versión de lo que la consola ya tiene.
        bool en_consola{},solo_versiones{true},tambien{};u32 v_usb{},v_consola{};bool hay_version{};
        bool app_en_consola{};std::vector<size_t> indices;std::map<std::string,u64> archivos;};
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
        if(item.status==UsbImportStatus::AlreadyRegistered&&item.registration==UsbImportRegistration::Native)f.en_consola=true;
        else if(item.status==UsbImportStatus::Incomplete&&item.otra_version){
            if(!f.hay_version||k==view::Kind::Update){f.v_usb=item.record.key.version;f.v_consola=item.version_en_consola;f.hay_version=true;}
        }else if(item.status!=UsbImportStatus::AlreadyRegistered)f.solo_versiones=false;
        f.indices.push_back(index);f.app_en_consola|=item.app_en_consola;
        for(const auto& c:item.record.content){u64 sz{};ncmContentInfoSizeToU64(&c.info,&sz);f.archivos[HexId(&c.info.content_id)]=sz;}
        if(!f.detalle.empty())f.detalle+="\n\n";
        f.detalle+=ItemDetails(item,counts.selected[index],reason);
    }
    // El juego está en la SD (o la consola) y también en el USB, con otra versión: un USB
    // de otra consola, o una copia sin borrar y después una actualización. Es normal: aquí
    // se juega desde la SD o la consola. No falta nada ni hay que borrar.
    for(auto& [app,f]:familias)if(f.estado==2&&f.en_consola&&f.solo_versiones&&f.hay_version){
        f.tambien=true;f.estado=3;
        // Sin «No se repara el grupo»: no hay nada que reparar.
        f.detalle.clear();
        for(const auto i:f.indices){if(!f.detalle.empty())f.detalle+="\n\n";f.detalle+=ItemDetails(scan->titles[i],counts.selected[i],{});}
    }
    size_t n[4]{};
    for(const auto app:orden)++n[std::min(familias[app].estado,3)];
    std::stable_sort(orden.begin(),orden.end(),[&](u64 a,u64 b){return familias[a].estado<familias[b].estado;});
    size_t ocultos=0;std::vector<std::pair<size_t,u64>> agregables;  // fila y juego de lo que se puede agregar
    for(const auto app:orden){
        const auto& f=familias[app];
        std::string partes=f.juego?TR("juego"):"";
        if(f.act)partes+=partes.empty()?TR("actualización"):TR(" + actualización");
        if(f.dlc)partes+=partes.empty()?"DLC":" + DLC";
        // Maqueta «Un USB, varias consolas»: tres palabras claras; lo técnico, en Detalles.
        const char* pill[]={TR("SE PUEDE AGREGAR"),TR("NECESITA SU ARCHIVO"),TR("INCOMPLETO"),TR("YA ESTÁ")};
        const char* sub[]={TR("se agrega sin copiar nada y se juega desde el USB"),TR("probablemente comprado en la eShop de otra consola: A para ver qué hacer"),TR("falta algo en el USB: A para ver qué"),TR("ya aparece en esta consola")};
        static const Tono tono[]={Tono::Acento,Tono::Dorado,Tono::Dorado,Tono::Gris};
        static const char* resumen[]={
            TR("Se registra en esta consola con su permiso, que viene en el USB. No se copia nada: el juego sigue en el USB.\n\nA lo marca o desmarca. Tus partidas de esta consola no cambian.\n\nY: detalles, o borrarlo del USB."),
            TR("Probablemente se compró en la eShop de otra consola: su permiso está atado a esa consola. Instálalo aquí desde su archivo original.\n\nY muestra el detalle o lo borra del USB."),
            TR("Falta algo de este juego en el USB, muchas veces restos de un movimiento cancelado. Si el juego está completo en la SD, no pasa nada: Ayuda y opciones › Tu USB › Reparar.\n\nY muestra qué falta o lo borra del USB."),
            TR("Ya está en esta consola. No hace falta hacer nada.")};
        const int e=std::min(f.estado,3);
        // Lo que no se reconoce no es un juego que se pueda agregar: va solo al informe técnico (R).
        if(f.nombre=="Contenido que no se reconoce"){++ocultos;continue;}
        ReviewRow fila{f.nombre,(partes.empty()?std::string():partes+"  ·  ")+sub[e],f.detalle,pill[e],tono[e]};
        fila.icono=app;
        fila.resumen=resumen[e];
        if(f.tambien){
            char v[200];
            std::snprintf(v,sizeof(v),TR("El USB trae la versión v%u y esta consola tiene la v%u."),unsigned(f.v_usb>>16),unsigned(f.v_consola>>16));
            fila.subtitle=(partes.empty()?std::string():partes+"  ·  ")+TR("también en esta consola, con otra versión");
            fila.resumen=std::string(TR("Esta consola ya tiene este juego y se juega desde aquí. La copia del USB puede venir de otra consola o de copiar sin borrar: está bien así y no se toca.\n\n"))+v+
                TR(" Si quieres esa versión aquí, instálala con Instalar.\n\nY: detalles o borrar la copia del USB.");
        }
        // Lo que esta consola tiene en la SD o la consola: se puede borrar solo la copia del USB.
        if(e==3&&f.en_consola){
            fila.borrar_copia=app;for(const auto& [id,sz]:f.archivos)fila.bytes_copia+=sz;
            if(!f.tambien)fila.resumen+=TR("\n\nY: detalles o borrar la copia del USB.");
        }
        // Solo lo que esta consola no tiene: si lo tiene, el borrado lo rechaza (sus archivos
        // pueden estar en uso), así que ni se ofrece.
        if(e<=2&&!f.app_en_consola)fila.borrar=app;
        if(e==0)agregables.push_back({rows.size(),app});
        rows.push_back(std::move(fila));
    }
    // Ports con forwarder (carpeta .nro en el USB): no se registran como juego;
    // en otra consola se les crea el acceso del HOME. Lo resuelve el menú principal.
    if(g_ports_usb){ReviewRow fila{TR("Ports del USB"),TR("Crea en esta consola el acceso de los ports que están en el USB"),"",TR("ABRIR"),Tono::Acento,g_ports_usb};
        fila.resumen=TR("Los ports con acceso directo (FIFA Street, Sheep Raider…) viajan dentro del USB con sus partidas y ajustes.\n\nA busca los que esta consola todavía no tiene y les crea el acceso en el HOME.");rows.push_back(std::move(fila));}
    std::string summary,note,panel;
    if(scan->titles.empty()){
        summary=(scan->nca_files||scan->unreadable_ncas)?TR("hay archivos, pero ningún juego que se pueda leer"):TR("no hay juegos instalados en el USB");
        panel=TR("NADA QUE\nAGREGAR");
        note=TR("Esto sirve para juegos que ya están instalados en el USB, por ejemplo desde otra SD o consola. Para archivos NSP, NSZ, XCI o XCZ usa Instalar.");
    }else{
        char t[160];std::snprintf(t,sizeof(t),TR("%zu se pueden agregar  ·  %zu no  ·  %zu ya están"),n[0],n[1]+n[2],n[3]);summary=t;
        if(n[0]){panel=std::to_string(n[0])+(n[0]==1?TR(" SE PUEDE\nAGREGAR"):TR(" SE PUEDEN\nAGREGAR"));
            note=TR("Se registran en esta consola con el permiso que viene en el USB. No se copia nada: siguen en el USB. Tus partidas de esta consola no cambian.");}
        else if(n[1]+n[2]){panel=std::to_string(n[1]+n[2])+TR(" POR REVISAR");
            note=TR("Tienen algo incompleto en el USB, muchas veces restos de un movimiento cancelado. Si el juego está completo en la SD, no pasa nada: puedes borrar esos restos en Ayuda y opciones > Tu USB > Reparar.");
            if(n[1])note+=TR(" Los que dicen NECESITA SU ARCHIVO: en la consola donde funcionan, usa Y Llevar a otra consola; si no se puede, instálalos desde su archivo original.");}
        else{panel=TR("TODO\nEN ORDEN");note=TR("Todo lo que hay en el USB ya aparece en esta consola. No hace falta hacer nada.");}
    }
    auto menu=std::make_unique<ReviewMenu>(TR("Juegos del USB"),summary,note,std::move(rows));
    menu->SetIconosDelUsb(scan);
    menu->SetPanel(panel);
    if(n[0])menu->SetEtiqueta(std::to_string(n[0])+(n[0]==1?TR(" se puede agregar"):TR(" se pueden agregar")),Tono::Acento);
    else if(!scan->titles.empty()&&!(n[1]+n[2]))menu->SetEtiqueta(TR("Todo en orden"),Tono::Acento);
    // Maqueta: A marca o desmarca, Y detalles, X agrega (botón del panel), L lleva a otra consola, R el informe técnico.
    menu->SetDetallesEnY();
    if(!agregables.empty())menu->SetEtiquetaA(TR("Marcar"));
    menu->SetBoton(Button::L,TR("Llevar a otra consola"),[scan]{PreparationHelp(scan);});
    if(ocultos)details+=TR("\n\nContenido que no se reconoce: ")+std::to_string(ocultos)+TR(" (no se muestra en la lista).");
    menu->SetBoton(Button::R,TR("Informe técnico"),[details]{App::Push<OptionBox>(details,TR("Volver"),[](auto){});});
    auto elegidos=std::make_shared<std::set<u64>>();
    for(const auto& [fila,app]:agregables){elegidos->insert(app);menu->SetRowCheck(fila,true);}
    const auto etiqueta=[](size_t n){return n==1?std::string(TR("Agregar 1 juego")):TR("Agregar ")+std::to_string(n)+TR(" juegos");};
    for(const auto& [fila,app]:agregables){
        menu->SetRowAction(fila,[ptr=menu.get(),elegidos,fila=fila,app=app,etiqueta]{
            const bool si=!elegidos->contains(app);
            if(si)elegidos->insert(app);else elegidos->erase(app);
            ptr->SetRowCheck(fila,si);
            ptr->SetRowPill(fila,si?TR("SE PUEDE AGREGAR"):TR("SIN MARCAR"),si?Tono::Acento:Tono::Gris,si?
                TR("Se registra en esta consola con su permiso, que viene en el USB. No se copia nada: el juego sigue en el USB.\n\nA lo marca o desmarca. Tus partidas de esta consola no cambian."):
                TR("No se va a agregar. A lo vuelve a marcar."));
            ptr->SetPrimaryLabel(etiqueta(elegidos->size()));
        });
    }
    auto todos=std::make_shared<std::vector<u64>>();for(const auto& [fila,app]:agregables)todos->push_back(app);
    if(counts.ready&&plan.summary.repairable_games)menu->SetPrimary(etiqueta(elegidos->size()),[scan,counts,elegidos,todos,ptr=menu.get()]{
        if(elegidos->empty()){App::Push<OptionBox>(TR("No hay ningún juego marcado. Marca con A los que quieras agregar."),TR("Entendido"),[](auto){});return;}
        auto excluir=std::make_shared<std::set<u64>>();for(const auto app:*todos)if(!elegidos->contains(app))excluir->insert(app);
        const size_t families=elegidos->size();
        auto consumed=std::make_shared<bool>();
        App::Push<OptionBox>(TR("¿Agregar ")+std::to_string(families)+(families==1?TR(" juego al HOME?\n\n"):TR(" juegos al HOME?\n\n"))+TR("Primero se comprueban los archivos del USB y se respaldan los registros de esta consola. No se copia ni se borra ningún juego ni partida. Lo que no esté completo se salta y aparece en el reporte.\n\nNo saques la SD ni el USB."),TR("Cancelar"),TR("Agregar"),0,[scan,ptr,consumed,excluir](auto choice){
            if(*consumed)return;*consumed=true;
            if(!choice||*choice!=1||ptr->ShouldPop())return;ptr->PararIconos();ptr->SetPop();auto result=std::make_shared<UsbImportResult>();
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
// Nexus Bacán, maqueta «Elegir qué mover» (13-nov-2026): todos los juegos de la SD
// con casilla, peso (con barrita) y hace cuánto no se abren; L/R cambian el orden
// (más pesados, menos usados, propuestos); arriba una barra de lo marcado contra
// lo que cabe en el USB; Y marca en lote; X mueve. Nunca deja pasarse del USB.
class ElegirMover final:public ui::menu::MenuBase {
    static constexpr size_t Filas=6;
    static constexpr float Alto=Filas*64-6;  // alto visible de la lista
    static constexpr double GB=1024.0*1024*1024;
    struct Item{int fila{-1};std::string grupo;};
    std::vector<FilaLiberar> datos;std::vector<char> marcado;
    std::vector<Item> items;size_t sel{};int orden{};
    ui::Desliz desliz;  // lista con desplazamiento suave
    s64 sd_libre{};u64 usb_libre{};bool registro_ok{};u64 mayor{1};
    std::function<void(std::vector<u64>,std::vector<u64>)> mover;
    std::string aviso;u64 aviso_hasta{};
    std::map<u64,int> imagenes;std::set<u64> pedidos;
    bool Activo() const{return HasFocus()&&!ShouldPop();}
    double Cabe() const{return std::max(0.0,double(usb_libre)-GB);}   // 1 GB de margen
    u64 Marcado() const{u64 b=0;for(size_t i=0;i<datos.size();++i)if(marcado[i])b+=datos[i].bytes;return b;}
    size_t CuantosMarcados() const{size_t n=0;for(auto m:marcado)n+=m!=0;return n;}
    static std::string Hace(const FilaLiberar& f){
        if(!f.minutos_ok)return "";
        const u32 d=f.minutos/(60*24);
        if(d==0)return TR("hoy");if(d==1)return TR("ayer");
        if(d<14)return TR("hace ")+std::to_string(d)+TR(" días");
        if(d<60)return TR("hace ")+std::to_string(d/7)+TR(" semanas");
        if(d<365)return TR("hace ")+std::to_string(d/30)+(d/30==1?TR(" mes"):TR(" meses"));
        return d<730?TR("hace 1 año"):TR("hace ")+std::to_string(d/365)+TR(" años");
    }
    void Avisar(std::string t){aviso=std::move(t);aviso_hasta=armGetSystemTick()+armNsToTicks(6'000'000'000ULL);}
    void Armar(){
        const int antes=sel<items.size()?items[sel].fila:-1;
        items.clear();
        std::vector<int> idx(datos.size());for(size_t i=0;i<idx.size();++i)idx[i]=int(i);
        const auto por_peso=[&](int a,int b){return datos[a].bytes>datos[b].bytes;};
        if(orden==1&&registro_ok){
            // Agrupados por hace cuánto no se abren; dentro, el más viejo primero.
            const char* nombres[]={TR("HACE MÁS DE 6 MESES"),TR("1 A 6 MESES"),TR("ESTE MES"),TR("SIN REGISTRO DE USO")};
            std::vector<int> g[4];
            for(int i:idx){const auto& f=datos[i];const u32 d=f.minutos/(60*24);
                g[!f.minutos_ok?3:d>=180?0:d>=30?1:2].push_back(i);}
            for(int k=0;k<4;++k){
                if(g[k].empty())continue;
                std::sort(g[k].begin(),g[k].end(),[&](int a,int b){return k==3?por_peso(a,b):datos[a].minutos>datos[b].minutos;});
                items.push_back({-1,nombres[k]});for(int i:g[k])items.push_back({i,""});
            }
        }else if(orden==2){
            std::vector<int> p,r;for(int i:idx)(datos[i].propuesto?p:r).push_back(i);
            std::sort(p.begin(),p.end(),por_peso);std::sort(r.begin(),r.end(),por_peso);
            if(!p.empty()){items.push_back({-1,TR("PROPUESTOS")});for(int i:p)items.push_back({i,""});}
            if(!r.empty()){items.push_back({-1,p.empty()?TR("EN LA SD"):TR("LOS DEMÁS")});for(int i:r)items.push_back({i,""});}
        }else{
            std::sort(idx.begin(),idx.end(),por_peso);for(int i:idx)items.push_back({i,""});
        }
        sel=0;
        for(size_t i=0;i<items.size();++i)if(items[i].fila==antes&&antes>=0){sel=i;break;}
        if(sel<items.size()&&items[sel].fila<0)Mover(true);
    }
    void Mover(bool abajo){
        if(items.empty())return;
        size_t s=sel;
        do{if(abajo){if(s+1>=items.size())return;++s;}else{if(!s)return;--s;}}while(items[s].fila<0);
        sel=s;
    }
    void Marcar(){
        if(!Activo()||sel>=items.size()||items[sel].fila<0)return;
        const int i=items[sel].fila;const auto& f=datos[i];
        if(!f.movible&&!f.aviso.empty()){App::Push<OptionBox>(f.aviso,TR("Entendido"),[](auto){});return;}
        if(!f.movible){App::Push<OptionBox>(f.nombre+TR(" está abierto ahora\n\nCiérralo desde el menú HOME y vuelve a abrir Nexus Bacán para moverlo."),TR("Entendido"),[](auto){});return;}
        if(!marcado[i]){
            const u64 m=Marcado();const double queda=std::max(0.0,Cabe()-double(m));
            if(double(f.bytes)>queda){
                char t[600];std::snprintf(t,sizeof(t),TR("No cabe en el USB\n\n%s ocupa %.1f GB y en el USB solo quedan %.1f GB para lo que marques (ya marcaste %.1f GB y se deja 1 GB libre).\n\nPara moverlo, desmarca otro juego hasta hacerle lugar, o libera espacio en el USB. No se marcó."),
                    f.nombre.c_str(),double(f.bytes)/GB,queda/GB,double(m)/GB);
                App::Push<OptionBox>(t,TR("Entendido"),[](auto){});return;
            }
        }
        marcado[i]=!marcado[i];
    }
    // Lote: deja marcados solo los que cumplen, de mayor a menor, mientras quepan.
    struct Lote{size_t total{},caben{};u64 bytes{},bytes_caben{};std::vector<int> elegidos;std::vector<int> fuera;};
    Lote Calcular(const std::function<bool(const FilaLiberar&)>& cumple) const{
        Lote l;std::vector<int> c;
        for(size_t i=0;i<datos.size();++i)if(datos[i].movible&&cumple(datos[i]))c.push_back(int(i));
        std::sort(c.begin(),c.end(),[&](int a,int b){return datos[a].bytes>datos[b].bytes;});
        double usado=0;
        for(int i:c){++l.total;l.bytes+=datos[i].bytes;
            if(usado+double(datos[i].bytes)<=Cabe()){usado+=double(datos[i].bytes);l.elegidos.push_back(i);++l.caben;l.bytes_caben+=datos[i].bytes;}
            else l.fuera.push_back(i);}
        return l;
    }
    void Aplicar(const Lote& l){
        std::fill(marcado.begin(),marcado.end(),0);
        for(int i:l.elegidos)marcado[i]=1;
        if(l.fuera.empty()){char t[120];std::snprintf(t,sizeof(t),TR("Se marcaron %zu %s  ·  %.1f GB"),l.caben,l.caben==1?TR("juego"):TR("juegos"),double(l.bytes_caben)/GB);Avisar(t);}
        else if(l.fuera.size()==1){char t[260];std::snprintf(t,sizeof(t),TR("Se marcaron %zu de %zu  ·  %s (%.1f GB) no cabe con lo demás"),l.caben,l.total,datos[l.fuera[0]].nombre.c_str(),double(datos[l.fuera[0]].bytes)/GB);Avisar(t);}
        else{char t[200];std::snprintf(t,sizeof(t),TR("Se marcaron %zu de %zu  ·  los otros %zu no caben en el USB"),l.caben,l.total,l.fuera.size());Avisar(t);}
    }
    void EnLote(){
        if(!Activo())return;
        auto sb=std::make_unique<Sidebar>(TR("Marcar en lote"),TR("Se marca de mayor a menor hasta llenar lo que cabe"),Sidebar::Side::RIGHT);
        const auto desc=[](const Lote& l){
            if(!l.total)return std::string(TR("Ninguno en la SD"));
            char t[160];
            if(l.caben==l.total)std::snprintf(t,sizeof(t),"%zu %s  ·  %.1f GB",l.total,l.total==1?TR("juego"):TR("juegos"),double(l.bytes)/GB);
            else std::snprintf(t,sizeof(t),TR("%zu juegos  ·  %.1f GB  ·  caben %zu (%.1f GB)"),l.total,double(l.bytes)/GB,l.caben,double(l.bytes_caben)/GB);
            return std::string(t);
        };
        const auto opcion=[&](const char* titulo,std::function<bool(const FilaLiberar&)> cumple){
            const auto l=Calcular(cumple);
            sb->Add<SidebarEntryCallback>(titulo,[this,l]{Aplicar(l);},true,desc(l));
        };
        opcion(TR("Los propuestos"),[](const FilaLiberar& f){return f.propuesto;});
        if(registro_ok){
            opcion(TR("Lo que no abres hace más de 6 meses"),[](const FilaLiberar& f){return f.minutos_ok&&f.minutos>=180u*24*60;});
            opcion(TR("Lo que no abres hace más de 1 mes"),[](const FilaLiberar& f){return f.minutos_ok&&f.minutos>=30u*24*60;});
        }
        sb->Add<SidebarEntryCallback>(TR("Llenar el USB con los más pesados"),[this]{Aplicar(Calcular([](const FilaLiberar&){return true;}));},true,TR("Lo que más espacio libera en la SD"));
        sb->Add<SidebarEntryCallback>(TR("Desmarcar todo"),[this]{std::fill(marcado.begin(),marcado.end(),0);Avisar(TR("No hay nada marcado"));},true);
        App::Push(std::move(sb));
    }
    void Confirmar(){
        if(!Activo())return;
        std::vector<u64> ids,rech;u64 b=0;
        for(size_t i=0;i<datos.size();++i){
            if(marcado[i]){ids.push_back(datos[i].id);b+=datos[i].bytes;}
            else if(datos[i].propuesto)rech.push_back(datos[i].id);
        }
        if(ids.empty()){App::Push<OptionBox>(TR("No hay ningún juego marcado. Marca con A los que quieras mover, o usa Y para marcar en lote."),TR("Entendido"),[](auto){});return;}
        if(double(b)>Cabe()){App::Push<OptionBox>(TR("No cabe en el USB\n\nDesmarca alguno y vuelve a intentar. No se cambió nada."),TR("Entendido"),[](auto){});return;}
        SetPop();mover(std::move(ids),std::move(rech));
    }
    int Icono(NVGcontext* vg,u64 id){
        if(pedidos.insert(id).second)title::PushAsync(id);
        if(auto it=imagenes.find(id);it!=imagenes.end())return it->second;
        const auto* r=title::GetAsync(id);
        if(!r||r->status==title::NacpLoadStatus::None)return 0;
        int h=0;
        if(r->status==title::NacpLoadStatus::Loaded&&!r->icon.empty()){auto img=ImageLoadIcon(r->icon);if(!img.data.empty())h=nvgCreateImageRGBA(vg,img.w,img.h,0,img.data.data());}
        imagenes[id]=h;return h;
    }
public:
    ElegirMover(std::vector<FilaLiberar> filas,s64 sd,u64 usb,bool registro,int orden_inicial,std::function<void(std::vector<u64>,std::vector<u64>)> fn)
        :MenuBase(TR("Elegir qué mover"),ui::menu::MenuFlag_None),datos(std::move(filas)),orden(orden_inicial),sd_libre(sd),usb_libre(usb),registro_ok(registro),mover(std::move(fn)){
        marcado.resize(datos.size());
        for(size_t i=0;i<datos.size();++i){marcado[i]=datos[i].propuesto&&datos[i].movible;mayor=std::max(mayor,datos[i].bytes);}
        if(!registro_ok&&orden==1)orden=0;
        Armar();
        SetAction(Button::A,Action{TR("Marcar"),[this]{Marcar();}});
        SetAction(Button::B,Action{TR("Volver"),[this]{if(Activo())SetPop();}});
        SetAction(Button::Y,Action{TR("Marcar en lote"),[this]{EnLote();}});
        SetAction(Button::X,Action{[this]{Confirmar();}});   // el botón ya está dibujado
        SetAction(Button::UP,Action{[this]{if(Activo())Mover(false);}});
        SetAction(Button::DOWN,Action{[this]{if(Activo())Mover(true);}});
        SetAction(Button::LEFT,Action{[this]{if(Activo())for(size_t k=0;k<Filas;++k)Mover(false);}});
        SetAction(Button::RIGHT,Action{[this]{if(Activo())for(size_t k=0;k<Filas;++k)Mover(true);}});
        SetAction(Button::L,Action{[this]{if(!Activo())return;orden=(orden+2)%3;if(orden==1&&!registro_ok)orden=0;Armar();}});
        SetAction(Button::R,Action{[this]{if(!Activo())return;orden=(orden+1)%3;if(orden==1&&!registro_ok)orden=2;Armar();}});
    }
    ~ElegirMover() override{for(auto& [id,img]:imagenes)if(img>0)nvgDeleteImage(App::GetVg(),img);}
    const char* GetShortTitle() const override{return TR("Elegir qué mover");}
    void Update(Controller* c,TouchInfo* touch) override{
        if(!Activo())return;
        MenuBase::Update(c,touch);
        if(!Activo())return;
        desliz.tocar(*touch,touch->initial.y>=190&&touch->initial.y<584);
        if(touch->is_clicked){
            if(touch->in_range({54,588,470,48})){Confirmar();return;}
            const float pos=desliz.limitada(),ty=float(touch->cur.y);
            if(ty>=196&&ty<580){
                const size_t k=size_t((ty-196+pos)/64);
                if(k<items.size()&&items[k].fila>=0&&ty<=196+k*64-pos+58){if(sel==k)Marcar();else sel=k;}
            }
        }
        // Mientras el dedo arrastra o la lista sigue de largo, lo elegido es lo que se ve.
        if(!desliz.libre()&&!items.empty()){
            const float pos=desliz.limitada();
            const size_t primero=size_t(std::ceil(pos/64)),ultimo=size_t(std::max(0.f,(pos+Alto-58)/64));
            size_t k=std::clamp(sel,primero,std::max(primero,ultimo));
            while(k<items.size()&&items[k].fila<0)++k;
            if(k<items.size()&&k<=ultimo)sel=k;
        }
    }
    void Draw(NVGcontext* vg,Theme* theme) override{
        MenuBase::Draw(vg,theme);
        const auto fg=violet::Text(),muted=violet::Lilac(),acento=violet::Accent();
        // Título, cuántos hay y los órdenes como pestañas (L/R).
        violet::TitleText(vg,54,114,30,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,fg,TR("Elegir qué mover"));
        {u64 total=0;for(const auto& f:datos)total+=f.bytes;
         char t[80];std::snprintf(t,sizeof(t),TR("%zu %s en la SD  ·  %.0f GB"),datos.size(),datos.size()==1?TR("juego"):TR("juegos"),double(total)/GB);
         gfx::drawText(vg,54+violet::TitleWidth(vg,30,TR("ELEGIR QUÉ MOVER"))+18,121,17,muted,t);}
        {
            const char* nombres[]={TR("Más pesados"),TR("Menos usados"),TR("Propuestos")};
            float anchos[3];float total=0;
            nvgFontSize(vg,16);
            for(int k=0;k<3;++k){float bb[4]{};nvgTextBounds(vg,0,0,nombres[k],nullptr,bb);anchos[k]=bb[2]-bb[0]+26;total+=anchos[k]+8;}
            float x=1226-26-total-26;
            gfx::drawText(vg,x,121,15,muted,gfx::getButton(Button::L));x+=26;
            for(int k=0;k<3;++k){
                const bool on=k==orden,apagado=k==1&&!registro_ok;
                nvgBeginPath(vg);nvgRoundedRect(vg,x,113,anchos[k],32,16);
                if(on){nvgFillColor(vg,acento);nvgFill(vg);}else{nvgStrokeColor(vg,violet::Line());nvgStrokeWidth(vg,1);nvgStroke(vg);}
                gfx::drawText(vg,x+anchos[k]/2,129,16,on?violet::OnAccent():apagado?violet::Line():muted,nombres[k],NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
                x+=anchos[k]+8;
            }
            gfx::drawText(vg,x+4,121,15,muted,gfx::getButton(Button::R));
        }
        // Barra: lo marcado contra lo que cabe en el USB.
        const u64 m=Marcado();const double cabe=Cabe();
        {
            char izq[120];std::snprintf(izq,sizeof(izq),TR("%.1f GB marcados de %.1f GB que caben en el USB"),double(m)/GB,cabe/GB);
            char der[48];std::snprintf(der,sizeof(der),TR("quedan %.1f GB"),std::max(0.0,cabe-double(m))/GB);
            float bb[4]{};nvgFontSize(vg,16);nvgTextBounds(vg,0,0,izq,nullptr,bb);const float wi=bb[2]-bb[0];
            nvgTextBounds(vg,0,0,der,nullptr,bb);const float wd=bb[2]-bb[0];
            gfx::drawText(vg,54,170,16,fg,izq,NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);
            gfx::drawText(vg,1226,170,16,muted,der,NVG_ALIGN_RIGHT|NVG_ALIGN_MIDDLE);
            const float bx=54+wi+18,bw=1226-wd-18-bx;
            if(bw>40){
                gfx::drawRect(vg,bx,163,bw,14,violet::Track(),7);
                const float p=cabe>0?float(std::min(1.0,double(m)/cabe)):0.f;
                if(p>0)gfx::drawRect(vg,bx,163,std::max(14.f,bw*p),14,acento,7);
            }
        }
        // Lista: casilla, ícono, nombre, hace cuánto, peso con barrita.
        const double queda=std::max(0.0,cabe-double(m));
        desliz.paso(float(items.size())*64-6-Alto,float(sel)*64,float(sel)*64+58,Alto);
        const float pos=desliz.pos;
        nvgSave(vg);nvgIntersectScissor(vg,0,186,1280,398);
        for(size_t k=size_t(std::max(0.f,std::floor(pos/64)));k<items.size();++k){
            const float y=196+float(k)*64-pos;
            if(y>584)break;
            if(items[k].fila<0){
                gfx::drawText(vg,62,y+40,15,muted,items[k].grupo.c_str(),NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);
                continue;
            }
            const int i=items[k].fila;const auto& f=datos[i];
            const bool on=marcado[i];
            const bool no_cabe=!on&&f.movible&&double(f.bytes)>queda;
            nvgSave(vg);if(no_cabe)nvgGlobalAlpha(vg,0.45f);
            violet::Card(vg,{54,y,1172,58},k==sel,true);
            if(f.movible){
                const float cx=72,cy=y+16;
                nvgBeginPath(vg);nvgRoundedRect(vg,cx,cy,26,26,6);
                if(on){nvgFillColor(vg,acento);nvgFill(vg);
                    nvgBeginPath(vg);nvgMoveTo(vg,cx+6,cy+13.5f);nvgLineTo(vg,cx+11,cy+18.5f);nvgLineTo(vg,cx+20,cy+8);
                    nvgStrokeColor(vg,violet::OnAccent());nvgStrokeWidth(vg,3);nvgLineCap(vg,NVG_ROUND);nvgLineJoin(vg,NVG_ROUND);nvgStroke(vg);}
                else{nvgStrokeColor(vg,muted);nvgStrokeWidth(vg,2);nvgStroke(vg);}
            }else{
                // No se puede marcar (abierto ahora o port que se queda en la SD): casilla
                // apagada con una raya; el motivo va en la línea de abajo del nombre.
                const float cx=72,cy=y+16;auto tenue=muted;tenue.a*=0.5f;
                nvgBeginPath(vg);nvgRoundedRect(vg,cx,cy,26,26,6);nvgStrokeColor(vg,tenue);nvgStrokeWidth(vg,2);nvgStroke(vg);
                nvgBeginPath(vg);nvgMoveTo(vg,cx+8,cy+13);nvgLineTo(vg,cx+18,cy+13);nvgStrokeColor(vg,tenue);nvgStrokeWidth(vg,2.5f);nvgLineCap(vg,NVG_ROUND);nvgStroke(vg);
            }
            const int img=Icono(vg,f.id);
            gfx::drawImage(vg,114,y+6,46,46,img>0?img:App::GetDefaultImage(),7);
            nvgSave(vg);nvgIntersectScissor(vg,172,y,560,58);
            gfx::drawText(vg,172,y+(f.motivo.empty()&&!f.propuesto?29:20),20,fg,f.nombre.c_str(),NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);
            const std::string sub=!f.movible?f.motivo:f.propuesto?TR("Propuesto"):"";
            if(!sub.empty())gfx::drawText(vg,172,y+42,14,muted,sub.c_str(),NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);
            nvgRestore(vg);
            const auto hace=Hace(f);
            if(!hace.empty()){
                const u32 d=f.minutos/(60*24);
                gfx::drawText(vg,760,y+29,16,d>=14?violet::AccentStrong():violet::Lilac(),hace.c_str(),NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);
            }
            char sz[32];std::snprintf(sz,sizeof(sz),"%.1f GB",double(f.bytes)/GB);
            gfx::drawText(vg,1206,y+22,18,fg,sz,NVG_ALIGN_RIGHT|NVG_ALIGN_MIDDLE);
            gfx::drawRect(vg,1016,y+38,190,6,violet::Track(),3);
            gfx::drawRect(vg,1016,y+38,std::max(6.f,190.f*float(double(f.bytes)/double(mayor))),6,on?acento:violet::Line(),3);
            nvgRestore(vg);
        }
        nvgRestore(vg);
        if(items.empty())gfx::drawText(vg,640,380,22,muted,TR("No hay juegos en la SD para mover"),NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
        // Botón principal abajo a la izquierda y, a su lado, el aviso del último lote.
        const size_t n=CuantosMarcados();
        char b[96];
        if(n)std::snprintf(b,sizeof(b),TR("%s  Mover %zu %s  ·  %.1f GB"),gfx::getButton(Button::X),n,n==1?TR("juego"):TR("juegos"),double(m)/GB);
        else std::snprintf(b,sizeof(b),TR("%s  Mover"),gfx::getButton(Button::X));
        nexusdialog::Button(vg,{54,588,470,48},b,n>0);
        if(!aviso.empty()&&armGetSystemTick()<aviso_hasta){
            nvgSave(vg);nvgIntersectScissor(vg,544,588,682,48);
            gfx::drawText(vg,560,612,16,violet::Gold(),aviso.c_str(),NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);
            nvgRestore(vg);
        }
    }
};
void DisplayLiberarSd(std::vector<FilaLiberar> filas,s64 sd_libre,u64 usb_libre,bool registro_ok,int orden,
    std::function<void(std::vector<u64>,std::vector<u64>)> mover){
    App::Push<ElegirMover>(std::move(filas),sd_libre,usb_libre,registro_ok,orden,std::move(mover));
}
// Nexus Bacán: «Llevar el USB a otra consola», directo desde Ayuda y opciones.
void DisplayUsbPrepare(){
    StopUsbLibraryStartupCheck();
    if(App::IsApplet()){App::Push<ui::OptionBox>("Open the Nexus Manager HOME app, or hold R while starting a game for full-memory mode, then scan USB again.","Back",[](auto){});return;}
    ScanAndPreview(true);
}
}

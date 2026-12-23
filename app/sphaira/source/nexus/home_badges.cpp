// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef NEXUS_BADGE_HELPER
#include "adapter.hpp"
#else
#include "nexus/home_badges.hpp"
#include "yati/nx/ns.hpp"
#include "nexus/manager.hpp"
#include "nexus/bootstrap.h"
#include "image.hpp"
#include "nexus_insignia.hpp"
#endif
#include "nexus/badge_format.hpp"
#include "nexus/badge_pixels.hpp"
#include <cstdio>
#include <string_view>
#include <cctype>
#include <sys/stat.h>
#include <dirent.h>
#include <cstring>
#include <memory>

namespace sphaira::nexusapp {
namespace {
#ifdef NEXUS_BADGE_HELPER
inline void BadgeLog(const char*,Result,u64){}
#else
inline void BadgeLog(const char* phase,Result rc,u64 value){nexus::Log(phase,rc,value);}
#endif
constexpr Result Invalid=nexus::Invalid;
struct NativePath {char value[FS_MAX_PATH]{};explicit NativePath(const char* p){snprintf(value,sizeof(value),"%s",p);}};
struct Sd {
    FsFileSystem fs{};
    ~Sd(){if(serviceIsActive(&fs.s))fsFsClose(&fs);}
    Result Open(){
#ifndef NEXUS_BADGE_HELPER
        // Do not put the cache in the USB-backed virtual sdmc of another NRO.
        if(!nexusHasSdBootstrap(envGetLoaderInfo(),envGetLoaderInfoSize())){
            nexus::Client c;NexusVsdStatus s{};R_TRY(c.VirtualSdStatus(s));
            R_UNLESS(!(s.flags&(NEXUS_VSD_ACTIVE|NEXUS_VSD_ARMED)),Invalid);
        }
#endif
        R_TRY(fsOpenSdCardFileSystem(&fs));
        const NativePath directory(nexus_badge::Directory);
        auto rc=fsFsCreateDirectory(&fs,directory.value);
        if(R_FAILED(rc)) {FsDirEntryType type{};R_TRY(Entry(nexus_badge::Directory,type));R_UNLESS(type==FsDirEntryType_Dir,Invalid);}
        R_SUCCEED();
    }
    Result Entry(const char* p,FsDirEntryType& type){const NativePath path(p);return fsFsGetEntryType(&fs,path.value,&type);}
    Result ReadOpen(const char* p,FsFile& f){const NativePath path(p);return fsFsOpenFile(&fs,path.value,FsOpenMode_Read,&f);}
    Result Remove(const char* p){
        const NativePath path(p);auto rc=fsFsDeleteFile(&fs,path.value);
        return rc==MAKERESULT(2,1)?0:rc; // PathNotFound only, not every error.
    }
    Result WriteNew(const char* p,const void* bytes,size_t size){
        const NativePath path(p);R_TRY(fsFsCreateFile(&fs,path.value,size,0));FsFile f{};
        R_TRY(fsFsOpenFile(&fs,path.value,FsOpenMode_Write,&f));
        const auto rc=fsFileWrite(&f,0,bytes,size,FsWriteOption_Flush);fsFileClose(&f);return rc;
    }
    Result Publish(const char* p,const std::vector<u8>& bytes){
        u64 pid{};R_TRY(svcGetProcessId(&pid,CUR_PROCESS_HANDLE));
        char temp[160];snprintf(temp,sizeof(temp),"%s.%llx.%llx.tmp",p,
            static_cast<unsigned long long>(pid),static_cast<unsigned long long>(armGetSystemTick()));
        R_TRY(Remove(temp));R_TRY(WriteNew(temp,bytes.data(),bytes.size()));
        // Re-open and verify before publishing. A missing cache is harmless;
        // no partially written file is ever served as a HOME icon.
        FsFile f{};R_TRY(ReadOpen(temp,f));
        std::vector<u8> check(bytes.size());u64 got{};
        auto rc=fsFileRead(&f,0,check.data(),check.size(),FsReadOption_None,&got);fsFileClose(&f);
        R_TRY(rc);R_UNLESS(got==bytes.size() && check==bytes,Invalid);
        const NativePath from(temp),to(p);
        R_TRY(Remove(p));R_TRY(fsFsRenameFile(&fs,from.value,to.value));return fsFsCommit(&fs);
    }
};
// Nexus Bacán: icono propio de IconGrabber (el mismo archivo que usaba
// sys-icon). Nexus lo pone en el HOME en lugar del original, así que la
// insignia se arma sobre él. Mismas condiciones que en ams_mitm
// (ns_usb_badge.cpp): JPEG con SOI/EOI y como mucho MaxJpeg bytes.
bool CustomIcon(Sd& sd,u64 id,unsigned variant,std::vector<u8>& out){
    out.clear();char path[96];
    snprintf(path,sizeof(path),"/atmosphere/contents/%016llX/icon%s.jpg",static_cast<unsigned long long>(id),variant?"174":"");
    FsFile f{};if(R_FAILED(sd.ReadOpen(path,f)))return false;
    s64 size{};u64 got{};bool ok=R_SUCCEEDED(fsFileGetSize(&f,&size)) && size>=4 && static_cast<u64>(size)<=nexus_badge::MaxJpeg;
    if(ok){out.resize(size);ok=R_SUCCEEDED(fsFileRead(&f,0,out.data(),out.size(),FsReadOption_None,&got)) && got==out.size();}
    fsFileClose(&f);
    ok=ok && out[0]==0xff && out[1]==0xd8 && out[out.size()-2]==0xff && out[out.size()-1]==0xd9;
    if(!ok)out.clear();
    return ok;
}
void Path(char* out,size_t size,u64 id,unsigned variant){snprintf(out,size,"%s/%016llx-%u.ubg",nexus_badge::Directory,static_cast<unsigned long long>(id),variant);}
// «solo_almacenamiento»: se lee del juego mismo, sin conformarse con la copia de la consola.
Result Original(u64 id,unsigned variant,NsApplicationControlData& data,u32& actual,bool solo_almacenamiento=false,u32* flags=nullptr){
    actual=0;
    if(hosversionAtLeast(21,0,0)){
        Service s{};R_TRY(nsGetReadOnlyApplicationControlDataInterface(&s));
        struct {u8 source,flag,pad[6];u64 id;} in{static_cast<u8>(solo_almacenamiento?NsApplicationControlSource_StorageOnly:NsApplicationControlSource_Storage),static_cast<u8>(variant),{},id};
        struct {u32 flags[2],size;} out{};
        const auto rc=serviceDispatchInOut(&s,19,in,out,
            .buffer_attrs={SfBufferAttr_HipcMapAlias|SfBufferAttr_Out},.buffers={{&data,sizeof(data)}});
        serviceClose(&s);if(R_SUCCEEDED(rc)){actual=out.size;if(flags){flags[0]=out.flags[0];flags[1]=out.flags[1];}return 0;}
        // Fail closed for modern requests. Do not use an unrelated language/
        // resolution variant or change any application control cache.
        return rc;
    }
    R_UNLESS(variant==0,Invalid);u64 size{};
    R_TRY(nsGetApplicationControlData(solo_almacenamiento?NsApplicationControlSource_StorageOnly:NsApplicationControlSource_Storage,id,&data,sizeof(data),&size));
    R_UNLESS(size<=UINT32_MAX,Invalid);actual=size;R_SUCCEED();
}
// Best-effort native notification, only after a cache change. Some HOME
// versions keep an additional in-memory image until the next normal refresh.
void RefreshHome(u64 id){
    // Si el juego no se puede leer ahora (está en otro USB, archivado), su nombre
    // e ícono solo viven en la copia de la consola: borrarla lo deja en blanco.
    {
        auto data=std::make_unique<NsApplicationControlData>();u32 actual{};
        if(R_FAILED(Original(id,0,*data,actual,true)) || actual<nexus_badge::NacpSize){BadgeLog("home-refresh-skipped",0,id);return;}
    }
    const auto invalidar=[id]{
        Service service{};if(R_SUCCEEDED(nsGetApplicationManagerInterface(&service))){
            (void)serviceDispatchIn(&service,404,id);serviceClose(&service);
        }
    };
#ifndef NEXUS_BADGE_HELPER
    // Igual que IconGrabber 3.1: 404 → republicar el registro → 404. Sin el
    // primer 404, el HOME recarga desde su caché y sigue mostrando el ícono viejo.
    invalidar();
    // Nexus Bacán: en 23.5 el HOME no vuelve a pedir el icono solo con 404
    // (InvalidateApplicationControlCache). Se vuelve a publicar el registro del
    // juego tal cual (mismos contenidos, mismo último evento) y el HOME lo recarga.
    {
        std::vector<ncm::ContentStorageRecord> records;
        u8 evento=ns::ApplicationRecordType_Installed;
        NsApplicationRecord page[64]{};s32 offset=0,count=0;bool found=false;
        do{
            if(R_FAILED(nsListApplicationRecord(page,64,offset,&count)))break;
            for(s32 i=0;i<count;++i)if(page[i].application_id==id){evento=page[i].last_event;found=true;break;}
            offset+=count;
        }while(!found && count==64 && offset<16384);
        if(found && R_SUCCEEDED(ns::GetApplicationRecords(id,records)) && !records.empty())
            (void)ns::PushApplicationRecordWithType(id,records.data(),records.size(),evento);
    }
#endif
    invalidar();
}
Result VerifyControl(u64 id){
    auto data=std::make_unique<NsApplicationControlData>();
    for(unsigned variant=0;variant<(hosversionAtLeast(21,0,0)?2u:1u);++variant){
        u32 actual{};R_TRY(Original(id,variant,*data,actual));
        R_UNLESS(nexus_badge::Fits(actual,sizeof(*data),4),Invalid);
        const auto icon_size=actual-nexus_badge::NacpSize;
        // Accept the same source image formats as the existing badge path;
        // the strict baseline-JPEG check is for our generated cache only.
        const auto decoded=ImageLoadIcon({data->icon,icon_size});
        R_UNLESS(!decoded.data.empty(),Invalid);
    }
    return 0;
}
}
namespace {
void RutaCopia(char* out,size_t size,u64 id,unsigned variant){snprintf(out,size,"%s/%016llx-%u.ctl",nexus_badge::ControlDirectory,static_cast<unsigned long long>(id),variant);}
// Guarda en la SD el nombre y el ícono de un juego del USB. Nexus (ns_mitm) se
// los da al HOME cuando el disco no está. Solo escribe si cambió.
Result GuardarCopia(Sd& sd,u64 id){
    const NativePath directory(nexus_badge::ControlDirectory);(void)fsFsCreateDirectory(&sd.fs,directory.value);
    auto data=std::make_unique<NsApplicationControlData>();
    for(unsigned variant=0;variant<(hosversionAtLeast(21,0,0)?2u:1u);++variant){
        nexus_badge::ControlHeader h{};u32 actual{};
        R_TRY(Original(id,variant,*data,actual,false,h.flags));
        R_UNLESS(nexus_badge::Fits(actual,sizeof(*data),4) && actual<=nexus_badge::NacpSize+nexus_badge::MaxJpeg,Invalid);
        memcpy(h.magic,"NXUCTL1",8);h.version=1;h.header_size=sizeof(h);h.title=id;h.size=actual;h.variant=variant;
        sha256CalculateHash(h.hash,data.get(),actual);
        char path[96];RutaCopia(path,sizeof(path),id,variant);
        FsFile old{};
        if(R_SUCCEEDED(sd.ReadOpen(path,old))){
            nexus_badge::ControlHeader previous{};u64 got{};s64 file_size{};
            const bool same=R_SUCCEEDED(fsFileGetSize(&old,&file_size)) && file_size>=0 &&
                R_SUCCEEDED(fsFileRead(&old,0,&previous,sizeof(previous),FsReadOption_None,&got)) && got==sizeof(previous) &&
                static_cast<size_t>(file_size)==sizeof(h)+actual && !memcmp(&previous,&h,sizeof(h));
            fsFileClose(&old);if(same)continue;
        }
        std::vector<u8> bytes(sizeof(h)+actual);memcpy(bytes.data(),&h,sizeof(h));memcpy(bytes.data()+sizeof(h),data.get(),actual);
        R_TRY(sd.Publish(path,bytes));BadgeLog(variant?"home-name-saved-174":"home-name-saved",0,id);
    }
    return 0;
}
void BorrarCopia(Sd& sd,u64 id){
    char path[96];for(unsigned v=0;v<2;++v){RutaCopia(path,sizeof(path),id,v);(void)sd.Remove(path);}
}
}
bool IconoGuardado(u64 id,std::vector<u8>& jpeg){
    jpeg.clear();if(!nexus_badge::Title(id))return false;
    Sd sd;if(R_FAILED(sd.Open()))return false;
    const auto leer=[&](const char* path,auto& cabecera,size_t salto,const auto& tam)->bool{
        FsFile f{};if(R_FAILED(sd.ReadOpen(path,f)))return false;
        ON_SCOPE_EXIT(fsFileClose(&f));
        s64 total{};u64 got{};
        if(R_FAILED(fsFileGetSize(&f,&total))||total<=0||R_FAILED(fsFileRead(&f,0,&cabecera,sizeof(cabecera),FsReadOption_None,&got))||got!=sizeof(cabecera))return false;
        const size_t n=tam(static_cast<size_t>(total));if(!n)return false;
        jpeg.resize(n);
        if(R_FAILED(fsFileRead(&f,sizeof(cabecera)+salto,jpeg.data(),n,FsReadOption_None,&got))||got!=n){jpeg.clear();return false;}
        return true;
    };
    char path[96];
    // La copia del original; si no hay, la que ya se dibujó para el HOME (lleva la insignia).
    nexus_badge::ControlHeader c{};RutaCopia(path,sizeof(path),id,0);
    if(leer(path,c,nexus_badge::NacpSize,[&](size_t t)->size_t{return nexus_badge::ValidControl(c,id,0,t)?c.size-nexus_badge::NacpSize:0;}))return true;
    nexus_badge::Header h{};Path(path,sizeof(path),id,0);
    return leer(path,h,0,[&](size_t t)->size_t{return nexus_badge::Valid(h,id,t)?h.jpeg_size:0;});
}
Result EnableHomeBadges(bool enable){
    Sd sd;R_TRY(sd.Open());constexpr char path[]="/atmosphere/usb_badges/disabled";
    if(enable){R_TRY(sd.Remove(path));}
    else {FsDirEntryType type{};if(R_FAILED(sd.Entry(path,type)))R_TRY(sd.WriteNew(path,"B2",2));}
    return fsFsCommit(&sd.fs);
}
#ifndef NEXUS_BADGE_HELPER
namespace {
// Cada ícono guardado anota aparte con qué estilo de insignia se pintó (diseño y
// colores del tema): /config/nexusmanager/insignias/<id>-<variante>.txt. Si el
// estilo de ahora es otro, se repinta aunque el juego no haya cambiado.
void RutaEstilo(char* out,size_t size,u64 id,unsigned variant){
    snprintf(out,size,"sdmc:/config/nexusmanager/insignias/%016llx-%u.txt",static_cast<unsigned long long>(id),variant);
}
bool EstiloEs(u64 id,unsigned variant,std::uint32_t esperado){
    char ruta[96];RutaEstilo(ruta,sizeof(ruta),id,variant);
    unsigned v=0;bool ok=false;
    if(FILE* f=std::fopen(ruta,"r")){ok=std::fscanf(f,"%u",&v)==1;std::fclose(f);}
    return ok && v==esperado;
}
bool EstiloAlDia(u64 id,unsigned variant){return EstiloEs(id,variant,sphaira::insignia::Estilo());}
void AnotarEstilo(u64 id,unsigned variant,std::uint32_t estilo){
    mkdir("sdmc:/config/nexusmanager/insignias",0777);
    char ruta[96];RutaEstilo(ruta,sizeof(ruta),id,variant);
    if(FILE* f=std::fopen(ruta,"w")){std::fprintf(f,"%u\n",unsigned(estilo));std::fclose(f);}
}
}
#else
static bool EstiloAlDia(u64,unsigned){return true;}
static void AnotarEstilo(u64,unsigned,std::uint32_t){}
#endif
#ifndef NEXUS_BADGE_HELPER
namespace {
// El acceso de Nexus Bacán en el HOME (el que abre nexusmanager/NexusManager.nro).
bool EsNexusBacan(const Game& game){
    std::string r=game.forwarder_path;for(auto& ch:r)ch=std::tolower(static_cast<unsigned char>(ch));
    constexpr std::string_view fin="nexusmanager/nexusmanager.nro";
    return r.size()>=fin.size() && r.compare(r.size()-fin.size(),fin.size(),fin)==0;
}
// Con la app abierta, la fila de inicio del HOME no recarga su propio ícono:
// se deja una marca y nuestro Atmosphère (ns_mitm) le avisa al HOME cuando se cierra.
void MarcarIconoParaElHome(u64 id){
    if(FILE* f=std::fopen("sdmc:/atmosphere/usb_badges/refrescar-home.txt","w")){std::fprintf(f,"%016llx\n",static_cast<unsigned long long>(id));std::fclose(f);}
}
// Su ícono con la U en el color elegido; sin color elegido, el original.
Result IconoApp(u64 id){
    Sd sd;R_TRY(sd.Open());
    char path[96];std::uint32_t rgb=0;
    if(!sphaira::insignia::ColorAppActivo(&rgb)){
        bool removed=false;
        for(unsigned v=0;v<2;++v){Path(path,sizeof(path),id,v);
            FsDirEntryType entry{};if(R_SUCCEEDED(sd.Entry(path,entry)))removed=true;
            R_TRY(sd.Remove(path));}
        R_TRY(fsFsCommit(&sd.fs));if(removed){RefreshHome(id);MarcarIconoParaElHome(id);}return 0;
    }
    R_TRY(VerifyControl(id));
    const std::uint32_t estilo=0x5A000000u^rgb;
    auto data=std::make_unique<NsApplicationControlData>();
    Result first_error{};bool changed=false;
    for(unsigned variant=0;variant<(hosversionAtLeast(21,0,0)?2u:1u);++variant){
        const auto result=[&]() -> Result {
            u32 actual{};R_TRY(Original(id,variant,*data,actual));
            R_UNLESS(nexus_badge::Fits(actual,sizeof(*data),4),Invalid);
            const size_t original_size=actual-nexus_badge::NacpSize;
            const unsigned dimension=variant?174:256;
            nexus_badge::Header h{};memcpy(h.magic,"NXUBDG1",8);h.version=1;h.header_size=sizeof(h);
            h.title=id;h.original_size=original_size;h.dimension=dimension;h.flags=2;
            sha256CalculateHash(h.original_hash,data->icon,original_size);
            Path(path,sizeof(path),id,variant);
            FsFile old{};
            if(R_SUCCEEDED(sd.ReadOpen(path,old))){
                nexus_badge::Header previous{};u64 got{};s64 file_size{};
                const bool same=R_SUCCEEDED(fsFileGetSize(&old,&file_size)) && file_size>=0 &&
                    R_SUCCEEDED(fsFileRead(&old,0,&previous,sizeof(previous),FsReadOption_None,&got)) && got==sizeof(previous) &&
                    nexus_badge::Valid(previous,id,file_size) && previous.dimension==dimension &&
                    !memcmp(previous.original_hash,h.original_hash,32);
                fsFileClose(&old);
                if(same && EstiloEs(id,variant,estilo))return 0;
            }
            auto image=ImageLoadIcon({data->icon,original_size});
            R_UNLESS(!image.data.empty(),Invalid);
            if(image.w!=static_cast<int>(dimension) || image.h!=static_cast<int>(dimension))image=ImageResize(image.data,image.w,image.h,dimension,dimension);
            sphaira::insignia::RecolorearIconoApp(image.data.data(),image.data.size(),rgb);
            auto jpeg=ImageConvertToJpg(image.data,dimension,dimension);
            R_UNLESS(jpeg.data.size()<=nexus_badge::MaxJpeg && nexus_badge::Jpeg(jpeg.data.data(),jpeg.data.size(),dimension),Invalid);
            h.jpeg_size=jpeg.data.size();sha256CalculateHash(h.jpeg_hash,jpeg.data.data(),jpeg.data.size());
            std::vector<u8> cache(sizeof(h)+jpeg.data.size());memcpy(cache.data(),&h,sizeof(h));memcpy(cache.data()+sizeof(h),jpeg.data.data(),jpeg.data.size());
            R_TRY(sd.Publish(path,cache));changed=true;AnotarEstilo(id,variant,estilo);return 0;
        }();
        if(R_FAILED(result) && !first_error)first_error=result;
    }
    if(changed){RefreshHome(id);MarcarIconoParaElHome(id);}
    return first_error;
}
}
#endif
Result UpdateHomeBadge(const Game& game){
#ifndef NEXUS_BADGE_HELPER
    if(EsNexusBacan(game) && nexus_badge::Title(game.id))return IconoApp(game.id);
#endif
    // Unknown/disconnected scans retain the last verified badge. NRO rows
    // have no HOME tile and do not get an invented title ID.
    if(!game.homebrew_path.empty() || !nexus_badge::Title(game.id) || game.badge_state<0)return 0;
    // Disabling cosmetic badges must not turn missing/corrupt original
    // control data into an apparent successful HOME refresh.
    if(game.badge_state>0)R_TRY(VerifyControl(game.id));
    Sd sd;R_TRY(sd.Open());
    if(game.badge_state==1){if(const auto rc=GuardarCopia(sd,game.id);R_FAILED(rc))BadgeLog("home-name-save",rc,game.id);}
    else if(game.badge_state==0)BorrarCopia(sd,game.id);
    FsDirEntryType type{};
    if(R_SUCCEEDED(sd.Entry("/atmosphere/usb_badges/disabled",type)))return 0;
    char path[96];
    if(game.badge_state==0){
        bool removed=false;
        for(unsigned v=0;v<2;++v){Path(path,sizeof(path),game.id,v);
            FsDirEntryType entry{};if(R_SUCCEEDED(sd.Entry(path,entry)))removed=true;
            R_TRY(sd.Remove(path));}
        R_TRY(fsFsCommit(&sd.fs));if(removed)RefreshHome(game.id);return 0;
    }
    auto data=std::make_unique<NsApplicationControlData>();
    Result first_error{};bool changed=false;
    for(unsigned variant=0;variant<(hosversionAtLeast(21,0,0)?2u:1u);++variant){
        const auto result=[&]() -> Result {
            u32 actual{};R_TRY(Original(game.id,variant,*data,actual));
            R_UNLESS(nexus_badge::Fits(actual,sizeof(*data),4),Invalid);
            std::vector<u8> custom;
            const bool has_custom=CustomIcon(sd,game.id,variant,custom);
            if(has_custom)BadgeLog(variant?"badge-custom-icon-174":"badge-custom-icon",static_cast<Result>(custom.size()),game.id);
            const u8* base=has_custom?custom.data():data->icon;
            const size_t original_size=has_custom?custom.size():actual-nexus_badge::NacpSize;
            const unsigned dimension=variant?174:256;
            nexus_badge::Header h{};memcpy(h.magic,"NXUBDG1",8);h.version=1;h.header_size=sizeof(h);
            h.title=game.id;h.original_size=original_size;h.dimension=dimension;
            h.flags=game.badge_state==2?2:3; // 1=B1 game, 2=USB homebrew, 3=B2 game
            sha256CalculateHash(h.original_hash,base,original_size);
            Path(path,sizeof(path),game.id,variant);
            // Do not decode/re-encode an unchanged, validated cache.
            FsFile old{};
            if(R_SUCCEEDED(sd.ReadOpen(path,old))){
                nexus_badge::Header previous{};u64 got{};s64 file_size{};
                const bool same=R_SUCCEEDED(fsFileGetSize(&old,&file_size)) && file_size>=0 &&
                    R_SUCCEEDED(fsFileRead(&old,0,&previous,sizeof(previous),FsReadOption_None,&got)) && got==sizeof(previous) &&
                    nexus_badge::Valid(previous,game.id,file_size) && previous.dimension==dimension && previous.flags==h.flags &&
                    previous.original_size==h.original_size && !memcmp(previous.original_hash,h.original_hash,32);
                // Verify cached payload too: a corrupt cache must be repairable.
                if(same){std::vector<u8> jpg(previous.jpeg_size);u8 hash[32];
                    const bool read=R_SUCCEEDED(fsFileRead(&old,sizeof(previous),jpg.data(),jpg.size(),FsReadOption_None,&got)) && got==jpg.size();
                    sha256CalculateHash(hash,jpg.data(),jpg.size());fsFileClose(&old);
                    if(read && !memcmp(hash,previous.jpeg_hash,32) && nexus_badge::Jpeg(jpg.data(),jpg.size(),dimension) && EstiloAlDia(game.id,variant))return 0;
                }else fsFileClose(&old);
            }
            // El estilo con que se pinta, tomado antes de pintar (si el tema cambia a medias, no se anota el nuevo).
#ifndef NEXUS_BADGE_HELPER
            const std::uint32_t estilo=sphaira::insignia::Estilo();
#else
            const std::uint32_t estilo=0;
#endif
            auto image=ImageLoadIcon({base,original_size});
            R_UNLESS(!image.data.empty(),Invalid);
            if(image.w!=static_cast<int>(dimension) || image.h!=static_cast<int>(dimension))image=ImageResize(image.data,image.w,image.h,dimension,dimension);
            #ifdef NEXUS_BADGE_HELPER
            R_UNLESS(nexus_badge::Overlay(image.data.data(),image.data.size(),dimension),Invalid);
#else
            R_UNLESS(sphaira::insignia::Aplicar(image.data.data(),image.data.size(),dimension),Invalid);
#endif
            auto jpeg=ImageConvertToJpg(image.data,dimension,dimension);
            R_UNLESS(jpeg.data.size()<=nexus_badge::MaxJpeg && nexus_badge::Jpeg(jpeg.data.data(),jpeg.data.size(),dimension),Invalid);
            h.jpeg_size=jpeg.data.size();sha256CalculateHash(h.jpeg_hash,jpeg.data.data(),jpeg.data.size());
            std::vector<u8> cache(sizeof(h)+jpeg.data.size());memcpy(cache.data(),&h,sizeof(h));memcpy(cache.data()+sizeof(h),jpeg.data.data(),jpeg.data.size());
            R_TRY(sd.Publish(path,cache));changed=true;AnotarEstilo(game.id,variant,estilo);BadgeLog(variant?"badge-published-174":"badge-published",0,game.id);return 0;
        }();
        if(R_FAILED(result) && !first_error)first_error=result;
    }
    if(changed)RefreshHome(game.id);
    return first_error;
}
#ifndef NEXUS_BADGE_HELPER
// Hace que el HOME vuelva a pedir el ícono de cada juego con insignia.
void AvisarAlHome(){
    if(DIR* d=opendir("sdmc:/atmosphere/usb_badges")){
        std::vector<u64> ids;
        while(auto* e=readdir(d)){
            unsigned long long id=0;unsigned v=0;
            if(std::sscanf(e->d_name,"%16llx-%u.ubg",&id,&v)==2 && v==0)ids.push_back(id);
        }
        closedir(d);
        for(const auto id:ids)if(R_SUCCEEDED(VerifyControl(id)))RefreshHome(id);   // salta los que no se pueden leer ahora
    }
}
// Repinta la insignia de los juegos que ya la tienen (los que hay en
// /atmosphere/usb_badges): al cambiar de tema, sin revisar toda la biblioteca.
Result RepintarInsignias(){
    std::vector<u64> ids;
    if(DIR* d=opendir("sdmc:/atmosphere/usb_badges")){
        while(auto* e=readdir(d)){
            unsigned long long id=0;unsigned v=0;
            if(std::sscanf(e->d_name,"%16llx-%u.ubg",&id,&v)==2 && v==0)ids.push_back(id);
        }
        closedir(d);
    }
    Result primero=0;
    for(const auto id:ids){const auto rc=RefreshHomeBadgeFor(id);if(R_FAILED(rc)&&!primero)primero=rc;}
    // Aunque la caché ya estuviera al día, el HOME puede seguir mostrando la
    // anterior (si una pasada se cortó antes de avisarle): se le avisa igual.
    AvisarAlHome();
    return primero;
}
#endif
#ifndef NEXUS_BADGE_HELPER
// Repinta el ícono de la app: el acceso desde el que se abrió (si es el de
// Nexus Bacán; si no, UpdateHomeBadge lo trata como un juego más).
Result RepintarIconoApp(){
    u64 propio=0;
    if(R_SUCCEEDED(svcGetInfo(&propio,InfoType_ProgramId,CUR_PROCESS_HANDLE,0)) && nexus_badge::Title(propio))
        return RefreshHomeBadgeFor(propio);
    return 0;
}
#endif
}

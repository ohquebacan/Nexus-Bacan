// SPDX-License-Identifier: GPL-2.0-only
#include <stratosphere.hpp>
#include "ns_am_mitm_service.hpp"
#include "badge_format.hpp"
#include "ns_handoff_trace.hpp"
#include "../amsmitm_fs_utils.hpp"

namespace ams::mitm::ns {
namespace {
    // One bounded scratch buffer; no JPEG codec, USB IPC, NCM scan or worker
    // wait in the HOME path. These files are already-rendered physical SD data.
    constinit os::SdkMutex g_badge_mutex;
    alignas(16) u8 g_badge_jpeg[nexus_badge::MaxJpeg];

    u32 Apply(ncm::ProgramId client,ncm::ProgramId id,const sf::OutBuffer &buffer,u32 actual,u8 variant) {
        if(client!=ncm::SystemAppletId::Qlaunch || !nexus_badge::Title(id.value) || variant>1 ||
            !nexus_badge::Fits(actual,buffer.GetSize(),4))return actual;
        std::unique_lock lock(g_badge_mutex,std::try_to_lock);
        if(!lock.owns_lock())return actual;
        char path[96];
        util::SNPrintf(path,sizeof(path),"/atmosphere/usb_badges/%016llx-%u.ubg",static_cast<unsigned long long>(id.value),variant);
        FsFile file{};
        if(R_FAILED(mitm::fs::OpenSdFile(&file,path,FsOpenMode_Read)))return actual;
        ON_SCOPE_EXIT {fsFileClose(&file);};
        if(mitm::fs::HasSdFile("/atmosphere/usb_badges/disabled"))return actual;
        s64 length{};u64 got{};nexus_badge::Header h{};
        if(R_FAILED(fsFileGetSize(&file,&length)) || length<static_cast<s64>(sizeof(h)) ||
            R_FAILED(fsFileRead(&file,0,&h,sizeof(h),FsReadOption_None,&got)) || got!=sizeof(h) ||
            !nexus_badge::Valid(h,id.value,static_cast<size_t>(length)) ||
            !nexus_badge::Fits(actual,buffer.GetSize(),h.jpeg_size) || h.original_size!=actual-nexus_badge::NacpSize ||
            h.dimension!=(variant?174u:256u))return actual;
        auto* icon=static_cast<u8*>(buffer.GetPointer())+nexus_badge::NacpSize;
        u8 digest[32];crypto::GenerateSha256Hash(digest,sizeof(digest),icon,h.original_size);
        if(std::memcmp(digest,h.original_hash,32)!=0)return actual;
        if(R_FAILED(fsFileRead(&file,sizeof(h),g_badge_jpeg,h.jpeg_size,FsReadOption_None,&got)) || got!=h.jpeg_size)return actual;
        crypto::GenerateSha256Hash(digest,sizeof(digest),g_badge_jpeg,h.jpeg_size);
        if(std::memcmp(digest,h.jpeg_hash,32)!=0 || !nexus_badge::Jpeg(g_badge_jpeg,h.jpeg_size,h.dimension))return actual;
        // Mutation starts only after every read/hash/bounds check succeeded.
        std::memcpy(icon,g_badge_jpeg,h.jpeg_size);
        if(h.jpeg_size<h.original_size)std::memset(icon+h.jpeg_size,0,h.original_size-h.jpeg_size);
        return nexus_badge::NacpSize+h.jpeg_size;
    }
    // sys-icon files (IconGrabber): /atmosphere/contents/<tid>/icon.jpg,
    // icon174.jpg and config.ini [override_nacp]. sys-icon cannot run with
    // Nexus because both need the single ns:am2 mitm slot, so Nexus applies
    // the same files here, with the same layout and limits as sys-icon 4.0.5.
    constexpr size_t NacpDisplayVersionOffset=0x3060, NacpTitlesDataFormatOffset=0x3215;
    constexpr size_t NacpLanguageEntrySize=0x300, NacpNameSize=0x200, NacpAuthorSize=0x100, NacpLanguageCount=16;

    bool ReadSdFile(const char* path,void* dst,size_t capacity,size_t* out) {
        FsFile file{};
        if(R_FAILED(mitm::fs::OpenSdFile(&file,path,FsOpenMode_Read)))return false;
        ON_SCOPE_EXIT {fsFileClose(&file);};
        s64 length{};u64 got{};
        if(R_FAILED(fsFileGetSize(&file,&length)) || length<=0 || static_cast<u64>(length)>capacity)return false;
        if(R_FAILED(fsFileRead(&file,0,dst,static_cast<u64>(length),FsReadOption_None,&got)) || got!=static_cast<u64>(length))return false;
        *out=got;return true;
    }

    void PatchNacp(u64 id,u8* nacp) {
        char path[96];char ini[1024];size_t n{};
        util::SNPrintf(path,sizeof(path),"/atmosphere/contents/%016llx/config.ini",static_cast<unsigned long long>(id));
        if(!ReadSdFile(path,ini,sizeof(ini)-1,&n))return;
        ini[n]=0;
        if(std::memcmp(ini,"[override_nacp]",15)!=0)return;
        const char* name=std::strstr(ini,"name=");
        const char* author=std::strstr(ini,"author=");
        if(name && author) {
            name+=5;author+=7;
            const size_t name_len=std::strcspn(name,"\r\n"), author_len=std::strcspn(author,"\r\n");
            if(name_len<=NacpNameSize && author_len<=NacpAuthorSize) {
                std::memset(nacp,0,NacpLanguageEntrySize*NacpLanguageCount);
                for(size_t i=0;i<NacpLanguageCount;++i) {
                    std::memcpy(nacp+i*NacpLanguageEntrySize,name,name_len);
                    std::memcpy(nacp+i*NacpLanguageEntrySize+NacpNameSize,author,author_len);
                }
                nacp[NacpTitlesDataFormatOffset]=0;
            }
        }
        if(const char* version=std::strstr(ini,"display_version=")) {
            version+=16;
            const size_t len=std::strcspn(version,"\r\n");
            if(len<=0x10) {
                std::memset(nacp+NacpDisplayVersionOffset,0,0x10);
                std::memcpy(nacp+NacpDisplayVersionOffset,version,len);
            }
        }
    }

    // Returns the new size and sets *icon_replaced when a custom icon was copied.
    u32 ApplySysIconFiles(ncm::ProgramId client,ncm::ProgramId id,const sf::OutBuffer &buffer,u32 actual,u8 variant,bool* icon_replaced) {
        *icon_replaced=false;
        if(client!=ncm::SystemAppletId::Qlaunch || !nexus_badge::Title(id.value) || variant>1 ||
            buffer.GetSize()<nexus_badge::NacpSize || actual<nexus_badge::NacpSize || actual>buffer.GetSize())return actual;
        std::scoped_lock lock(g_badge_mutex);
        auto* base=static_cast<u8*>(buffer.GetPointer());
        PatchNacp(id.value,base);
        char path[96];size_t n{};
        util::SNPrintf(path,sizeof(path),"/atmosphere/contents/%016llx/icon%s.jpg",static_cast<unsigned long long>(id.value),variant?"174":"");
        const size_t capacity=std::min(buffer.GetSize()-nexus_badge::NacpSize,sizeof(g_badge_jpeg));
        if(!ReadSdFile(path,g_badge_jpeg,capacity,&n) || n<4 ||
            g_badge_jpeg[0]!=0xff || g_badge_jpeg[1]!=0xd8 || g_badge_jpeg[n-2]!=0xff || g_badge_jpeg[n-1]!=0xd9)return actual;
        std::memcpy(base+nexus_badge::NacpSize,g_badge_jpeg,n);
        *icon_replaced=true;
        return static_cast<u32>(nexus_badge::NacpSize+n);
    }

    u32 ApplyAll(ncm::ProgramId client,ncm::ProgramId id,const sf::OutBuffer &buffer,u32 actual,u8 variant) {
        bool icon_replaced=false;
        const u32 size=ApplySysIconFiles(client,id,buffer,actual,variant,&icon_replaced);
        // The badge header carries the hash of the icon it was drawn on.
        // NexusManager draws it on the custom icon when there is one, so it
        // matches here; a badge drawn on another image is left out.
        AMS_UNUSED(icon_replaced);
        return Apply(client,id,buffer,size,variant);
    }

    // El juego está en un USB que no está puesto y la consola ya no tiene su nombre
    // ni su ícono: se usa la copia que guardó Nexus Manager. 0 = no hay copia.
    u32 Remembered(ncm::ProgramId client,ncm::ProgramId id,const sf::OutBuffer &buffer,u8 variant,u32* flags) {
        if(client!=ncm::SystemAppletId::Qlaunch || !nexus_badge::Title(id.value) || variant>1)return 0;
        char path[96];
        util::SNPrintf(path,sizeof(path),"%s/%016llx-%u.ctl",nexus_badge::ControlDirectory,static_cast<unsigned long long>(id.value),variant);
        std::scoped_lock lock(g_badge_mutex);
        FsFile file{};
        if(R_FAILED(mitm::fs::OpenSdFile(&file,path,FsOpenMode_Read)))return 0;
        ON_SCOPE_EXIT {fsFileClose(&file);};
        s64 length{};u64 got{};nexus_badge::ControlHeader h{};
        if(R_FAILED(fsFileGetSize(&file,&length)) || length<static_cast<s64>(sizeof(h)) ||
            R_FAILED(fsFileRead(&file,0,&h,sizeof(h),FsReadOption_None,&got)) || got!=sizeof(h) ||
            !nexus_badge::ValidControl(h,id.value,variant,static_cast<size_t>(length)) || h.size>buffer.GetSize())return 0;
        auto* base=static_cast<u8*>(buffer.GetPointer());
        for(u32 at=0;at<h.size;) {
            const u32 n=std::min<u32>(h.size-at,sizeof(g_badge_jpeg));
            if(R_FAILED(fsFileRead(&file,sizeof(h)+at,g_badge_jpeg,n,FsReadOption_None,&got)) || got!=n)return 0;
            std::memcpy(base+at,g_badge_jpeg,n);at+=n;
        }
        u8 digest[32];crypto::GenerateSha256Hash(digest,sizeof(digest),base,h.size);
        if(std::memcmp(digest,h.hash,sizeof(digest))!=0)return 0;
        if(flags){flags[0]=h.flags[0];flags[1]=h.flags[1];}
        return h.size;
    }

    struct Request {u8 source,flag,index,pad[5];u64 id;};
    static_assert(sizeof(Request)==16);
}
Result NsControlDataTraceMitmService::GetBadgeControlData(u8 source,ncm::ProgramId id,const sf::OutBuffer &buffer,sf::Out<u32> size) {
    const Request in{source,0,0,{},id.value};u32 out{};
    const auto call=handoff::Next();handoff::Record(call,id,0,0,"control-send");
    const Result rc=serviceDispatchInOut(m_forward_service.get(),0,in,out,
        .buffer_attrs={SfBufferAttr_HipcMapAlias|SfBufferAttr_Out},.buffers={{buffer.GetPointer(),buffer.GetSize()}});
    handoff::Record(call,id,0,0,"control-return",rc);
    if(R_FAILED(rc)) {
        out=Remembered(m_client_info.program_id,id,buffer,0,nullptr);
        if(!out)R_THROW(rc);
        handoff::Record(call,id,0,0,"control-remembered");
    }
    handoff::Record(call,id,0,0,"badge-begin");
    size.SetValue(ApplyAll(m_client_info.program_id,id,buffer,out,0));
    handoff::Record(call,id,0,0,"badge-end");R_SUCCEED();
}
Result NsControlDataTraceMitmService::GetBadgeControlData2(u8 source,u8 flag,u8 index,ncm::ProgramId id,const sf::OutBuffer &buffer,sf::Out<u64> reply) {
    const Request in{source,flag,index,{},id.value};u64 out{};
    const auto call=handoff::Next();handoff::Record(call,id,6,0,"control-send");
    const Result rc=serviceDispatchInOut(m_forward_service.get(),6,in,out,
        .buffer_attrs={SfBufferAttr_HipcMapAlias|SfBufferAttr_Out},.buffers={{buffer.GetPointer(),buffer.GetSize()}});
    handoff::Record(call,id,6,0,"control-return",rc);R_TRY(rc);
    handoff::Record(call,id,6,0,"badge-begin");
    // Keep all native lower-word flags. Only the documented upper size changes.
    const u32 size=index==0?Apply(m_client_info.program_id,id,buffer,out>>32,flag):static_cast<u32>(out>>32);
    reply.SetValue((out&0xffffffffULL)|(static_cast<u64>(size)<<32));
    handoff::Record(call,id,6,0,"badge-end");R_SUCCEED();
}
Result NsControlDataTraceMitmService::GetBadgeControlData3(u8 source,u8 flag,ncm::ProgramId id,const sf::OutBuffer &buffer,sf::Out<BadgeControlReply> reply) {
    const Request in{source,flag,0,{},id.value};BadgeControlReply out{};
    const auto call=handoff::Next();handoff::Record(call,id,19,0,"control-send");
    const Result rc=serviceDispatchInOut(m_forward_service.get(),19,in,out,
        .buffer_attrs={SfBufferAttr_HipcMapAlias|SfBufferAttr_Out},.buffers={{buffer.GetPointer(),buffer.GetSize()}});
    handoff::Record(call,id,19,0,"control-return",rc);
    if(R_FAILED(rc)) {
        out.size=Remembered(m_client_info.program_id,id,buffer,flag,out.flags);
        if(!out.size)R_THROW(rc);
        handoff::Record(call,id,19,0,"control-remembered");
    }
    handoff::Record(call,id,19,0,"badge-begin");
    out.size=ApplyAll(m_client_info.program_id,id,buffer,out.size,flag);
    reply.SetValue(out);handoff::Record(call,id,19,0,"badge-end");R_SUCCEED();
}
}

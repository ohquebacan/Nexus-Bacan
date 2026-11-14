// SPDX-License-Identifier: GPL-2.0-or-later
// Included in usbmitm_module.cpp's private namespace. The existing monitor is
// the only caller. Never run PM/NS/Loader IPC from the storage worker.
constexpr const char* EjectCommandPath="/logs/usb_eject_command.bin";
constexpr const char* EjectStatusPath="/logs/usb_eject_status.txt";
constexpr const char* EjectTempPath="/logs/usb_eject_status.txt.tmp";
// Nexus Bacán: why the last eject was refused, for the panel. One line:
// "reason=N program=XXXXXXXXXXXXXXXX pruned=N\n". Reasons: 0 none, 1 game open,
// 2 Album open, 3 game launched from USB, 4 USB port/NRO open, 5 busy right now,
// 6 storage refused (files still open).
constexpr const char* EjectBusyPath="/logs/usb_eject_busy.txt";
u64 g_eject_boot{},g_eject_ack{};
u32 g_eject_ack_result{};
// An eject asked from inside an app (OQB Updater) or with a game open waits
// here until that process closes, up to EjectWaitMs. The ack is published
// only when it is decided, so clients keep waiting instead of seeing "busy".
constexpr u64 EjectWaitMs=15000;
nexus_eject::Request g_eject_pending{};
u64 g_eject_pending_since{};
u32 g_eject_busy_reason{};u64 g_eject_busy_program{},g_eject_pruned_total{};
char g_eject_busy_written[512]{};
char g_eject_busy_holders[240]{};size_t g_eject_busy_holder_count{};
char g_eject_busy_layers[160]{};

bool UsbLaunchInUse() {
    // Do not use the diagnostic "last active title" atomic as ownership:
    // the disabled applet observer does not clear it on every close.
    std::unique_lock lock(g_process_content_mutex,std::try_to_lock);
    if(!lock.owns_lock()) return true;
    for(const auto& e:g_process_contents) if(e.pin_id && e.snapshot) return true;
    lock.unlock();
    VirtualSdDiagnostics vsd{};
    if(!GetVirtualSdDiagnostics(&vsd) || vsd.watched) return true;
    return false;
}

// Nexus Bacán: Loader releases a USB launch mark on UnpinProgram. If that
// message fails, Loader only retries on the next USB launch, and meanwhile the
// mark kept every eject "in use" with nothing open until a reboot. Before an
// eject decision, drop marks whose process pm no longer knows. Only an exact
// ProcessNotFound drops one; a live process or any other error keeps it.
size_t PruneExitedProcessContents() {
    u64 pids[0x40]{};size_t n=0;
    {
        std::scoped_lock lock(g_process_content_mutex);
        for(const auto& e:g_process_contents) if(e.pin_id && e.snapshot && e.process_id && n<0x40) pids[n++]=e.process_id;
    }
    size_t pruned=0;
    for(size_t i=0;i<n;++i) {
        u64 program{};
        if(::pminfoGetProgramId(&program,pids[i])!=MAKERESULT(15,1)) continue;
        std::scoped_lock lock(g_process_content_mutex);
        for(auto& e:g_process_contents) if(e.pin_id && e.process_id==pids[i]) {e={};++pruned;}
    }
    g_eject_pruned_total+=pruned;
    return pruned;
}

bool ApplicationOrAlbumInUse() {
    // Existing pm:dmnt client, queried only for a user eject request and with
    // no storage/FS/launch lock held. Unknown/failed queries refuse removal.
    u64 pid{};
    const auto app=::pmdmntGetApplicationProcessId(&pid);
    if(app!=MAKERESULT(15,1)) return true;
    const auto album=::pmdmntGetProcessId(&pid,ncm::SystemAppletId::PhotoViewer.value);
    return album!=MAKERESULT(15,1);
}

u32 EjectBusyReason(u64* program) {
    *program=0;
    {
        std::unique_lock lock(g_process_content_mutex,std::try_to_lock);
        if(!lock.owns_lock()) return 5;
        for(const auto& e:g_process_contents) if(e.pin_id && e.snapshot) {*program=e.snapshot->content.program_id;return 3;}
    }
    VirtualSdDiagnostics vsd{};
    if(!GetVirtualSdDiagnostics(&vsd) || vsd.watched) return 4;
    u64 pid{};
    if(::pmdmntGetApplicationProcessId(&pid)!=MAKERESULT(15,1)) {u64 p{};if(R_SUCCEEDED(::pminfoGetProgramId(&p,pid)))*program=p;return 1;}
    if(::pmdmntGetProcessId(&pid,ncm::SystemAppletId::PhotoViewer.value)!=MAKERESULT(15,1)) return 2;
    return 6;
}

void ApplyEjectCommandImpl();
void ApplyEjectCommand() {
    const u64 before=g_eject_ack;
    ApplyEjectCommandImpl();
    if(g_eject_ack==before) return;
    if(g_eject_ack_result==usb::ResultResourceBusy().GetValue()) {
        g_eject_busy_reason=EjectBusyReason(&g_eject_busy_program);
        g_eject_busy_holder_count=usb::storage::DescribeEjectLeases(g_eject_busy_holders,sizeof(g_eject_busy_holders));
        static_cast<void>(ams::mitm::fs::DescribeLayeredRomfsStorages(g_eject_busy_layers,sizeof(g_eject_busy_layers)));
    } else {g_eject_busy_reason=0;g_eject_busy_program=0;g_eject_busy_holder_count=0;g_eject_busy_holders[0]=0;g_eject_busy_layers[0]=0;}
}

void ApplyEjectCommandImpl() {
    const u64 now=os::GetSystemTick().ToTimeSpan().GetMilliSeconds();
    if(!g_eject_boot) {
        // A request left by a previous boot must never eject today's drive.
        static_cast<void>(mitm::fs::DeleteAtmosphereSdFile(EjectCommandPath));
        g_eject_boot=static_cast<u64>(::armGetSystemTick());
        if(!g_eject_boot) g_eject_boot=1;
        return;
    }
    if(g_eject_pending.nonce) {
        static_cast<void>(PruneExitedProcessContents());
        static_cast<void>(ams::mitm::fs::PurgeUnreferencedLayeredRomfsStorages());
        const bool launch=UsbLaunchInUse();
        if(launch || now-g_eject_pending_since>EjectWaitMs) {
            g_eject_ack=g_eject_pending.nonce;g_eject_ack_result=usb::ResultResourceBusy().GetValue();g_eject_pending={};
        } else if(!ApplicationOrAlbumInUse()) {
            g_eject_ack=g_eject_pending.nonce;
            g_eject_ack_result=g_storage_service.RequestEject(g_eject_pending.nonce,g_eject_pending.generation).GetValue();
            g_eject_pending={};
        }
    }
    FsFile file{};
    if(R_FAILED(mitm::fs::OpenAtmosphereSdFile(&file,EjectCommandPath,ams::fs::OpenMode_Read))) return;
    nexus_eject::Request request{};u64 read{};s64 size{};
    const Result size_rc=fsFileGetSize(&file,&size);
    const Result rc=fsFileRead(&file,0,&request,sizeof(request),FsReadOption_None,&read);
    fsFileClose(&file);
    const auto deleted=mitm::fs::DeleteAtmosphereSdFile(EjectCommandPath);
    if(R_FAILED(deleted) || R_FAILED(size_rc) || R_FAILED(rc) || size!=sizeof(request) || read!=sizeof(request)) return;
    if(!nexus_eject::Valid(request,g_eject_boot,now) || request.nonce==g_eject_ack || request.nonce==g_eject_pending.nonce) return;
    if(request.action==nexus_eject::Eject) {
        static_cast<void>(PruneExitedProcessContents());
        // A game with mods leaves its RomFS layer cached, with the USB file open.
        static_cast<void>(ams::mitm::fs::PurgeUnreferencedLayeredRomfsStorages());
    }
    if(request.action==nexus_eject::Eject && !UsbLaunchInUse() && ApplicationOrAlbumInUse()) {
        g_eject_pending=request;g_eject_pending_since=now;
        return;
    }
    g_eject_pending={};
    g_eject_ack=request.nonce;
    if(request.action==nexus_eject::Resume) {
        const auto snapshot=g_storage_service.GetEjectStatus();
        g_eject_ack_result=request.generation==snapshot.generation
            ? g_storage_service.ResumeAfterEject().GetValue() : usb::ResultMediaChanged().GetValue();
        return;
    }
    // The panel also refuses running application/Album processes. Backend
    // ownership checks independently protect USB launch/virtual-SD lifetimes.
    g_eject_ack_result=(UsbLaunchInUse() || ApplicationOrAlbumInUse()) ? usb::ResultResourceBusy().GetValue()
        : g_storage_service.RequestEject(request.nonce,request.generation).GetValue();
}

Result PublishEjectStatus() {
    if(!g_eject_boot) R_THROW(usb::ResultNotInitialized());
    const auto e=g_storage_service.GetEjectStatus();
    usb::storage::Status s{};R_TRY(g_storage_service.GetStatus(&s));
    const u64 now=os::GetSystemTick().ToTimeSpan().GetMilliSeconds();
    char text[512]{};
    const int n=util::SNPrintf(text,sizeof(text),"NXEJ1 %llu %llu %llu %llu %llu %u %u %u %u %u %u\n",
        static_cast<unsigned long long>(g_eject_boot),static_cast<unsigned long long>(now),
        static_cast<unsigned long long>(e.generation),static_cast<unsigned long long>(e.request),
        static_cast<unsigned long long>(g_eject_ack),g_eject_ack_result,static_cast<u32>(e.phase),
        static_cast<u32>(e.stage),e.result,e.handles,s.state==usb::storage::State::Ready?1u:0u);
    R_UNLESS(n>0 && static_cast<size_t>(n)<sizeof(text),usb::ResultInvalidParameter());
    static_cast<void>(mitm::fs::DeleteAtmosphereSdFile(EjectTempPath));
    R_TRY(mitm::fs::CreateAtmosphereSdFile(EjectTempPath,0,ams::fs::CreateOption_None));
    {
        FsFile f{};R_TRY(mitm::fs::OpenAtmosphereSdFile(&f,EjectTempPath,ams::fs::OpenMode_ReadWrite));
        ON_SCOPE_EXIT {fsFileClose(&f);};
        R_TRY(fsFileSetSize(&f,n));R_TRY(fsFileWrite(&f,0,text,n,FsWriteOption_Flush));
    }
    char from[ams::fs::EntryNameLengthMax+1]{},to[ams::fs::EntryNameLengthMax+1]{};
    util::SNPrintf(from,sizeof(from),"%s:/atmosphere%s",ams::fs::impl::SdCardFileSystemMountName,EjectTempPath);
    util::SNPrintf(to,sizeof(to),"%s:/atmosphere%s",ams::fs::impl::SdCardFileSystemMountName,EjectStatusPath);
    static_cast<void>(ams::fs::DeleteFile(to));
    R_TRY(ams::fs::RenameFile(from,to));
    // The busy reason changes only when an eject is decided: write it then.
    // holders= lists who holds each lease (file:/dir:/cfile:/vsdfile:/nro:/game:), comma separated.
    // layers= cached RomFS layers as program:references (games with mods).
    char busy[512]{};
    const int b=util::SNPrintf(busy,sizeof(busy),"reason=%u program=%016llX pruned=%llu holders=%u %s layers=%s\n",g_eject_busy_reason,
        static_cast<unsigned long long>(g_eject_busy_program),static_cast<unsigned long long>(g_eject_pruned_total),
        static_cast<unsigned>(g_eject_busy_holder_count),g_eject_busy_holders[0]?g_eject_busy_holders:"-",
        g_eject_busy_layers[0]?g_eject_busy_layers:"-");
    if(b>0 && static_cast<size_t>(b)<sizeof(busy) && std::strcmp(busy,g_eject_busy_written)) {
        static_cast<void>(mitm::fs::DeleteAtmosphereSdFile(EjectBusyPath));
        if(R_SUCCEEDED(mitm::fs::CreateAtmosphereSdFile(EjectBusyPath,0,ams::fs::CreateOption_None))) {
            FsFile f{};
            if(R_SUCCEEDED(mitm::fs::OpenAtmosphereSdFile(&f,EjectBusyPath,ams::fs::OpenMode_ReadWrite))) {
                if(R_SUCCEEDED(fsFileSetSize(&f,b)) && R_SUCCEEDED(fsFileWrite(&f,0,busy,b,FsWriteOption_Flush)))
                    std::memcpy(g_eject_busy_written,busy,sizeof(busy));
                fsFileClose(&f);
            }
        }
    }
    R_SUCCEED();
}

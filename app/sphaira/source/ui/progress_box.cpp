#include "nexus/localize.hpp"
#include "nexus/routing_backup.hpp"
#include "ui/progress_box.hpp"
#include "nexus_traduccion.hpp"
#include "ui/paired_activity.hpp"
#include "ui/option_box.hpp"
#include "ui/nvg_util.hpp"
#include "ui/nexus_dialog.hpp"
#include "app.hpp"
#include "defines.hpp"
#include "log.hpp"
#include "threaded_file_transfer.hpp"
#include "i18n.hpp"
#include "nexus/watchdog.h"
#include "nexus/progress_layout.hpp"
#include "nexus/usb_library_startup.hpp"

#include "utils/utils.hpp"
#include "utils/thread.hpp"

#include <cstring>
#include <algorithm>
#include <cctype>
#include "ui/nexus_violet.hpp"
#include <cmath>

namespace sphaira::ui {
namespace {

void threadFunc(void* arg) {
    auto d = static_cast<ProgressBox::ThreadData*>(arg);
    d->result = d->callback(d->pbox);
    d->pbox->WorkerFinished();
}

using ProgressRect=nexus::progressui::Rect;

void DrawProgressLine(NVGcontext* vg,ScrollingText& scroll,ProgressRect row,
                      const std::string& text,float font,bool centered,const NVGcolor& colour){
    if(row.w<=0||row.h<=0||text.empty())return;
    auto line=text;
    for(auto& c:line)if(c=='\n'||c=='\r'||c=='\t')c=' ';
    nvgSave(vg);nvgIntersectScissor(vg,row.x,row.y,row.w,row.h);
    nvgFontSize(vg,font);nvgTextAlign(vg,NVG_ALIGN_LEFT|NVG_ALIGN_TOP);
    float bounds[4]{};nvgTextBounds(vg,0,0,line.c_str(),nullptr,bounds);
    const auto width=bounds[2]-bounds[0];
    const auto y=row.y+std::max(0.f,(row.h-font*1.2f)/2);
    if(width<=row.w){
        scroll.Reset(line);
        gfx::drawText(vg,nexus::progressui::TextX(row,width,centered)-bounds[0],y,font,colour,
            line.c_str(),NVG_ALIGN_LEFT|NVG_ALIGN_TOP);
    }else{
        // Always scroll from the left edge of this row, never from a centered
        // starting point whose clip could extend beyond the text column.
        scroll.Draw(vg,true,row.x,y,row.w,font,NVG_ALIGN_LEFT|NVG_ALIGN_TOP,colour,line);
    }
    nvgRestore(vg);
}

void DrawProgressBody(NVGcontext* vg,ProgressRect row,const std::string& text,
                      float desired,bool centered,const NVGcolor& colour){
    if(row.w<=0||row.h<=0||text.empty())return;
    nvgSave(vg);nvgIntersectScissor(vg,row.x,row.y,row.w,row.h);
    const auto align=(centered?NVG_ALIGN_CENTER:NVG_ALIGN_LEFT)|NVG_ALIGN_TOP;
    nvgTextAlign(vg,align);nvgTextLineHeight(vg,1.2f);
    auto visible=text;float font=std::max(14.f,desired),bounds[4]{};
    const auto measure=[&]{nvgFontSize(vg,font);nvgTextBoxBounds(vg,0,0,row.w,visible.c_str(),nullptr,bounds);return bounds[3]-bounds[1];};
    while(measure()>row.h&&font>14)--font;
    if(measure()>row.h){
        // Progress notes are short status text, not reports. Preserve complete
        // UTF-8 code points and mark any exceptional overflow visibly.
        NVGtextRow lines[8]{};
        const int count=nvgTextBreakLines(vg,text.c_str(),nullptr,row.w,lines,8);
        const int allowed=std::max(1,std::min(count,int(row.h/(font*1.2f))));
        if(count>0)visible.assign(text.c_str(),lines[allowed-1].end);
        while(!visible.empty()){
            visible+="...";
            if(measure()<=row.h)break;
            visible.resize(visible.size()-3);
            auto end=visible.size()-1;
            while(end>0&&(static_cast<unsigned char>(visible[end])&0xc0)==0x80)--end;
            visible.resize(end);
        }
    }
    const auto height=measure();
    gfx::drawTextBox(vg,row.x,row.y+std::max(0.f,(row.h-height)/2),font,row.w,colour,visible.c_str(),align);
    nvgRestore(vg);
}

} // namespace

ProgressBox::ProgressBox(int image, const std::string& action, const std::string& title, const ProgressBoxCallback& callback, const ProgressBoxDoneCallback& done, ProgressBoxOption option, nexus::safety::Operation operation)
: m_operation{operation}
, m_done{done}
, m_action{action}
, m_title{title}
, m_image{image} {
    // A foreground task owns storage/services. Never let a boot-time library
    // snapshot race an installer, repair, transfer or another foreground scan.
    nexusapp::StopUsbLibraryStartupCheck();
    App::SetAutoSleepDisabled(true);
    if (App::GetApp()->m_progress_boost_mode.Get()) {
        App::SetBoostMode(true);
    }

    SetAction(Button::B, Action{[this](){
        if(ShouldExit())return;
        App::Push<OptionBox>("Stop this task?\n\nThe current storage request must finish first. Keep the SD card and USB drive connected until the result appears."_nx, "Keep going"_nx, "Stop task"_nx, 0, [this](auto op_index){
            if (op_index && *op_index) {
                RequestExit();
            }
        });
    }});

    SetAction(Button::X, Action{[this](){
        if (!(ShouldExit() || m_safety.Slow(armGetSystemTick(), armNsToTicks(15ULL*1000*1000*1000))) ||
            !m_safety.CanClose(m_operation, nexusWatchdogCanExit())) return;
        App::Push<OptionBox>("This check is taking longer than expected.\n\nIt is not changing files. You can keep waiting or close Nexus Manager. Keep the USB drive connected."_nx, "Keep waiting"_nx, "Close app"_nx, 0, [this](auto choice){
            if (choice && *choice == 1 && m_safety.CanClose(m_operation, nexusWatchdogCanExit()))
                nexusWatchdogTryExit();
        });
    }});

    if (option == ProgressBoxOption::ScreenToggle && App::AcquireScreenToggle()) {
        m_screen_toggle_enabled = true;
        SetAction(Button::Y, Action{[](){
            App::SetScreenDisabled(true);
        }});
    }

    m_pos.w = 960.f;
    m_pos.h = 480.f;
    m_pos.x = (SCREEN_WIDTH / 2.f) - (m_pos.w / 2.f);
    m_pos.y = (SCREEN_HEIGHT / 2.f) - (m_pos.h / 2.f);

    m_transfer_log=option==ProgressBoxOption::TransferLog;
    if(m_transfer_log){

        SetAction(Button::UP,Action{[this]{m_activity_cursor.Scroll(nexus::transfer::activity::Get().Read(),-1);}});
        SetAction(Button::DOWN,Action{[this]{m_activity_cursor.Scroll(nexus::transfer::activity::Get().Read(),1);}});
        SetAction(Button::Y,Action{[this]{
            m_show_details=!m_show_details;m_activity_cursor.Follow();
            m_pos=m_show_details?Vec4{24,80,1232,624}:Vec4{160,120,960,480};
        }});
    }

    // create cancel event.
    ueventCreate(&m_uevent, false);

    m_thread_data.pbox = this;
    m_thread_data.callback = callback;
    m_transfer_rate.Begin(armTicksToNs(armGetSystemTick()));
    m_safety.Touch(armGetSystemTick());
    m_protected = m_operation == nexus::safety::Operation::MayWrite;
    if (m_protected) nexusWatchdogProtect();
    m_thread_data.result=utils::CreateThread(&m_thread,threadFunc,&m_thread_data);
    if(R_SUCCEEDED(m_thread_data.result)){
        const auto start_result=threadStart(&m_thread);
        if(R_SUCCEEDED(start_result))m_thread_started=true;
        else {m_thread_data.result=start_result;threadClose(&m_thread);}
    }
    if(!m_thread_started)WorkerFinished();
}

void ProgressBox::WorkerFinished() {
    EndNetworkTransfer();
    {SCOPED_MUTEX(&m_mutex);m_task_progress.Finish(R_SUCCEEDED(m_thread_data.result));if(m_task_progress.known){m_overall=true;m_size=10000;m_offset=m_task_progress.value;}}
    if (m_protected) {
        nexusWatchdogUnprotect();
        m_protected = false;
    }
    // Release publication: result and all callback-owned buffers are now safe.
    m_safety.Finish();
}

ProgressBox::~ProgressBox() {
    ueventSignal(GetCancelEvent());
    m_stop_source.request_stop();

    if (m_thread_started && R_FAILED(threadWaitForExit(&m_thread))) {
        log_write("failed to join thread\n");
    }
    if (m_thread_started && R_FAILED(threadClose(&m_thread))) {
        log_write("failed to close thread\n");
    }

    FreeImage();
    if (m_screen_toggle_enabled) {
        App::ReleaseScreenToggle();
    }

    if (m_done && !App::IsExiting()) {
        m_done(m_thread_data.result);
    }

    App::SetBoostMode(false);
    App::SetAutoSleepDisabled(false);
}

auto ProgressBox::Update(Controller* controller, TouchInfo* touch) -> void {
    Widget::Update(controller, touch);

    if (HasFocus() && touch->is_clicked) {
        for (const auto& button : GetFooterButtons()) {
            if (touch->in_range(button.GetPos())) {
                FireAction(button.m_button);
                break;
            }
        }
    }

    if (m_safety.CanDismiss()) {
        SetPop();
    }
}

auto ProgressBox::Draw(NVGcontext* vg, Theme* theme) -> void {
    mutexLock(&m_mutex);
    std::vector<u8> image_data{};
    std::swap(m_image_data, image_data);

    const auto action = m_action;
    const auto title = m_title;
    const auto transfer = m_transfer;
    const auto size = m_size;
    const auto offset = m_offset;
    // Nexus Bacán: la pantalla de traspaso calcula su velocidad por segundo.
    if (m_timestamp.GetSeconds()) {
        m_timestamp.Update();
        m_speed = m_offset - m_last_offset;
        m_last_offset = m_offset;
    }
    const auto velocidad = m_speed;
    const auto ultimo_offset = m_last_offset;
    const auto overall = m_overall;
    const auto finishing = m_finishing;
    const auto final_fijo = m_final_fijo;
    const auto bytes_reales = m_bytes_reales;
    const auto final_etapa = m_final_etapa;
    const auto detailed = m_detailed;
    const auto progress_note = m_progress_note;
    const auto payload = m_transfer_rate.Sample(armTicksToNs(armGetSystemTick()));
    const auto network = m_network_rate.Sample(armTicksToNs(armGetSystemTick()));
    auto image = m_image;

    if (m_is_image_pending) {
        FreeImage();
        image = m_image = m_image_pending;
        m_image_pending = 0;
        m_is_image_pending = false;
    }
    mutexUnlock(&m_mutex);

    if (!image_data.empty()) {
        FreeImage();
        image = m_image = nvgCreateImageMem(vg, 0, image_data.data(), image_data.size());
        m_own_image = true;
    }

    // Nexus Bacán (maqueta 4): los traspasos con barra general usan la pantalla
    // completa: pasos, porcentaje grande y qué no hacer.
    if(final_fijo && !network.active){
        DrawTraspaso(vg,theme,action,title,final_etapa,100,100,0,100,true,bytes_reales);
        return;
    }
    if(overall && size>0 && !network.active){
        DrawTraspaso(vg,theme,action,title,transfer,offset,size,velocidad,ultimo_offset,finishing,bytes_reales);
        return;
    }

    gfx::dimBackground(vg);
    const auto paired=m_transfer_log?nexus::wifi::activity::Current().Read():nexus::wifi::activity::File{};
    if(m_transfer_log&&m_show_details){
        nexusdialog::Panel(vg,{24,80,1232,624});
        const transferui::InstallView view{true,transfer,progress_note,offset,size,overall||detailed,ShouldExit(),
            m_safety.Slow(armGetSystemTick(),armNsToTicks(15ULL*1000*1000*1000))};
        if(paired.operation=="Game install" && paired.phase==nexus::wifi::activity::Phase::Receiving)
            transferui::DrawPaired(vg,{42,106,1196,533},paired);
        else transferui::Draw(vg,{42,106,1196,533},nexus::transfer::activity::Get().Read(),m_activity_cursor,view);
        for(auto& button:GetFooterButtons())button.Draw(vg,theme);
        return;
    }
    nexusdialog::Panel(vg,m_pos);
    const bool pasa_datos=network.active||(payload.active&&((size>0&&overall)||(payload.sampled&&payload.bytes_per_second>0)));
    nexusdialog::Brand(vg,GetX()+32,GetY()+22,pasa_datos?TR("/  TRASPASO"):TR("/  EN CURSO"));

    if(!image&&action.find("Install"_nx)!=std::string::npos)image=App::GetDefaultImage();
    const auto layout=nexus::progressui::Make({GetX(),GetY(),GetW(),GetH()},image!=0,network.active);
    const auto colour=theme->GetColour(ThemeEntryID_TEXT);
    const Vec4 prog_bar{layout.bar.x,layout.bar.y,layout.bar.w,layout.bar.h};
    const auto end_y=layout.footer_y;
    const bool has_progress=size>0&&overall;

    nvgSave(vg);
    nvgIntersectScissor(vg,GetX(),GetY(),GetW(),GetH());
    if(image)gfx::drawImage(vg,layout.cover.x,layout.cover.y,layout.cover.w,layout.cover.h,image,12);

    DrawProgressLine(vg,m_scroll_action,layout.action,action,20,layout.centered,colour);
    nvgSave(vg);
    if(nvgFindFont(vg,"ProgressBold")>=0)nvgFontFace(vg,"ProgressBold");
    DrawProgressBody(vg,layout.title,title,32,layout.centered,colour);
    nvgRestore(vg);
    DrawProgressLine(vg,m_scroll_transfer,layout.stage,nexus::progressui::Status(transfer,action),22,layout.centered,colour);

    const bool stopping=ShouldExit();
    const bool slow=m_safety.Slow(armGetSystemTick(),armNsToTicks(15ULL*1000*1000*1000));
    if(stopping||slow){
        DrawProgressBody(vg,layout.status,stopping?"Stopping safely. Please wait."_nx:"The drive is taking longer than usual."_nx,18,true,colour);
        DrawProgressBody(vg,layout.advice,m_safety.CanClose(m_operation,nexusWatchdogCanExit())
            ?"Keep waiting, or press X to close this read-only check."_nx
            :"Keep storage connected until the task finishes."_nx,17,true,colour);
    }

    // One bar for the entire task. Unknown totals use a moving segment rather
    // than pretending that the current file is the entire operation.
    gfx::drawRect(vg,prog_bar,theme->GetColour(ThemeEntryID_PROGRESSBAR_BACKGROUND),5);
    if(has_progress){
        const auto fraction=std::clamp(double(offset)/double(size),0.0,1.0);
        gfx::drawRect(vg,prog_bar.x,prog_bar.y,fraction*prog_bar.w,prog_bar.h,nexusdialog::Accent(),5);
        char percent[16]{};std::snprintf(percent,sizeof(percent),"%u%%",unsigned(fraction*100.0));
        DrawProgressBody(vg,layout.percent,percent,20,false,colour);
    }else{
        const auto phase=std::fmod(double(armTicksToNs(armGetSystemTick()))/2e9,2.0);
        const auto fraction=phase<=1?phase:2-phase;
        gfx::drawRect(vg,prog_bar.x+fraction*prog_bar.w*0.8,prog_bar.y,prog_bar.w*0.2,prog_bar.h,nexusdialog::Accent(),5);
    }
    // Nexus Bacán: la velocidad solo cuando de verdad se pasan datos. Una revisión
    // (íconos del HOME, buscar juegos) no copia nada y «0.00 MiB/s» confunde.
    const auto rate=network.active?network:payload;
    if(pasa_datos){
        char speed[80]{};
        if(rate.sampled)std::snprintf(speed,sizeof(speed),"%s: %.2f MiB/s",network.active?"Download speed"_nx:"Speed"_nx,rate.bytes_per_second/(1024.0*1024.0));
        else std::snprintf(speed,sizeof(speed),"Speed: measuring..."_nx);
        DrawProgressBody(vg,layout.metric,speed,24,true,colour);
    }

    nvgRestore(vg);

    {
        gfx::drawRect(vg, m_pos.x, end_y, m_pos.w, 2.f, theme->GetColour(ThemeEntryID_LINE_SEPARATOR));
        for (auto& button : GetFooterButtons()) {
            button.Draw(vg, theme);
        }
    }
}

auto ProgressBox::GetFooterButtons() const -> Widget::uiButtons {
    Widget::uiButtons buttons;
    const auto y = m_pos.y + m_pos.h - 40.f;

    const auto add_button = [&](Button button, const std::string& hint, float center_x) {
        Widget::uiButtons entry{uiButton{button, hint}};
        Widget::SetupUiButtons(entry, {center_x, y});

        auto& item = entry.front();
        const auto visual_left = item.m_button_pos.x - item.m_button_pos.w;
        const auto visual_right = item.m_hint_pos.x;
        const auto offset = center_x - (visual_left + visual_right) / 2.f;

        item.m_button_pos.x += offset;
        item.m_hint_pos.x += offset;
        item.SetX(item.GetX() + offset);
        buttons.emplace_back(std::move(item));
    };

    if(m_transfer_log)add_button(Button::Y,m_show_details?"Simple view"_nx:"Details"_nx,m_pos.x+m_pos.w*0.25f);
    if(m_screen_toggle_enabled)add_button(Button::Y, "Screen off"_nx, m_pos.x + m_pos.w * 0.25f);
    add_button(Button::B, m_stop_source.stop_requested()?"Stopping..."_nx:"Stop task"_nx, m_pos.x + m_pos.w * ((m_screen_toggle_enabled||m_transfer_log)?0.75f:0.5f));
    return buttons;
}

auto ProgressBox::SetActionName(const std::string& action)  -> ProgressBox& {
    if(m_transfer_log)nexus::transfer::activity::Get().Stage(action);
    SCOPED_MUTEX(&m_mutex);
    m_action = action;
    m_safety.Touch(armGetSystemTick());
    return *this;
}

void ProgressBox::SetItem(const std::string& title){
    SCOPED_MUTEX(&m_mutex);m_title=title;m_image_data.clear();m_image_pending=0;m_is_image_pending=true;m_byte_cursor.Reset();
}

auto ProgressBox::SetTitle(const std::string& title)  -> ProgressBox& {
    SCOPED_MUTEX(&m_mutex);
    if(m_detailed&&m_task_progress.parents.empty())return *this;
    m_title = title;
    m_safety.Touch(armGetSystemTick());
    return *this;
}

auto ProgressBox::NewTransfer(const std::string& transfer) -> ProgressBox& {
    if(m_transfer_log)nexus::transfer::activity::Get().Stage(transfer);
    SCOPED_MUTEX(&m_mutex);m_safety.Touch(armGetSystemTick());
    m_byte_cursor.Reset();
    if(m_detailed&&m_task_progress.parents.empty())return *this;
    m_transfer=transfer;
    if(!m_overall){m_size=0;m_offset=0;m_last_offset=0;m_timestamp.Update();}
    return *this;
}

auto ProgressBox::ResetTranfser() -> ProgressBox& {
    SCOPED_MUTEX(&m_mutex);
    m_byte_cursor.Reset();
    if(m_overall)return *this;
    m_size = 0;
    m_offset = 0;
    m_last_offset = 0;
    m_timestamp.Update();
    return *this;
}

auto ProgressBox::UpdateTransfer(s64 offset,s64 size) -> ProgressBox& {
    SCOPED_MUTEX(&m_mutex);m_safety.Touch(armGetSystemTick());
    if(!m_task_progress.parents.empty()){
        if(offset>=0&&size>0)m_task_progress.Set(offset,size);
        m_size=10000;m_offset=m_task_progress.value;return *this;
    }
    if(m_overall)return *this;
    m_size=size;m_offset=offset;return *this;
}
void ProgressBox::BeginProgressRange(unsigned begin,unsigned end){
    SCOPED_MUTEX(&m_mutex);m_task_progress.Push(begin,end);m_overall=true;m_detailed=true;
    m_size=10000;m_offset=m_task_progress.value;m_speed=0;m_last_offset=m_offset;
    if(m_progress_note.empty())m_progress_note="Overall task progress"_nx;
}
void ProgressBox::EndProgressRange(){SCOPED_MUTEX(&m_mutex);m_task_progress.Pop();}

auto ProgressBox::SetProgressNote(const std::string& note) -> ProgressBox& {
    SCOPED_MUTEX(&m_mutex);
    if(m_detailed&&m_task_progress.parents.empty())return *this;
    if(m_transfer_log&&!note.empty()&&note!=m_progress_note)nexus::transfer::activity::Get().Event(note);
    m_progress_note=note;
    return *this;
}

void ProgressBox::AddTransferBytes(u64 bytes){
    if(!bytes)return;
    SCOPED_MUTEX(&m_mutex);
    m_transfer_rate.Add(bytes);m_safety.Touch(armGetSystemTick());
}
auto ProgressBox::UpdateTransferBytes(s64 offset,s64 size) -> ProgressBox& {
    u64 bytes{};
    {SCOPED_MUTEX(&m_mutex);if(offset>=0&&size>0)bytes=m_byte_cursor.Advance(offset,size);}
    AddTransferBytes(bytes);return UpdateTransfer(offset,size);
}

void ProgressBox::BeginNetworkTransfer() {
    SCOPED_MUTEX(&m_mutex);
    m_network_rate.Begin(armTicksToNs(armGetSystemTick()));
}

void ProgressBox::AddNetworkBytes(u64 bytes) {
    if(!bytes)return;
    SCOPED_MUTEX(&m_mutex);
    m_network_rate.Add(bytes);
    m_safety.Touch(armGetSystemTick());
}

void ProgressBox::EndNetworkTransfer() {
    SCOPED_MUTEX(&m_mutex);
    m_network_rate.End();
}

auto ProgressBox::SetDetailedProgress(unsigned percent,const std::string& stage,const std::string& bytes,const std::string& note) -> ProgressBox& {
    if(m_transfer_log)nexus::transfer::activity::Get().Stage(stage);
    SCOPED_MUTEX(&m_mutex);if(percent>100||m_task_progress.Position(percent,100)<m_task_progress.value)return *this;
    m_task_progress.Set(percent,100);m_detailed=true;m_overall=true;m_size=10000;m_offset=m_task_progress.value;
    m_transfer=stage;m_byte_detail=bytes;m_progress_note=note;m_safety.Touch(armGetSystemTick());return *this;
}
auto ProgressBox::SetOverallTransfer(s64 offset,s64 size,const std::string& stage,bool finishing) -> ProgressBox& {
    if(m_transfer_log)nexus::transfer::activity::Get().Stage(stage);
    SCOPED_MUTEX(&m_mutex);
    if(m_detailed)return *this;
    if(size<=0 || offset<0 || offset>size)return *this;
    // Un traspaso nuevo (mover varios juegos) empieza desde 0: se acepta aunque otra
    // barra haya cambiado el tamaño entre medio, y se suelta la pantalla final fija.
    if(offset==0 && !finishing){if(size!=m_size)m_bytes_reales=0;m_overall=false;m_final_fijo=false;}
    if(m_overall && (size!=m_size || offset<m_offset))return *this;
    if(!m_overall){m_last_offset=0;m_speed=0;m_timestamp.Update();}
    // Called by completed transfer chunks or bounded metadata/deletion steps,
    // never an idle timer: repeated finishing steps are real worker activity.
    m_safety.Touch(armGetSystemTick());
    m_overall=true;m_finishing=finishing;m_offset=offset;m_size=size;m_transfer=stage;
    return *this;
}

auto ProgressBox::TraspasoTerminando(const std::string& etapa) -> ProgressBox& {
    SCOPED_MUTEX(&m_mutex);
    m_final_fijo=true;m_final_etapa=etapa;
    m_safety.Touch(armGetSystemTick());
    return *this;
}

auto ProgressBox::SetBytesReales(u64 bytes) -> ProgressBox& {
    SCOPED_MUTEX(&m_mutex);
    m_bytes_reales=bytes;
    return *this;
}

auto ProgressBox::SetImage(int image) -> ProgressBox& {
    SCOPED_MUTEX(&m_mutex);
    m_image_pending = image;
    m_is_image_pending = true;
    return *this;
}

auto ProgressBox::SetImageData(std::vector<u8>& data) -> ProgressBox& {
    SCOPED_MUTEX(&m_mutex);
    std::swap(m_image_data, data);
    return *this;
}

auto ProgressBox::SetImageDataConst(std::span<const u8> data) -> ProgressBox& {
    SCOPED_MUTEX(&m_mutex);
    m_image_data.resize(data.size());
    std::memcpy(m_image_data.data(), data.data(), m_image_data.size());
    return *this;
}

void ProgressBox::RequestExit() {
    SCOPED_MUTEX(&m_mutex);
    m_network_rate.End();
    m_stop_source.request_stop();
    ueventSignal(GetCancelEvent());

    // cancel any registered events.
    for (auto& e : m_cancel_events) {
        ueventSignal(e);
    }
}

auto ProgressBox::ShouldExit() -> bool {
    return m_stop_source.stop_requested();
}

auto ProgressBox::ShouldExitResult() -> Result {
    if (ShouldExit()) {
        R_THROW(Result_TransferCancelled);
    }
    R_SUCCEED();
}

void ProgressBox::AddCancelEvent(UEvent* event) {
    if (!event) {
        return;
    }

    SCOPED_MUTEX(&m_mutex);
    if (std::ranges::find(m_cancel_events, event) == m_cancel_events.end()) {
        m_cancel_events.emplace_back(event);
    }
}

void ProgressBox::RemoveCancelEvent(const UEvent* event) {
    if (!event) {
        return;
    }

    SCOPED_MUTEX(&m_mutex);
    m_cancel_events.erase(std::remove(m_cancel_events.begin(), m_cancel_events.end(), event), m_cancel_events.end());
}

auto ProgressBox::CopyFile(fs::Fs* fs_src, fs::Fs* fs_dst, const fs::FsPath& src_path, const fs::FsPath& dst_path, bool single_threaded) -> Result {
    const auto is_file_based_emummc = App::IsFileBaseEmummc();
    const auto is_both_native = fs_src->IsNative() && fs_dst->IsNative();

    fs::File src_file;
    R_TRY(fs_src->OpenFile(src_path, FsOpenMode_Read, &src_file));

    s64 src_size;
    R_TRY(src_file.GetSize(&src_size));

    // this can fail if it already exists so we ignore the result.
    // if the file actually failed to be created, the result is implicitly
    // handled when we try and open it for writing.
    fs_dst->CreateFile(dst_path, src_size, 0);

    fs::File dst_file;
    R_TRY(fs_dst->OpenFile(dst_path, FsOpenMode_Write, &dst_file));
    R_TRY(dst_file.SetSize(src_size));

    R_TRY(thread::Transfer(this, src_size,
        [&](void* data, s64 off, s64 size, u64* bytes_read) -> Result {
            const auto rc = src_file.Read(off, data, size, 0, bytes_read);

            if (is_both_native && is_file_based_emummc) {
                svcSleepThread(2e+6); // 2ms
            }

            return rc;
        },
        [&](const void* data, s64 off, s64 size) -> Result {
            const auto rc = dst_file.Write(off, data, size, 0);

            if (is_both_native && is_file_based_emummc) {
                svcSleepThread(2e+6); // 2ms
            }

            return rc;
        }, single_threaded ? thread::Mode::SingleThreaded : thread::Mode::MultiThreaded
    ));

    R_SUCCEED();
}

auto ProgressBox::CopyFile(fs::Fs* fs, const fs::FsPath& src_path, const fs::FsPath& dst_path, bool single_threaded) -> Result {
    return CopyFile(fs, fs, src_path, dst_path, single_threaded);
}

auto ProgressBox::CopyFile(const fs::FsPath& src_path, const fs::FsPath& dst_path, bool single_threaded) -> Result {
    fs::FsNativeSd fs;
    R_TRY(fs.GetFsOpenResult());
    return CopyFile(&fs, src_path, dst_path, single_threaded);
}

void ProgressBox::Yield() {
    svcSleepThread(YieldType_WithoutCoreMigration);
}

void ProgressBox::FreeImage() {
    if (m_image && m_own_image) {
        nvgDeleteImage(App::GetVg(), m_image);
    }

    m_image = 0;
    m_own_image = false;
}

} // namespace sphaira::ui

namespace sphaira::ui {
void ProgressBox::DrawTraspaso(NVGcontext* vg, Theme* theme, const std::string& action, const std::string& title,
                               const std::string& stage, s64 offset, s64 size, s64 speed, s64 last_offset, bool finishing, u64 bytes_reales) {
    gfx::drawRect(vg, 0, 0, 1280, 720, violet::Background());
    violet::Logo(vg, 50, 22, 58);
    gfx::drawRect(vg, 30, 98, 1220, 1, violet::Line());

    violet::TitleText(vg, 104, 140, 44, NVG_ALIGN_LEFT | NVG_ALIGN_TOP, violet::Text(), action);
    nvgSave(vg);
    nvgIntersectScissor(vg, 104, 196, 1072, 34);
    gfx::drawText(vg, 104, 198, 24, violet::Lilac(), title.c_str());
    nvgRestore(vg);

    // Pasos según lo que esté haciendo (las etiquetas vienen del motor de Nexus).
    std::string low = stage;
    for (auto& c : low) c = (char)std::tolower((unsigned char)c);
    const bool mover = action.find("ov") != std::string::npos; // Moviendo / Moving / MOVER
    const bool copia_verif = action.find("opi") != std::string::npos || action.find("opy") != std::string::npos;
    // Copiar incluye comprobar cada archivo recién copiado: si no, la barra 1 se
    // ponía verde y volvía a morado con cada archivo chico. Verde = paso terminado.
    const auto tiene = [&](const char* k) { return low.find(k) != std::string::npos; };
    const auto empieza = [&](const char* k) { return low.rfind(k, 0) == 0; };
    // «Checking folders and existing files» es el repaso de ANTES de copiar (qué hay y qué
    // falta): sigue siendo el paso 1, no «Verificar».
    const bool antes_de_copiar = empieza("checking folders") || empieza("preparing files");
    const bool por_archivo = empieza("copying to") || empieza("checking the copy on") ||
                             empieza("checking existing files on") || antes_de_copiar;
    int paso = 0;
    if (tiene("complete")) paso = 3;                                   // todo listo: las 3 en verde
    // «Checking originals before removal» todavía compara: es Verificar, no Borrar.
    else if (tiene("before remov")) paso = 1;
    // Port copiado (sin mover): crear el acceso del HOME es el último paso, «Terminar».
    else if (tiene("home shortcut")) paso = mover ? 1 : 2;
    else if (tiene("remov") || tiene("borr") || tiene("delet")) paso = mover ? 2 : 1;
    else if (!por_archivo && (finishing || tiene("check") || tiene("verif") || tiene("compar") || tiene("saving") || tiene("finish")))
        paso = (!mover && tiene("finishing transfer")) ? 2 : 1;
    // Una copia nueva (mover varios juegos) empieza de cero; si no, nunca se retrocede.
    if ((empieza("copying to") || antes_de_copiar) && paso == 0) m_paso_traspaso = 0;
    paso = std::max(paso, m_paso_traspaso);
    m_paso_traspaso = paso;
    if (mover || copia_verif) {
        const char* nombres[] = {TR("1 · Copiar"), TR("2 · Verificar"), mover ? TR("3 · Borrar del origen") : TR("3 · Terminar")};
        const int total = 3;
        const float sx = 104, sw = (1072 - 2 * 16) / 3.0f, sy = 262;
        // Animación suave según el paso: copiar fluye hacia la derecha,
        // verificar va y vuelve como un escáner, borrar se vacía hacia la izquierda.
        const double t = armTicksToNs(armGetSystemTick()) / 1e9;
        for (int i = 0; i < total; ++i) {
            const float x = sx + i * (sw + 16);
            const bool hecho = i < paso, ahora = i == paso;
            if (hecho) {
                { auto c = violet::Accent(); c.a = 0.45f; gfx::drawRect(vg, x, sy, sw, 6, c, 3); }
            } else if (ahora) {
                // El paso actual va lleno con el color del tema; el brillo se mueve encima.
                gfx::drawRect(vg, x, sy, sw, 6, violet::Accent(), 3);
                const float banda = sw * 0.32f;
                float pos;
                if (i == 1) {               // verificar: escáner de ida y vuelta
                    const double f = std::fmod(t / 1.6, 2.0);
                    pos = float((f < 1 ? f : 2 - f) * (sw - banda));
                } else if (i == 2 && mover) { // borrar: se vacía hacia la izquierda
                    pos = float((1.0 - std::fmod(t / 1.3, 1.0)) * (sw + banda)) - banda;
                } else {                    // copiar: fluye hacia la derecha
                    pos = float(std::fmod(t / 1.3, 1.0) * (sw + banda)) - banda;
                }
                nvgSave(vg);
                nvgIntersectScissor(vg, x, sy - 2, sw, 10);
                auto claro = nvgRGBAf(1, 1, 1, 0.75f), trans = nvgRGBAf(1, 1, 1, 0);
                const float bx = x + pos;
                auto g1 = nvgLinearGradient(vg, bx, 0, bx + banda / 2, 0, trans, claro);
                nvgBeginPath(vg); nvgRect(vg, bx, sy, banda / 2, 6); nvgFillPaint(vg, g1); nvgFill(vg);
                auto g2 = nvgLinearGradient(vg, bx + banda / 2, 0, bx + banda, 0, claro, trans);
                nvgBeginPath(vg); nvgRect(vg, bx + banda / 2, sy, banda / 2, 6); nvgFillPaint(vg, g2); nvgFill(vg);
                nvgRestore(vg);
                // Punto que late junto al nombre del paso.
                auto punto = violet::Accent(); punto.a = float(0.45 + 0.55 * (0.5 + 0.5 * std::sin(t * 4.0)));
                nvgBeginPath(vg); nvgCircle(vg, x + 6, sy + 30, 5); nvgFillColor(vg, punto); nvgFill(vg);
            } else {
                gfx::drawRect(vg, x, sy, sw, 6, violet::Line(), 3);
            }
            gfx::drawText(vg, x + (ahora ? 18 : 0), sy + 18, 20, hecho ? violet::AccentStrong() : ahora ? violet::Text() : violet::Lilac(), nombres[i]);
        }
    }

    const auto fraction = std::clamp(double(offset) / double(size), 0.0, 1.0);
    char pct[16]; std::snprintf(pct, sizeof(pct), "%u%%", unsigned(fraction * 100.0));
    violet::Title(vg, 104, 330, 88, violet::Accent(), pct);

    // A la derecha: cuánto va, velocidad y cuánto falta.
    const double gb = 1024.0 * 1024 * 1024;
    // GB y velocidad del juego, no del trabajo (copiar + volver a leer cuenta doble).
    const double escala = bytes_reales && size > 0 ? double(bytes_reales) / double(size) : 1.0;
    const double ver_offset = double(offset) * escala, ver_size = double(size) * escala, ver_speed = double(speed) * escala;
    char det[160];
    // Los ports dan el avance en porcentaje, no en bytes (size = 10000): sin bytes reales
    // no se inventa «0.0 de 0.0 GB»; se dice qué está haciendo.
    const bool sin_bytes = !bytes_reales && size <= 10000;
    if (sin_bytes) {
        std::snprintf(det, sizeof(det), "%s", finishing ? TR("terminando") : "");
    } else if (finishing || speed <= 0) {
        std::snprintf(det, sizeof(det), TR("%.1f de %.1f GB  ·  %s"), ver_offset / gb, ver_size / gb,
                      finishing ? TR("terminando") : TR("calculando el tiempo…"));
    } else {
        const s64 resto = std::max<s64>(0, size - last_offset) / speed;
        char falta[48];
        if (resto >= 3600) std::snprintf(falta, sizeof(falta), TR("faltan %lld h %lld min"), (long long)(resto / 3600), (long long)(resto % 3600 / 60));
        else if (resto >= 60) std::snprintf(falta, sizeof(falta), TR("faltan %lld min"), (long long)((resto + 59) / 60));
        else std::snprintf(falta, sizeof(falta), TR("faltan %lld s"), (long long)resto);
        std::snprintf(det, sizeof(det), TR("%.1f de %.1f GB  ·  %.0f MB/s  ·  %s"), ver_offset / gb, ver_size / gb,
                      ver_speed / (1024.0 * 1024.0), falta);
    }
    gfx::drawText(vg, 1176, 386, 22, violet::Lilac(), det, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);

    gfx::drawRect(vg, 104, 440, 1072, 18, violet::Track(), 9);
    gfx::drawRect(vg, 104, 440, float(1072 * fraction), 18, violet::Accent(), 9);
    if (fraction > 0.02 && !finishing) {
        // Un brillo que recorre lo ya copiado, para que se note que avanza.
        const double tt = armTicksToNs(armGetSystemTick()) / 1e9;
        const float lleno = float(1072 * fraction), ancho = 140;
        const float bx = 104 + float(std::fmod(tt / 2.2, 1.0)) * (lleno + ancho) - ancho;
        auto claro = nvgRGBAf(1, 1, 1, 0.28f), nada = nvgRGBAf(1, 1, 1, 0);
        nvgSave(vg);
        nvgIntersectScissor(vg, 104, 440, lleno, 18);
        auto g = nvgLinearGradient(vg, bx, 0, bx + ancho / 2, 0, nada, claro);
        nvgBeginPath(vg); nvgRect(vg, bx, 440, ancho / 2, 18); nvgFillPaint(vg, g); nvgFill(vg);
        auto g2 = nvgLinearGradient(vg, bx + ancho / 2, 0, bx + ancho, 0, claro, nada);
        nvgBeginPath(vg); nvgRect(vg, bx + ancho / 2, 440, ancho / 2, 18); nvgFillPaint(vg, g2); nvgFill(vg);
        nvgRestore(vg);
    }
    nvgSave(vg);
    nvgIntersectScissor(vg, 104, 470, 1072, 28);
    gfx::drawText(vg, 104, 472, 17, violet::Lilac(), stage.c_str());
    nvgRestore(vg);

    // Qué no hacer. Si va lento o se está deteniendo, se dice aquí.
    const bool stopping = ShouldExit();
    const bool slow = m_safety.Slow(armGetSystemTick(), armNsToTicks(15ULL * 1000 * 1000 * 1000));
    const char* aviso = stopping ? TR("Deteniendo con cuidado: espera a que termine lo que se está escribiendo. No saques la SD ni el USB.")
        : slow ? TR("El disco está tardando más de lo normal. Déjalo conectado: probablemente solo es lento.")
        : TR("No saques el USB ni pongas la consola en reposo. Si algo se corta, el juego se queda donde estaba.");
    auto fondo = violet::Gold(); fondo.a = 0.10f;
    violet::Shape(vg, {104, 520, 1072, 64}, 8);
    nvgFillColor(vg, fondo); nvgFill(vg);
    nvgStrokeColor(vg, violet::Gold()); nvgStrokeWidth(vg, 1); nvgStroke(vg);
    nvgSave(vg);
    nvgIntersectScissor(vg, 124, 524, 1032, 56);
    gfx::drawText(vg, 124, 552, 19, violet::Gold(), aviso, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgRestore(vg);

    gfx::drawRect(vg, 30, 652, 1220, 1, violet::Line());
    const auto b = std::string(gfx::getButton(Button::B)) + TR("  Detener");
    gfx::drawText(vg, 1220, 684, 22, violet::Text(), b.c_str(), NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
}
} // namespace sphaira::ui

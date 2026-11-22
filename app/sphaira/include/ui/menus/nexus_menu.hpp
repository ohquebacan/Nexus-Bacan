// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/menus/menu_base.hpp"
#include "ui/scrolling_text.hpp"
#include "nexus/manager.hpp"
#include "nexus/mods.hpp"
#include "nexus/release.hpp"
#include "nexus/bacan_diagnostico.hpp"
#include <map>
#include <set>
#include <atomic>
namespace sphaira::ui::menu::nexusmenu {
struct Menu final : MenuBase {
    explicit Menu(u32 flags=MenuFlag_None);
    ~Menu();
    const char* GetShortTitle() const override {return "Nexus Manager";}
    void Update(Controller*,TouchInfo*) override;
    void Draw(NVGcontext*,Theme*) override;
private:
    enum class Page {Home,More,Installed,Files,Homebrew,Cleanup,Queue,Results,Mods,ModFolders};
    Page page=Page::Home;
    size_t selected{};
    bool usb_source{};
    u64 generation{};
    std::string path="/";
    std::vector<nexusapp::Item> files;
    std::vector<nexusapp::Game> games;
    // Nexus Bacán: filtro de Tus juegos (L/R). vista guarda índices de games.
    int filtro{};
    std::vector<size_t> vista;
    void ArmarVista();
    bool PasaFiltro(const nexusapp::Game&,int) const;
    // En el filtro SD la primera fila es «Mover varios al USB» (no es un juego).
    static constexpr size_t kVarios=~size_t(0);
    bool EnVarios() const{return selected<vista.size()&&vista[selected]==kVarios;}
    nexusapp::Game* Elegido(){return selected<vista.size()&&vista[selected]!=kVarios?&games[vista[selected]]:nullptr;}
    // Tus juegos: orden (0 como están, 1 más pesados, 2 menos usados, 3 nombre) y ocultar lo que no se mueve.
    int orden_tj{};bool ocultar_fijos{},prefs_cargadas{},uso_cargado{};
    std::map<u64,u32> uso;
    void CargarPrefs();void GuardarPrefs();void CargarUso();
    bool Visible(const nexusapp::Game&,int) const;
    void OrdenarYMostrar();
    void AbrirVarios();
    // Nexus Bacán: revisión automática de dónde está cada juego (en segundo plano).
    Thread det_thread{};
    bool det_running{};
    std::atomic_bool det_stop{};
    Mutex det_mutex{};
    std::vector<nexusapp::Game> det_out;
    std::vector<u64> det_ids;
    std::atomic<size_t> det_hechos{};
    static void DetWorker(void*);
    void IniciarDetalles();
    void DetenerDetalles();
    void RecogerDetalles();
    void LimpiarRestos();
    void AgregarPortsDelUsb();
    u64 RestosUsb() const;
    bool habia_restos{};
    // Nexus Bacán: juegos que se cerraron por el USB (informes de Atmosphère),
    // partes que la eShop dejó en la SD, revisar el disco y enviar un reporte.
    std::vector<nexusapp::diag::Cierre> cierres;
    u64 cierres_vistos{};
    void CargarCierres();
    size_t CierresNuevos() const;
    void VerCierres(bool solo_nuevos);
    void EnviarReporteOqb();
    void RevisarMiDisco();
    u64 SueltosSd(std::vector<u64>* ids=nullptr) const;
    void PasarSueltosAlUsb();
    bool habia_sueltos{};
    // Nexus Bacán, Inicio: «Moviendo estos N juegos liberas X GB». Un hilo revisa
    // en segundo plano cuánto ocupa cada juego en la SD y cuándo se abrió.
    struct SugJuego{u64 id{};u64 sd{};bool fuera{};u32 minutos{};bool minutos_ok{};};
    struct Sugerencia{int caso{};std::vector<u64> ids;u64 bytes{};bool por_usb{};std::vector<u64> candidatos;};
    std::vector<SugJuego> sug_juegos,sug_out;
    Thread sug_thread{};
    bool sug_running{},sug_intentada{},sug_cargado{};
    std::atomic_bool sug_stop{},sug_listo_hilo{},sug_pdm_ok{};
    bool sug_listo{};
    Mutex sug_mutex{};
    std::set<u64> sug_rechazados;
    std::map<u64,int> sug_iconos;
    unsigned sug_usb_antes{};
    int sug_caso{-1};
    u64 sug_jugando{};
    static void SugWorker(void*);
    static void RevisarSd(const std::atomic_bool& stop,std::vector<SugJuego>& out,bool& registro_ok,ui::ProgressBox* p);
    void IniciarSugerencia();
    void DetenerSugerencia();
    Sugerencia CalcularSugerencia() const;
    std::string NombreSug(u64 id) const;
    int IconoSug(u64 id);
    void AbrirLiberar(int orden=0);
    void MoverVarios(std::vector<u64> ids);
    std::vector<nexusapp::Placeholder> placeholders;
    std::vector<nexus::mods::Candidate> mods;
    std::string mod_folder="/atmosphere";
    void ModActions();
    void ReviewMod(const nexus::mods::Candidate&,bool);
    void BrowseMods();
    void RecoverMods();
    nexus::batch::Selection packages;
    std::shared_ptr<nexus::batch::Report> batch_result;
    std::string batch_source;
    std::map<std::string,int> icons;
    // «Un USB, varias consolas»: juegos que trae el USB y esta consola todavía no tiene.
    size_t por_agregar{};
    std::set<std::string> icon_checked;
    std::set<u64> title_requested;
    bool refresh_pending{};
    bool actions_dirty{true};
    bool startup_update_started{},startup_update_handled{};
    bool startup_usb_started{},startup_usb_handled{};
    ScrollingText row_text_scroll{},path_text_scroll{};
    bool title_service_ready{};
    struct IconJob {
        nexusapp::Game game;
        std::vector<u8> bytes;
        Result result{};
        std::atomic_bool done{};
        u64 started{};
        bool warned{};
    };
    std::unique_ptr<IconJob> icon_job;
    Thread icon_thread{};
    bool icon_thread_started{};
    static void ReadIconWorker(void*);
    void PollIcon();
    void QueueIcon(const nexusapp::Game&);
    void Activate();
    void Back();
    void Refresh();
    void ChooseSource(bool usb);
    void ChooseInstall(const nexusapp::Item&);
    void LaunchHomebrew(const nexusapp::Item&,u64 gen);
    void HomebrewActions(const nexusapp::Item&,u64 gen,bool usb=true);
    void CreateForwarder(const nexusapp::Item&,u64 gen,bool timing=false);
    void CreateSdTimingForwarder(const nexusapp::Item&);
    void RunProbe();
    void ChooseBatchDestination();
    void StartBatch(nexus::Target target,const std::vector<nexus::batch::Entry>& entries);
    void TogglePackage();
    void SelectAllPackages();
    void ReviewBatch();
    void SetupActions();
    void QueueDetails();
    void BatchResultDetails();
    void GameActions(bool primary_move=false);
    void ShowGameActions(const nexusapp::Game&);
    void BorrarDelUsb(const nexusapp::Game& game);
    void MoveGameOptions(const nexusapp::Game&,bool move,bool primary=false);
    void BeginTransfer(const nexusapp::Game&,nexus::Target source,nexus::Target target,bool move);
    void MoreOptions();
    void ActivateMore();
    void PortTransferOptions(const nexusapp::Game&,bool move);
    void RefreshBadges();
    void CleanupTargets();
    void Updates();
    void CheckForUpdates();
    bool PollStartupUpdate();
    bool PollUsbLibraryStartup();
    void OpenUsbRepair();
    void ShowUpdatePrompt(const nexus::updates::Release&);
    void RecoverUsbIndexes(u64 only_application=0);
    void ResumeInstalls();
    void TerminarMovimientos();
    void Reparar();
    void Report(Result,const std::string&);
    size_t Count() const;
};
}

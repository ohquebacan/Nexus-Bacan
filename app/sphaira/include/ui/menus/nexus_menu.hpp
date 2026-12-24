// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/sidebar.hpp"
#include "ui/menus/menu_base.hpp"
#include "ui/scrolling_text.hpp"
#include "ui/nexus_desliz.hpp"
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
    bool det_completo{};   // ya se sabe dónde está cada juego de la lista
    std::atomic_bool det_stop{};
    Mutex det_mutex{};
    std::vector<nexusapp::Game> det_out;
    std::vector<u64> det_ids;
    // Lo ya revisado en esta sesión: al volver a Tus juegos no se revisa de nuevo.
    std::map<u64,nexusapp::Game> det_cache;
    u64 abrir_juego{};   // al cargar Tus juegos, dejar elegido este juego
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
    struct SugJuego{u64 id{};u64 sd{};bool fuera{};u32 minutos{};bool minutos_ok{};bool port{};};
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
    static void RevisarSd(const std::atomic_bool& stop,std::vector<SugJuego>& out,bool& registro_ok,ui::ProgressBox* p,
                          std::atomic<u32>* hechos=nullptr,std::atomic<u32>* total=nullptr);
    // Avance de la revisión en segundo plano (para la barra de la tarjeta).
    std::atomic<u32> sug_hechos{0},sug_total{0};
    bool guia_revisada{};
    // Si se entra a «Pasar juegos al USB» antes de que termine la revisión: espera con barra.
    void EsperarRevision(int orden);
    void RecogerRevision();
    void IniciarSugerencia();
    void DetenerSugerencia();
    void RecogerDp();
    Sugerencia CalcularSugerencia() const;
    std::string NombreSug(u64 id) const;
    int IconoSug(u64 id);
    std::string NombreVisible(u64 id) const;
    void GuardarRevisionSd() const;
    void Portada(NVGcontext* vg,float x,float y,float s,u64 id,float radio);
    void AbrirLiberar(int orden=0);
    // Nexus Bacán, inicio nuevo: NSP/XCI del USB que todavía no están en el HOME
    // (los revisa el mismo hilo de la sugerencia). Una unidad es un archivo suelto
    // o la carpeta de un juego (base, actualización y DLC juntos).
    struct DpUnidad{std::string nombre,path;bool carpeta{};u64 id{};u64 bytes{};std::vector<std::string> extra;u64 tam{};std::vector<u8> icono;bool port{};};
    std::map<std::string,int> dp_img;  // ícono de cada NSP/XCI ya subido a la GPU
    std::vector<DpUnidad> dp_nuevos,dp_out;
    // Instalar: los juegos que hay en el USB, agrupados (base con sus actualizaciones y DLC).
    struct DpEnUsb{std::string nombre,ext;u64 id{};u64 bytes{};int act{},dlc{};bool base{},instalado{},en_home{};};
    std::vector<DpEnUsb> dp_usb,dp_usb_out;
    // Archivos › Para revisar y lo que tiene cada carpeta reciente (revisado en segundo plano).
    size_t medias_n{},medias_n_out{},ocultos_n{},ocultos_n_out{};u64 medias_b{},medias_b_out{};
    std::map<std::string,std::string> carpetas_info,carpetas_info_out;
    // Inicio › Tus juegos: los últimos jugados (ID y minutos desde que se jugó), del registro de la consola.
    std::vector<std::pair<u64,u32>> jugados,jugados_out;
    size_t juegos_consola{};std::atomic<size_t> juegos_consola_out{};
    std::set<std::string> dp_agregados,dp_agregados_hilo;
    u64 dp_gen{},dp_gen_out{};
    size_t dp_paquetes{},dp_paquetes_out{};
    bool dp_listo{},dp_ok_out{};
    std::atomic_bool dp_listo_hilo{};
    // Juegos que se juegan desde un NSP/XCI del USB (agregados con Direct Play).
    std::set<u64> dp_juegos,dp_juegos_out;
    bool dp_juegos_archivo{};
    size_t DpJugables() const;
    // Los que no están en el USB conectado: su archivo quedó en otro.
    std::vector<u64> dp_ids_hilo;std::set<u64> dp_fuera,dp_fuera_out;
    void GuardarJuegosDp(const std::set<u64>& nuevos,const std::string& tipo={},const std::map<u64,std::string>& nombres={});
    // «NSP» o «XCI» de cada juego sin instalar (para la etiqueta de Tus juegos).
    std::map<u64,std::string> dp_tipo;
    std::map<u64,std::string> dp_nombre;   // nombre guardado al agregar (para los que no traen datos)
    std::string TipoDp(const nexusapp::Game& g);
    void AdministrarUsb();
    static void EscanearUsb(const std::atomic_bool& stop,const std::set<std::string>& agregados,std::vector<DpUnidad>& out,u64& gen,size_t& paquetes,bool& ok,std::vector<DpEnUsb>* lista=nullptr,size_t* ocultos=nullptr);
    bool DpGrande() const{return !dp_nuevos.empty();}
    // Inicio: orden fijo; la fila 1 es la del USB.
    bool SlotEsUsb(size_t slot) const{return slot==1;}
    // Inicio: -1 = la lista; 0.. = dentro del panel (carpetas de Archivos o la cuadrícula de Más).
    int panel_sel{-1};
    bool PanelNavegable() const;
    bool PanelApagado(int i) const;
    void PanelMover(int dx,int dy);
    void PanelAbrir();
    void AbrirMas(size_t i);
    void DibujarPanelTusJuegos(NVGcontext*,const Vec4&);
    // Inicio en tablero: las tarjetas de Tus juegos y de NSP y XCI.
    void DibujarTarjetaJuegos(NVGcontext*,const Vec4&,bool focus);
    void DibujarTarjetaNsp(NVGcontext*,const Vec4&,bool focus);
    bool home_aviso{};
    size_t cifras_tj[3]{};bool cifras_ok{},cifras_leidas{};
    Desliz desliz_tj;  // «Tus juegos»: lista con desplazamiento suave
    // Filas de «Tus juegos» que se ven ahora, [primera, fin).
    std::pair<size_t,size_t> VisiblesTj() const;
    Vec4 FilaTj(size_t i) const;
    std::vector<Vec4> home_portadas;
    void DibujarPanelInstalar(NVGcontext*,const Vec4&);
    void DibujarPanelArchivos(NVGcontext*,const Vec4&);
    void DibujarPanelMas(NVGcontext*,const Vec4&);
    void GuardarAgregados(const std::vector<std::string>& paths);
    void AgregarNuevosAlHome();
    void InstalarPortsUsb(const std::vector<nexus::batch::Entry>& ports,u64 gen);
    void AbrirJugarUsb();
    // Los mismos juegos de Direct Play, como cartuchos (X en su tarjeta del Inicio).
    bool HayEstante() const{return selected==1&&panel_sel<0&&!dp_juegos.empty();}
    void AbrirEstante();
    u64 PesoDp(u64 id,const std::string& nombre) const;
    void DibujarJugarUsb(NVGcontext* vg,const Vec4& r,bool grande,bool focus);
    void DibujarLiberarSd(NVGcontext* vg,const Vec4& r,bool grande,bool focus);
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
    void ChooseSource(bool usb,u64 application_id=0,std::string game_name={},bool direct=false);
    void ChooseInstall(const nexusapp::Item&);
    void LaunchHomebrew(const nexusapp::Item&,u64 gen);
    void HomebrewActions(const nexusapp::Item&,u64 gen,bool usb=true);
    void CreateForwarder(const nexusapp::Item&,u64 gen,bool timing=false);
    // Direct Play (Nexus 0.2.55+): enlazar NSP/XCI del USB al HOME sin instalar.
    bool direct_nsp{};
    // Nexus Bacán: Instalar abre con los juegos encontrados (NSP/XCI/NSZ/XCZ) agrupados
    // por juego; las carpetas solo con X. encontrados va en paralelo a files.
    struct Encontrado{std::string juego;u8 tipo{};bool instalado{},primero{};};
    std::vector<Encontrado> encontrados;
    bool ver_carpetas{};
    bool VistaJuegos() const{return page==Page::Files&&!ver_carpetas&&!direct_nsp&&!package_game_id&&path=="/";}
    u64 package_game_id{};
    std::string package_game_name;
    void OpenDirectNsp();
    void LeavePackageBrowser();
    void AddPackageLinkAction(ui::Sidebar&,const std::vector<nexus::batch::Entry>&);
    bool CanLinkFolder() const;
    void ConfirmPackageLinks(const std::vector<nexus::batch::Entry>&,std::string folder={});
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

// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nexus/nx_Client.hpp"
#include "nexus/batch.hpp"
#include "nexus/install_diagnostics.hpp"
#include "nexus/transfer_report.hpp"
#include "nexus/move_checkpoint.hpp"
#include "yati/source/base.hpp"
#include "ui/progress_box.hpp"
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace sphaira::yati {struct InstallOutcome;}
namespace sphaira::nexusapp {
using nexus::Target;
struct Item { std::string name, path; u64 size{}; bool directory{}; };
struct Game {
    u64 id{};
    std::string name;
    std::array<u64,3> bytes{};
    bool location_checked{};
    // Nexus Bacán: contenidos que el registro da por instalados pero cuyo archivo falta o no cuadra.
    std::uint32_t faltan{};
    std::uint64_t bytes_faltan{};
    // El juego va al USB (según la tabla de ubicaciones) pero el USB no está conectado.
    bool usb_sin_conectar{};
    // Hay un USB conectado, pero no es donde está este juego (o su port).
    bool otro_usb{};
    // El juego base o su actualización están completos en algún lugar conectado. Con esto,
    // un DLC que falte no hace pasar todo el juego por ausente o de otro USB.
    bool programa_presente{};
    // Partes registradas cuyos archivos no están completos en ningún lugar conectado.
    struct Ausente{u64 id{};NcmContentMetaType tipo{};};
    std::vector<Ausente> ausentes;
    // Un acceso a un port del USB está instalado en la consola: cuenta el port, no el acceso.
    bool EnOtroUsb() const{return otro_usb&&(usb_forwarder||(!bytes[0]&&!bytes[1]&&!programa_presente));}
    // Bytes de copias a medias en cada lugar (SD, consola, USB): restos de un movimiento cancelado.
    std::array<u64,3> restos{};
    // El juego base está solo en el USB, pero su actualización o DLC quedó completo
    // solo en la SD (lo instaló la eShop): cuánto ocupa y cuántas partes son.
    u64 sueltos_sd{};
    std::uint32_t sueltos_sd_n{};
    // Read-only inventory details never authorize moving or deleting content.
    std::array<u64,3> installed_bytes{};
    std::array<bool,3> size_known{};
    std::string display_version;
    u32 base_version{},update_version{};
    bool has_base{},has_update{};
    size_t dlc_count{};
    std::string location_hint; // Physical presence only; never authorizes deletion.
    int badge_state{-1}; // unknown=-1, no USB=0, USB program=1, USB forwarder=2
    bool usb_forwarder{};
    bool forwarder_migratable{};
    unsigned forwarder_address_space{3};
    std::string forwarder_usb_path,forwarder_args;
    bool icon_pending{};
    // NRO rows never enter NS/NCM operations; paths are their cache identity.
    std::string homebrew_path,forwarder_path;
    u64 generation{},file_size{},icon_offset{},icon_size{};
    std::string CacheKey() const {return homebrew_path.empty()?std::to_string(id):"usb:"+homebrew_path;}
};
struct Placeholder { Target target{}; NcmPlaceHolderId id{}; s64 size{}; u64 generation{}; };
Result OpenStorage(Target target, NcmContentStorage& cs, u64* generation = nullptr);
Result ReadContent(Target target, NcmContentStorage& cs, const NcmContentId& id,
    u64 generation, u64 offset, void* buffer, size_t size);
Result ListFiles(bool usb, const std::string& path, std::vector<Item>& items, u64& generation);
bool IsUsbPackageGameFolder(std::string_view folder);
Result LinkUsbPackageFolder(ui::ProgressBox* progress,u64 generation,const std::string& folder,std::string& detail,u64 expected_application=0,bool quick_link=false);
Result LinkUsbPackages(ui::ProgressBox* progress,u64 generation,const std::vector<std::string>& paths,std::string& detail,u64 expected_application=0,bool quick_link=false);
Result LinkUsbPackage(ui::ProgressBox* progress,u64 generation,const std::string& path,std::string& detail);
Result Install(ui::ProgressBox* progress, bool usb_source, u64 source_generation, const std::string& path, Target target,u64 destination_generation=0,nexus::install::Diagnostic* diagnostic=nullptr,yati::InstallOutcome* outcome=nullptr,bool reuse_existing_usb_only=false);
Result InstallBatch(ui::ProgressBox* progress,bool usb_source,u64 source_generation,nexus::batch::Report& report,bool reuse_existing_usb_only=false);
Result ScanGames(ui::ProgressBox* progress, std::vector<Game>& games);
Result InspectGame(ui::ProgressBox* progress,u64 application,Game& game);
Result InspectGameQuiet(u64 application,Game& game);
Result RefreshHomeBadgeFor(u64 application);
// Nexus Bacán: archivos sueltos en el USB de copias a medias (movimientos cancelados)
// de juegos que tienen una copia completa en la SD o la consola.
struct RestoUsb { u64 app{}; NcmContentId id{}; u64 size{}; std::string ruta; u64 generation{}; };
Result BuscarRestosUsb(ui::ProgressBox* p,std::vector<RestoUsb>& restos);
Result BorrarRestosUsb(ui::ProgressBox* p,const std::vector<RestoUsb>& restos,size_t& borrados,u64& bytes);
// Nexus Bacán: borrar un juego del USB. HOME › Borrar programa solo lo quita del
// registro (los archivos siguen en el USB y Nexus ofrece volver a agregarlo).
// BorrarFamiliaUsb borra del USB los archivos de un juego que esta consola ya no
// tiene (juego, actualizaciones y DLC), salvo los que use otro juego o la tabla
// de ubicaciones. BorrarJuegoUsb hace primero lo mismo que HOME (las partidas
// no se tocan) y después eso. `en_uso`: archivos que se dejaron por estar en uso.
struct BorradoUsb { size_t borrados{}, en_uso{}; u64 bytes{}; };
Result BorrarFamiliaUsb(ui::ProgressBox* p,u64 application,BorradoUsb& out);
// Borra solo la copia del USB de un juego que esta consola también tiene. Se queda
// todo archivo que la consola lee del USB o que comparte otro juego del USB.
Result BorrarCopiaUsb(ui::ProgressBox* p,u64 application,BorradoUsb& out);
Result BorrarJuegoUsb(ui::ProgressBox* p,u64 application,BorradoUsb& out);
Result RefreshHomeBadges(ui::ProgressBox* progress);
Result CopyGame(ui::ProgressBox* progress, u64 app_id, Target source,Target destination,CopyReport* report=nullptr);
Result RemoveVerifiedSource(ui::ProgressBox* progress, u64 app_id, Target source,Target destination,RemovalReport& report);
Result ResumeMove(ui::ProgressBox*,const MoveCheckpoint&,TransferReport&);
Result TransferGame(ui::ProgressBox* progress, u64 app_id, Target source,Target destination,bool move,TransferReport& report);
// Finish an interrupted move from its saved checkpoint (Reparar). Rechecks everything first.
Result ResumeMove(ui::ProgressBox* progress,const MoveCheckpoint& checkpoint,TransferReport& report);
Result ScanPlaceholders(ui::ProgressBox* progress, Target target, std::vector<Placeholder>& result);
Result RemovePlaceholder(const Placeholder& item);
std::string HexId(const void* id, size_t size = 16);
std::string Locations(const Game& game);

// Scratch storage is unregistered, uniquely owned and destroyed after the parser.
class MetadataStage {
    NcmContentStorage cs{};
    NcmPlaceHolderId id{};
    bool owned{};
public:
    ~MetadataStage();
    Result Open(const std::string& usb_common_path, fs::FsPath& native_path);
    Result OpenRange(u64 size, const std::function<Result(u64,void*,size_t)>& read, fs::FsPath& native_path);
};
}

// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <set>
#include <string>
#include <vector>
#include "nexus/usb_import_scan.hpp"
#include <memory>
namespace sphaira::nexusapp {
struct UsbImportResult {
    std::vector<std::string> entries;
    std::vector<uint64_t> entry_applications;
    size_t imported{},skipped{};
    size_t failed{};   // de lo skipped, lo que se intentó y no se pudo (no lo desmarcado ni lo que ya estaba)
    Result result{};
    bool restart{},pending{},rolled_back{};
    std::string detail,report_path;
};
Result UsbImportSystemIdentity(std::array<u8,32>& out);
Result UsbImportPending(bool& pending);
Result ImportUsbLibrary(ui::ProgressBox*,const UsbImportScan&,UsbImportResult&,bool quick_pc_import=false,const std::set<u64>* excluir=nullptr);
Result RestoreUsbImport(ui::ProgressBox*,UsbImportResult&);
void DisplayUsbImport();
void DisplayUsbPrepare();
// Nexus Bacán: los ports con forwarder (carpeta .nro) no son juegos registrados.
// El menú principal los conoce: abre «Ports del USB» y da sus nombres para
// mostrarlos en «Llevar el USB a otra consola».
extern std::function<void()> g_ports_usb;
extern std::function<std::vector<std::string>()> g_ports_en_usb;
// Nexus Bacán, Inicio: «Liberar espacio en la SD». Filas propuestas ya marcadas;
// X llama a `mover` con los marcados (en orden) y los propuestos que se desmarcaron.
// Maqueta «Elegir qué mover»: todos los juegos de la SD, ordenados por peso, por
// uso o propuestos primero, con la barra de lo que cabe y «marcar en lote».
struct FilaLiberar{u64 id{};std::string nombre,motivo;u64 bytes{};bool propuesto{},movible{true};u32 minutos{};bool minutos_ok{};std::string aviso;};
void DisplayLiberarSd(std::vector<FilaLiberar> filas,s64 sd_libre,u64 usb_libre,bool registro_ok,int orden,
    std::function<void(std::vector<u64> mover,std::vector<u64> rechazados)> mover);
bool PrepararAlMover();
void FijarPrepararAlMover(bool si);
void DisplaySharedUsbLibrary();
void DisplayPcUsbImport(u64 only_application=0);
bool DispatchPcRemovals();
void AddPcGames(std::shared_ptr<UsbImportScan> scan);
}

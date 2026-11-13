// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <set>
#include <string>
#include <vector>
#include "nexus/usb_import_scan.hpp"
namespace sphaira::nexusapp {
struct UsbImportResult {
    std::vector<std::string> entries;
    size_t imported{},skipped{};
    Result result{};
    bool restart{},pending{},rolled_back{};
    std::string detail,report_path;
};
Result UsbImportPending(bool& pending);
Result ImportUsbLibrary(ui::ProgressBox*,const UsbImportScan&,UsbImportResult&,const std::set<u64>* excluir);
Result RestoreUsbImport(ui::ProgressBox*,UsbImportResult&);
void DisplayUsbImport();
void DisplayUsbPrepare();
// Nexus Bacán: los ports con forwarder (carpeta .nro) no son juegos registrados.
// El menú principal los conoce: abre «Ports del USB» y da sus nombres para
// mostrarlos en «Llevar el USB a otra consola».
extern std::function<void()> g_ports_usb;
extern std::function<std::vector<std::string>()> g_ports_en_usb;
bool PrepararAlMover();
void FijarPrepararAlMover(bool si);
}

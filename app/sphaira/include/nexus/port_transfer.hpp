// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include "nexus/manager.hpp"
#include "nexus/port_transfer_core.hpp"
namespace sphaira::nexusapp {
Result PreparePortTransfer(ui::ProgressBox*,const Game&,bool move,nexus::port::Plan&,std::string& detail);
// Nexus Bacán: apps del sistema y herramientas que tienen que quedarse en la SD
// (el HBmenu de la raíz lo usa el Álbum; las herramientas buscan sus archivos en
// la SD). Devuelve true y el motivo si no se debe pasar al USB.
bool PortProtegido(const std::string& nro,std::string& motivo);
// Por debajo de esto un «port» casi seguro es una app o herramienta.
inline constexpr std::uint64_t PortMinimoBytes=64ull*1024*1024;
// Nexus Bacán: cuánto ocupa en la SD un port que se puede pasar al USB (para las
// sugerencias de Inicio). false si no es un port movible desde la SD.
bool PortEnSdBytes(const Game&,const std::atomic_bool& stop,std::uint64_t& bytes,std::vector<std::string>* carpetas=nullptr);
Result InspectPortFiles(ui::ProgressBox*,nexus::port::Plan&,std::string& detail);
Result TransferPort(ui::ProgressBox*,const nexus::port::Plan&,nexus::port::Report&);
std::string PortTransferPreview(const nexus::port::Plan&);
}

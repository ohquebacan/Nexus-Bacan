// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: pack de iconos. Generado por oqb-usb/iconos/iconos.py; no editar a mano.
// Lienzo 96x96, solo trazo (toma el color del tema).
#pragma once
#include "ui/nexus_icons.hpp"
namespace sphaira::ui::nexusview {
template<class Painter> void PaintIconBacan(Painter& p,MenuIcon icon) {
    switch(icon) {
    case MenuIcon::Installed: // Instalados
        p.Path({{32,22},{32,12},{80,12},{80,70},{68,70}},false);
        p.Rect(16,22,52,64,7);
        p.Path({{35,42},{35,68},{56,55}},true);
        break;
    case MenuIcon::HomeLibrary: // Tus juegos
        p.Path({{32,22},{32,12},{80,12},{80,70},{68,70}},false);
        p.Rect(16,22,52,64,7);
        p.Path({{35,42},{35,68},{56,55}},true);
        break;
    case MenuIcon::HomeInstall: // Instalar
        p.Path({{48,10},{48,52}},false);
        p.Path({{32,37},{48,53},{64,37}},false);
        p.Path({{12,58},{12,84},{84,84},{84,58}},false);
        p.Path({{12,58},{30,58},{35,68},{61,68},{66,58},{84,58}},false);
        break;
    case MenuIcon::FileManager: // Archivos
        p.Path({{10,26},{10,80},{86,80},{86,34},{46,34},{38,22},{10,22}},true);
        p.Path({{28,50},{64,50}},false);
        p.Path({{56,43},{64,50},{56,57}},false);
        p.Path({{68,67},{32,67}},false);
        p.Path({{40,60},{32,67},{40,74}},false);
        break;
    case MenuIcon::Folder: // Carpeta
        p.Path({{10,26},{10,80},{86,80},{86,34},{46,34},{38,22},{10,22}},true);
        break;
    case MenuIcon::More: // Más
        p.Rect(12,12,30,30,7);
        p.Rect(54,12,30,30,7);
        p.Rect(12,54,30,30,7);
        p.Path({{69,55},{69,83}},false);
        p.Path({{55,69},{83,69}},false);
        break;
    case MenuIcon::MorePc: // Pasar a la PC
        p.Rect(16,14,64,44,6);
        p.Path({{10,68},{86,68},{90,80},{6,80}},true);
        p.Path({{32,30},{62,30}},false);
        p.Path({{56,24},{62,30},{56,36}},false);
        p.Path({{64,43},{34,43}},false);
        p.Path({{40,37},{34,43},{40,49}},false);
        break;
    case MenuIcon::MoreCartridge: // Cartuchos
        p.Path({{22,10},{60,10},{74,24},{74,86},{22,86}},true);
        p.Rect(32,22,30,30,4);
        p.Path({{33,70},{33,78}},false);
        p.Path({{42,70},{42,78}},false);
        p.Path({{51,70},{51,78}},false);
        p.Path({{60,70},{60,78}},false);
        break;
    case MenuIcon::Homebrew: // Apps homebrew
        p.Rect(8,14,80,68,8);
        p.Path({{8,30},{88,30}},false);
        p.Dot(18,22,2.6);
        p.Dot(27,22,2.6);
        p.Dot(36,22,2.6);
        p.Path({{24,46},{37,56},{24,66}},false);
        p.Path({{45,66},{66,66}},false);
        break;
    case MenuIcon::MoreSave: // Respaldos
        p.Arc(48,48,36,-30,250);
        p.Path({{23.9,11},{35.7,14.2},{28.7,24.2}},false);
        p.Rect(34,32,28,32,4);
        p.Path({{41,32},{41,42},{55,42},{55,32}},false);
        break;
    case MenuIcon::Mods: // Mods
        p.Path({{18,30},{37,30}},false);
        p.Arc(46,30,9,180,360);
        p.Path({{55,30},{76,30},{76,47}},false);
        p.Arc(76,56,9,270,450);
        p.Path({{76,65},{76,84},{18,84},{18,30}},false);
        break;
    case MenuIcon::MoreHelp: // Ayuda
        p.Circle(48,48,38);
        p.Arc(48,38,12,180,405);
        p.Path({{56.5,46.5},{48,54},{48,60}},false);
        p.Dot(48,71,3.6);
        break;
    case MenuIcon::Sd: // Tarjeta SD
        p.Path({{34,10},{76,10},{76,86},{20,86},{20,24}},true);
        p.Path({{38,18},{38,32}},false);
        p.Path({{49,18},{49,32}},false);
        p.Path({{60,18},{60,32}},false);
        break;
    case MenuIcon::Usb: // USB
        p.Rect(28,36,40,52,7);
        p.Rect(35,10,26,26,3);
        p.Rect(40,18,6,7,1);
        p.Rect(50,18,6,7,1);
        break;
    case MenuIcon::Cleanup: // Limpiar
        p.Path({{12,24},{84,24}},false);
        p.Path({{36,24},{39,13},{57,13},{60,24}},false);
        p.Path({{20,24},{26,86},{70,86},{76,24}},false);
        p.Path({{39,40},{40,72}},false);
        p.Path({{57,40},{56,72}},false);
        break;
    }
}
}

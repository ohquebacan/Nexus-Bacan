// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: diagnóstico para la gente, no para el log.
//  - Cierres: juegos que se cerraron por un error del USB de Nexus (módulo 140),
//    leídos de los informes de Atmosphère, con una explicación en palabras.
//  - Disco: modelo, conexión (USB 2 o 3), velocidad y fallos del disco, a partir
//    del estado que publica Nexus más una prueba de lectura que no escribe nada.
//  - Reporte: un diagnóstico de texto que se manda, con permiso, al bot de OQB.
#pragma once
#include "ui/progress_box.hpp"
#include <switch.h>
#include <string>
#include <vector>

namespace sphaira::nexusapp::diag {

// Módulo de los errores del USB de Nexus (2140-xxxx).
constexpr u32 ModuloUsb = 140;

struct Cierre {
    u64 programa{};   // id del programa que se cerró (para el nombre: programa & ~0xF)
    u64 cuando{};     // segundos desde 1970, del nombre del informe
    u32 resultado{};  // valor del Result (módulo 140)
    std::string archivo;
};

// Cierres de juegos por el USB, del más nuevo al más viejo (como mucho 20).
// Solo lee los informes; nunca los borra.
Result BuscarCierresUsb(std::vector<Cierre>& out);
// Hasta qué informe ya se avisó (para no repetir el aviso de Inicio).
u64 CierresVistosHasta();
void MarcarCierresVistos(u64 cuando);
// Explicación en palabras de un error del USB, con lenguaje de probabilidad.
std::string ExplicarCierre(u32 resultado);
// «hace 2 h», «hace 3 días»…
std::string Hace(u64 cuando);

struct Disco {
    bool estado_leido{}, conectado{};
    std::string modelo, sistema;
    u32 paquete{};                    // 1024 = USB 3, 512 = USB 2
    double lectura_promedio{}, escritura_promedio{};  // MB/s desde que encendió
    double lectura_prueba{};          // MB/s de la prueba de ahora (0 = no se pudo)
    u64 bytes_prueba{};
    u64 fallos_transporte{}, reconexiones{}, fallos_keepalive{}, fallos_reposo{};
    u64 libre{}, total{};
    bool problemas{};
};
// Lee el estado del USB y hace una prueba de lectura (no escribe nada).
Result RevisarDisco(ui::ProgressBox* p, Disco& out);
std::string TextoDisco(const Disco& d);

// Arma el diagnóstico (estado del USB, últimos cierres, final de nexus.log) y lo
// manda al bot de OQB. `mensaje` es lo que estaba haciendo la persona (15+ letras).
Result EnviarReporte(ui::ProgressBox* p, const std::string& version, const std::string& mensaje,
                     const std::string& contacto, std::string& detalle);
// Huella del USB antes de instalar o mover: con qué conexión se empezó y cuántos
// cortes llevaba. Si al fallar cambió, el disco se desconectó a mitad de camino.
struct HuellaUsb { bool leida{}; u64 generacion{}; u64 cortes{}; };
HuellaUsb TomarHuella();
// La explicación para la persona si hay señales de que el USB se cortó durante la
// operación (por el error o por la huella); vacía si no hay ninguna.
std::string ExplicarCorteUsb(const HuellaUsb& antes, Result rc);

// Lo que se va a mandar, para mostrarlo antes de pedir permiso.
std::string QueSeEnvia();

} // namespace sphaira::nexusapp::diag

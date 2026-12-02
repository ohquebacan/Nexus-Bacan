// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: textos de Nexus en español.
#pragma once
#include <string_view>
namespace sphaira::traduccion {
// Carga la tabla del idioma activo y conecta la traducción al dibujo de texto.
// En un idioma sin tabla deja todo como está.
void Iniciar();
// La tabla de Nexus Bacán ya traduce este texto en inglés al dibujarlo. Los
// textos "…"_nx del Nexus oficial que estén en nuestra tabla se dejan en inglés
// para que salgan con nuestra traducción; los demás usan la traducción oficial.
bool Tiene(std::string_view en);
}

// Textos propios de Nexus Bacán, escritos en español en el código. TR("…")
// devuelve la frase en el idioma de la app, según
// romfs:/i18n/nexus_propio_<idioma>.tsv (español<TAB>traducción). En español,
// o si la frase no está en la tabla, devuelve el mismo texto. Un idioma sin
// tabla propia usa la de inglés. Se traduce cada parte antes de armar la frase,
// así los textos armados por partes salen bien en cualquier idioma.
// format_arg: el compilador sigue revisando los %… contra el texto en español.
const char* TR(const char* es) __attribute__((format_arg(1)));

// Aviso cuando se intenta abrir sin instalar un port (ID que no es 0100…).
// Lo usan yati (al enlazar) y el menú (para ofrecer «Instalar al USB»).
#define NEXUS_AVISO_PORT "Parece un port o un juego casero (su ID no empieza en 0100). Esos no se pueden abrir sin instalar: lo más probable es que se queden cargando en el HOME. Instálalo al USB desde «Instalar» y abrirá normal."

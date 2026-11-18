// SPDX-License-Identifier: GPL-3.0-or-later
// Nexus Bacán: textos de Nexus en español.
#pragma once
namespace sphaira::traduccion {
// Carga la tabla del idioma activo y conecta la traducción al dibujo de texto.
// En un idioma sin tabla deja todo como está.
void Iniciar();
}

// Textos propios de Nexus Bacán, escritos en español en el código. TR("…")
// devuelve la frase en el idioma de la app, según
// romfs:/i18n/nexus_propio_<idioma>.tsv (español<TAB>traducción). En español,
// o si la frase no está en la tabla, devuelve el mismo texto. Un idioma sin
// tabla propia usa la de inglés. Se traduce cada parte antes de armar la frase,
// así los textos armados por partes salen bien en cualquier idioma.
// format_arg: el compilador sigue revisando los %… contra el texto en español.
const char* TR(const char* es) __attribute__((format_arg(1)));

// SPDX-License-Identifier: GPL-3.0-or-later
#include "nexus_insignia.hpp"
#include "nexus/badge_pixels.hpp"
#include "image.hpp"
#include <switch.h>
#include <mutex>
#include <vector>

namespace sphaira::insignia {
namespace {
std::mutex g_mutex;
bool g_cargada = false;
std::vector<std::uint8_t> g_256, g_174;

bool Cargar(const char* ruta, bool romfs) {
    const bool montado = romfs && R_SUCCEEDED(romfsInit());
    if (romfs && !montado) return false;
    auto img = ImageLoadFromFile(fs::FsPath{ruta});
    if (montado) romfsExit();
    if (img.data.empty() || img.w <= 0 || img.h <= 0) return false;
    if (img.data.size() != std::size_t(img.w) * img.h * 4) return false;
    if (img.w != 256 || img.h != 256) {
        img = ImageResize(img.data, img.w, img.h, 256, 256);
        if (img.data.size() != 256u * 256 * 4) return false;
    }
    g_256 = img.data;
    auto chico = ImageResize(g_256, 256, 256, 174, 174);
    if (chico.data.size() != 174u * 174 * 4) return false;
    g_174 = std::move(chico.data);
    return true;
}
}

void Precargar() {
    std::lock_guard lock(g_mutex);
    if (g_cargada) return;
    g_cargada = Cargar("/config/nexusmanager/insignia-usb.png", false) || Cargar("romfs:/insignia-usb.png", true);
}

bool Aplicar(std::uint8_t* rgba, std::size_t bytes, unsigned size) {
    if (!rgba || (size != 256 && size != 174) || bytes != std::size_t(size) * size * 4) return false;
    const std::vector<std::uint8_t>* capa = nullptr;
    {
        std::lock_guard lock(g_mutex);
        if (g_cargada) capa = size == 256 ? &g_256 : &g_174;
    }
    if (!capa) return nexus_badge::Overlay(rgba, bytes, size);
    // Mezcla «encima» con el alfa del PNG; el icono queda opaco.
    for (std::size_t i = 0; i < bytes; i += 4) {
        const unsigned a = (*capa)[i + 3];
        if (!a) continue;
        for (int k = 0; k < 3; ++k)
            rgba[i + k] = std::uint8_t(((*capa)[i + k] * a + rgba[i + k] * (255 - a) + 127) / 255);
    }
    return true;
}
}

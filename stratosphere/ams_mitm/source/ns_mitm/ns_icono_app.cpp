// SPDX-License-Identifier: GPL-2.0-only
#include <stratosphere.hpp>
#include "ns_icono_app.hpp"
#include "../amsmitm_fs_utils.hpp"
#include "../amsmitm_initialization.hpp"
#include "../usb_mitm/usb_system_power.hpp"

namespace ams::mitm::ns {
namespace {
    // Nexus Bacán anota aquí el id de su acceso cuando cambia el color de su
    // ícono. Con la app abierta, la fila de inicio del HOME no recarga ese
    // ícono; al cerrarse, se publica su registro con otro evento y luego con el
    // suyo (mismos contenidos), y el HOME lo vuelve a pedir.
    constexpr const char Marca[] = "/atmosphere/usb_badges/refrescar-home.txt";
    constexpr const char MarcaAms[] = "/usb_badges/refrescar-home.txt";

    struct Registro { u64 id; u8 evento; u8 atributos; u8 relleno[6]; u64 actualizado; };
    static_assert(sizeof(Registro) == 0x18);
    struct Contenido { u8 datos[0x18]; };

    constexpr u8 Instalado = 0x3, Actualizado = 0xA;

    alignas(os::ThreadStackAlignment) constinit u8 g_pila[0x2000];
    constinit os::ThreadType g_hilo;
    constinit Registro g_pagina[32];
    constinit Contenido g_contenidos[16];

    bool LeerMarca(u64 &id) {
        FsFile f{};
        if (R_FAILED(mitm::fs::OpenSdFile(std::addressof(f), Marca, FsOpenMode_Read))) return false;
        ON_SCOPE_EXIT { fsFileClose(std::addressof(f)); };
        char b[24]{}; u64 leidos{};
        if (R_FAILED(fsFileRead(std::addressof(f), 0, b, sizeof(b) - 1, FsReadOption_None, std::addressof(leidos)))) return false;
        id = 0;
        for (u64 i = 0; i < leidos; ++i) {
            const char c = b[i];
            u64 v;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
            else break;
            id = (id << 4) | v;
        }
        return id != 0;
    }

    Result Refrescar(u64 id) {
        ::Service ns{};
        R_TRY(smGetService(std::addressof(ns), "ns:am2"));
        ON_SCOPE_EXIT { serviceClose(std::addressof(ns)); };
        ::Service am{};
        R_TRY(serviceDispatch(std::addressof(ns), 7996, .out_num_objects = 1, .out_objects = std::addressof(am)));
        ON_SCOPE_EXIT { serviceClose(std::addressof(am)); };

        bool encontrado = false; u8 evento = Instalado;
        s32 desde = 0, cuantos = 0;
        do {
            R_TRY(serviceDispatchInOut(std::addressof(am), 0, desde, cuantos,
                .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
                .buffers = { { g_pagina, sizeof(g_pagina) } }));
            if (cuantos < 0 || cuantos > 32) R_SUCCEED();
            for (s32 i = 0; i < cuantos; ++i) {
                if (g_pagina[i].id == id) { evento = g_pagina[i].evento; encontrado = true; break; }
            }
            desde += cuantos;
        } while (!encontrado && cuantos == 32 && desde < 16384);
        R_SUCCEED_IF(!encontrado);

        const struct { u64 desde; u64 id; } in17 = { 0, id };
        s32 n = 0;
        R_TRY(serviceDispatchInOut(std::addressof(am), 17, in17, n,
            .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
            .buffers = { { g_contenidos, sizeof(g_contenidos) } }));
        R_SUCCEED_IF(n <= 0 || n > 16);

        const auto invalidar = [&] { (void)serviceDispatchIn(std::addressof(am), 404, id); };
        const auto publicar = [&](u8 ev) {
            const struct { u8 ev; u8 relleno[7]; u64 id; } in = { ev, {}, id };
            return serviceDispatchIn(std::addressof(am), 16, in,
                .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
                .buffers = { { g_contenidos, sizeof(Contenido) * n } });
        };
        invalidar();
        (void)publicar(evento == Instalado ? Actualizado : Instalado);
        invalidar();
        // El HOME junta los cambios seguidos del registro: si vuelve al evento
        // de siempre enseguida, no ve diferencia y no recarga el ícono.
        os::SleepThread(TimeSpan::FromMilliSeconds(1500));
        const Result rc = publicar(evento);
        invalidar();
        R_RETURN(rc);
    }

    void Hilo(void *) {
        mitm::WaitInitialized();
        while (true) {
            os::SleepThread(TimeSpan::FromSeconds(1));
            const usb_storage::system_power::BackgroundActivity actividad;
            if (!actividad) continue;
            u64 id = 0;
            if (!LeerMarca(id)) continue;
            os::ProcessId pid{};
            if (R_SUCCEEDED(::ams::pm::dmnt::GetProcessId(std::addressof(pid), ncm::ProgramId{id}))) continue; // sigue abierta
            // Recién cerrada la app, el HOME aún no vuelve al frente e ignora el
            // aviso: se espera a que esté quieto.
            os::SleepThread(TimeSpan::FromSeconds(3));
            (void)Refrescar(id);
            (void)mitm::fs::DeleteAtmosphereSdFile(MarcaAms);
        }
    }
}

void IniciarIconoApp() {
    if (R_SUCCEEDED(os::CreateThread(std::addressof(g_hilo), Hilo, nullptr, g_pila, sizeof(g_pila), os::GetThreadCurrentPriority(os::GetCurrentThread())))) {
        os::StartThread(std::addressof(g_hilo));
    }
}

}

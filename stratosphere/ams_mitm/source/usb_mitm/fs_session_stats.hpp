/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <atomic>
#include <cstdint>

/* OQB: cuántas sesiones de fsp-srv tiene abiertas ams_mitm. fs aborta con
 * 2011-0102 (OutOfSessionMemory) cuando se queda sin sesiones, y con Nexus eso
 * pasaba al lanzar un servicio en segundo plano (Switube, SpotiBacán). */
namespace ams::mitm::usb_storage::fs_sessions {
    struct Gauge {
        std::atomic<uint32_t> now{}, max{};
        void Up() {
            const uint32_t v = now.fetch_add(1) + 1;
            uint32_t m = max.load();
            while (v > m && !max.compare_exchange_weak(m, v)) { }
        }
        void Down() { now.fetch_sub(1); }
    };

    inline Gauge mitm_clients;   /* sesiones de clientes interceptadas (cada una reenvía a fs) */
    inline Gauge diag_private;   /* conexiones privadas de los registros de Nexus */
    inline std::atomic<uint64_t> diag_publishes{};

    /* Vive como miembro de FsMitmService: cuenta mientras exista la sesión. */
    struct ClientCounter {
        ClientCounter() { mitm_clients.Up(); }
        ~ClientCounter() { mitm_clients.Down(); }
        ClientCounter(const ClientCounter &) = delete;
        ClientCounter &operator=(const ClientCounter &) = delete;
    };
}

/* Copyright (c) Atmosphere-NX contributors. SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <stratosphere.hpp>
#include "fs_session_stats.hpp"

namespace ams::mitm::usb_storage::impl {

    /* Owned exclusively by the post-boot trace writer. Do not use fsInitialize,
     * fsGetServiceSession, or the process-global mounted SD filesystem here:
     * those use ams_mitm's shared, single-slot libnx FS session pool.
     * OQB: the private connection is its OWN domain. Non-domain, every file
     * opened here cost fs a whole new session; with fs near its limit (USB
     * content + a background sysmodule) that made fs abort with 2011-0102.
     * Native FS/SD can still block; this is not an out-of-band crash logger. */
    class TraceFileSystem {
        private:
            Service m_root{};
            FsFileSystem m_sd{};

            void Close() {
                if (serviceIsActive(std::addressof(m_sd.s))) fsFsClose(std::addressof(m_sd));
                m_sd = {};
                if (serviceIsActive(std::addressof(m_root))) {
                    serviceClose(std::addressof(m_root));
                    fs_sessions::diag_private.Down();
                }
                m_root = {};
            }

            Result Initialize() {
                R_SUCCEED_IF(serviceIsActive(std::addressof(m_sd.s)));
                Close();
                os::NativeHandle handle{};
                R_TRY(sm::GetServiceHandle(std::addressof(handle), sm::ServiceName::Encode("fsp-srv")));
                serviceCreate(std::addressof(m_root), handle);
                fs_sessions::diag_private.Up();
                auto guard = SCOPE_GUARD { Close(); };

                /* Match libnx FS initialization's caller identity. */
                const u64 pid_placeholder = 0;
                R_TRY(serviceDispatchIn(std::addressof(m_root), 1, pid_placeholder, .in_send_pid = true));
                R_TRY(serviceConvertToDomain(std::addressof(m_root)));
                R_TRY(serviceDispatch(std::addressof(m_root), 18,
                    .out_num_objects = 1, .out_objects = std::addressof(m_sd.s)));
                guard.Cancel();
                R_SUCCEED();
            }

            Result DeleteIfPresent(const char *path) {
                const Result result = fsFsDeleteFile(std::addressof(m_sd), path);
                R_SUCCEED_IF(ams::fs::ResultPathNotFound::Includes(result));
                R_RETURN(result);
            }

        public:
            TraceFileSystem() = default;
            TraceFileSystem(const TraceFileSystem &) = delete;
            TraceFileSystem &operator=(const TraceFileSystem &) = delete;
            ~TraceFileSystem() { Close(); }

            Result Publish(const void *data, size_t size) {
                R_TRY(Initialize());
                fs_sessions::diag_publishes.fetch_add(1);
                constexpr const char *Directory = "/atmosphere/logs";
                constexpr const char *Temporary = "/atmosphere/logs/usb_loader_trace.txt.tmp";
                constexpr const char *Final = "/atmosphere/logs/usb_loader_trace.txt";
                const Result directory_result = fsFsCreateDirectory(std::addressof(m_sd), Directory);
                R_UNLESS(R_SUCCEEDED(directory_result) || ams::fs::ResultPathAlreadyExists::Includes(directory_result), directory_result);
                R_TRY(DeleteIfPresent(Temporary));
                R_TRY(fsFsCreateFile(std::addressof(m_sd), Temporary, static_cast<s64>(size), 0));
                {
                    FsFile file{};
                    R_TRY(fsFsOpenFile(std::addressof(m_sd), Temporary, FsOpenMode_Write, std::addressof(file)));
                    ON_SCOPE_EXIT { fsFileClose(std::addressof(file)); };
                    R_TRY(fsFileWrite(std::addressof(file), 0, data, size, FsWriteOption_Flush));
                }
                /* Replace only after a complete flushed write. As before, a
                 * failed publication must not acknowledge unsaved records. */
                R_TRY(DeleteIfPresent(Final));
                R_RETURN(fsFsRenameFile(std::addressof(m_sd), Temporary, Final));
            }
    };
}

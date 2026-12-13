/*
 * Copyright (c) Atmosphère-NX
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
#include <stratosphere.hpp>
#include "amsmitm_initialization.hpp"
#include "amsmitm_fs_utils.hpp"

namespace ams::mitm::fs {

    using namespace ams::fs;

    namespace {

        /* Globals. */
        FsFileSystem g_sd_filesystem;

        /* Helpers. */
        Result EnsureSdInitialized() {
            R_UNLESS(serviceIsActive(std::addressof(g_sd_filesystem.s)), ams::fs::ResultSdCardNotPresent());
            R_SUCCEED();
        }

        void FormatAtmosphereRomfsPath(char *dst_path, size_t dst_path_size, ncm::ProgramId program_id, const char *src_path) {
            return FormatAtmosphereSdPath(dst_path, dst_path_size, program_id, "romfs", src_path);
        }

        /* OQB: contenido distinto en emuMMC y sysMMC (temas hechos para otra
           version de HOS). Si existe /atmosphere/contents_emummc/<id> (o
           contents_sysmmc/<id>, segun donde se arranco), ese titulo se toma
           de ahi entero; si no, de contents/ como siempre. Una carpeta vacia
           ahi deja al titulo sin nada en ese lado. Se recuerda 2 s por
           titulo: al armar un RomFS se piden miles de rutas seguidas. */
        constinit os::SdkMutex g_contents_lock;
        constinit u64 g_contents_id = 0;
        constinit os::Tick g_contents_tick = os::Tick(0);
        constinit bool g_contents_propio = false;

        const char *ContentsDir(ncm::ProgramId program_id) {
            const bool emu = emummc::IsActive();
            const char *propio = emu ? "contents_emummc" : "contents_sysmmc";
            std::scoped_lock lk(g_contents_lock);
            const os::Tick now = os::GetSystemTick();
            if (g_contents_id != static_cast<u64>(program_id) || (now - g_contents_tick).ToTimeSpan() > TimeSpan::FromSeconds(2)) {
                char path[0x40];
                util::SNPrintf(path, sizeof(path), "/atmosphere/%s/%016lx", propio, static_cast<u64>(program_id));
                FsDirEntryType type;
                g_contents_propio = serviceIsActive(std::addressof(g_sd_filesystem.s)) &&
                                    R_SUCCEEDED(fsFsGetEntryType(std::addressof(g_sd_filesystem), path, std::addressof(type))) && type == FsDirEntryType_Dir;
                g_contents_id = static_cast<u64>(program_id);
                g_contents_tick = now;
            }
            return g_contents_propio ? propio : "contents";
        }

    }

    void OpenGlobalSdCardFileSystem() {
        R_ABORT_UNLESS(fsOpenSdCardFileSystem(std::addressof(g_sd_filesystem)));
    }

    Result CreateSdFile(const char *path, s64 size, s32 option) {
        R_TRY(EnsureSdInitialized());
        R_RETURN(fsFsCreateFile(std::addressof(g_sd_filesystem), path, size, option));
    }

    Result DeleteSdFile(const char *path) {
        R_TRY(EnsureSdInitialized());
        R_RETURN(fsFsDeleteFile(std::addressof(g_sd_filesystem), path));
    }

    bool HasSdFile(const char *path) {
        if (R_FAILED(EnsureSdInitialized())) {
            return false;
        }

        FsDirEntryType type;
        if (R_FAILED(fsFsGetEntryType(std::addressof(g_sd_filesystem), path, std::addressof(type)))) {
            return false;
        }

        return type == FsDirEntryType_File;
    }

    bool HasAtmosphereSdFile(const char *path) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereSdPath(fixed_path, sizeof(fixed_path), path);
        return HasSdFile(fixed_path);
    }

    Result DeleteAtmosphereSdFile(const char *path) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereSdPath(fixed_path, sizeof(fixed_path), path);
        R_RETURN(DeleteSdFile(fixed_path));
    }

    Result CreateAtmosphereSdFile(const char *path, s64 size, s32 option) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereSdPath(fixed_path, sizeof(fixed_path), path);
        R_RETURN(CreateSdFile(fixed_path, size, option));
    }

    Result OpenSdFile(FsFile *out, const char *path, u32 mode) {
        R_TRY(EnsureSdInitialized());
        R_RETURN(fsFsOpenFile(std::addressof(g_sd_filesystem), path, mode, out));
    }

    Result OpenAtmosphereSdFile(FsFile *out, const char *path, u32 mode) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereSdPath(fixed_path, sizeof(fixed_path), path);
        R_RETURN(OpenSdFile(out, fixed_path, mode));
    }

    Result OpenAtmosphereSdFile(FsFile *out, ncm::ProgramId program_id, const char *path, u32 mode) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereSdPath(fixed_path, sizeof(fixed_path), program_id, path);
        R_RETURN(OpenSdFile(out, fixed_path, mode));
    }

    Result OpenAtmosphereSdRomfsFile(FsFile *out, ncm::ProgramId program_id, const char *path, u32 mode) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereRomfsPath(fixed_path, sizeof(fixed_path), program_id, path);
        R_RETURN(OpenSdFile(out, fixed_path, mode));
    }

    Result OpenAtmosphereRomfsFile(FsFile *out, ncm::ProgramId program_id, const char *path, u32 mode, FsFileSystem *fs) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereRomfsPath(fixed_path, sizeof(fixed_path), program_id, path);
        R_RETURN(fsFsOpenFile(fs, fixed_path, mode, out));
    }

    Result CreateSdDirectory(const char *path) {
        R_TRY(EnsureSdInitialized());
        R_RETURN(fsFsCreateDirectory(std::addressof(g_sd_filesystem), path));
    }

    Result CreateAtmosphereSdDirectory(const char *path) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereSdPath(fixed_path, sizeof(fixed_path), path);
        R_RETURN(CreateSdDirectory(fixed_path));
    }

    Result OpenSdDirectory(FsDir *out, const char *path, u32 mode) {
        R_TRY(EnsureSdInitialized());
        R_RETURN(fsFsOpenDirectory(std::addressof(g_sd_filesystem), path, mode, out));
    }

    Result OpenAtmosphereSdDirectory(FsDir *out, const char *path, u32 mode) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereSdPath(fixed_path, sizeof(fixed_path), path);
        R_RETURN(OpenSdDirectory(out, fixed_path, mode));
    }

    Result OpenAtmosphereSdDirectory(FsDir *out, ncm::ProgramId program_id, const char *path, u32 mode) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereSdPath(fixed_path, sizeof(fixed_path), program_id, path);
        R_RETURN(OpenSdDirectory(out, fixed_path, mode));
    }

    Result OpenAtmosphereSdRomfsDirectory(FsDir *out, ncm::ProgramId program_id, const char *path, u32 mode) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereRomfsPath(fixed_path, sizeof(fixed_path), program_id, path);
        R_RETURN(OpenSdDirectory(out, fixed_path, mode));
    }

    Result OpenAtmosphereRomfsDirectory(FsDir *out, ncm::ProgramId program_id, const char *path, u32 mode, FsFileSystem *fs) {
        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereRomfsPath(fixed_path, sizeof(fixed_path), program_id, path);
        R_RETURN(fsFsOpenDirectory(fs, fixed_path, mode, out));
    }

    void FormatAtmosphereSdPath(char *dst_path, size_t dst_path_size, const char *src_path) {
        if (src_path[0] == '/') {
            util::SNPrintf(dst_path, dst_path_size, "/atmosphere%s", src_path);
        } else {
            util::SNPrintf(dst_path, dst_path_size, "/atmosphere/%s", src_path);
        }
    }

    void FormatAtmosphereSdPath(char *dst_path, size_t dst_path_size, const char *subdir, const char *src_path) {
        if (src_path[0] == '/') {
            util::SNPrintf(dst_path, dst_path_size, "/atmosphere/%s%s", subdir, src_path);
        } else {
            util::SNPrintf(dst_path, dst_path_size, "/atmosphere/%s/%s", subdir, src_path);
        }
    }

    void FormatAtmosphereSdPath(char *dst_path, size_t dst_path_size, ncm::ProgramId program_id, const char *src_path) {
        if (src_path[0] == '/') {
            util::SNPrintf(dst_path, dst_path_size, "/atmosphere/%s/%016lx%s", ContentsDir(program_id), static_cast<u64>(program_id), src_path);
        } else {
            util::SNPrintf(dst_path, dst_path_size, "/atmosphere/%s/%016lx/%s", ContentsDir(program_id), static_cast<u64>(program_id), src_path);
        }
    }

    void FormatAtmosphereSdPath(char *dst_path, size_t dst_path_size, ncm::ProgramId program_id, const char *subdir, const char *src_path) {
        if (src_path[0] == '/') {
            util::SNPrintf(dst_path, dst_path_size, "/atmosphere/%s/%016lx/%s%s", ContentsDir(program_id), static_cast<u64>(program_id), subdir, src_path);
        } else {
            util::SNPrintf(dst_path, dst_path_size, "/atmosphere/%s/%016lx/%s/%s", ContentsDir(program_id), static_cast<u64>(program_id), subdir, src_path);
        }
    }

    bool HasSdRomfsContent(ncm::ProgramId program_id) {
        /* Check if romfs.bin is present. */
        {
            FsFile romfs_file;
            if (R_SUCCEEDED(OpenAtmosphereSdFile(std::addressof(romfs_file), program_id, "romfs.bin", OpenMode_Read))) {
                fsFileClose(std::addressof(romfs_file));
                return true;
            }
        }

        /* Check for romfs folder with content. */
        FsDir romfs_dir;
        if (R_FAILED(OpenAtmosphereSdRomfsDirectory(std::addressof(romfs_dir), program_id, "", fs::OpenDirectoryMode_All))) {
            return false;
        }
        ON_SCOPE_EXIT { fsDirClose(std::addressof(romfs_dir)); };

        /* Verify the folder has at least one entry. */
        s64 num_entries = 0;
        return R_SUCCEEDED(fsDirGetEntryCount(std::addressof(romfs_dir), std::addressof(num_entries))) && num_entries > 0;
    }

    Result SaveAtmosphereSdFile(FsFile *out, ncm::ProgramId program_id, const char *path, void *data, size_t size) {
        R_TRY(EnsureSdInitialized());

        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereSdPath(fixed_path, sizeof(fixed_path), program_id, path);

        /* Unconditionally create. */
        /* Don't check error, as a failure here should be okay. */
        FsFile f;
        fsFsCreateFile(std::addressof(g_sd_filesystem), fixed_path, size, 0);

        /* Try to open. */
        R_TRY(fsFsOpenFile(std::addressof(g_sd_filesystem), fixed_path, OpenMode_ReadWrite, std::addressof(f)));
        auto file_guard = SCOPE_GUARD { fsFileClose(std::addressof(f)); };

        /* Try to set the size. */
        R_TRY(fsFileSetSize(std::addressof(f), static_cast<s64>(size)));

        /* Try to write data. */
        R_TRY(fsFileWrite(std::addressof(f), 0, data, size, FsWriteOption_Flush));

        /* Set output. */
        file_guard.Cancel();
        *out = f;
        R_SUCCEED();
    }

    Result CreateAndOpenAtmosphereSdFile(FsFile *out, ncm::ProgramId program_id, const char *path, size_t size) {
        R_TRY(EnsureSdInitialized());

        char fixed_path[ams::fs::EntryNameLengthMax + 1];
        FormatAtmosphereSdPath(fixed_path, sizeof(fixed_path), program_id, path);

        /* Unconditionally create. */
        /* Don't check error, as a failure here should be okay. */
        FsFile f;
        fsFsCreateFile(std::addressof(g_sd_filesystem), fixed_path, size, 0);

        /* Try to open. */
        R_TRY(fsFsOpenFile(std::addressof(g_sd_filesystem), fixed_path, OpenMode_ReadWrite, std::addressof(f)));
        auto file_guard = SCOPE_GUARD { fsFileClose(std::addressof(f)); };

        /* Try to set the size. */
        R_TRY(fsFileSetSize(std::addressof(f), static_cast<s64>(size)));

        /* Set output. */
        file_guard.Cancel();
        *out = f;
        R_SUCCEED();

    }

}

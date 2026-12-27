// The names of crashed programs.
#include <switch.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "game.h"
#include "names.h"

void fold(const char *in, char *out, size_t size) {
    static const char latin[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    size_t n = 0;
    for (const uint8_t *p = (const uint8_t *)in; *p && n + 1 < size;) {
        if (*p < 0x80) {
            out[n++] = *p++;
        } else if (p[0] == 0xC3 && p[1] >= 0x80 && p[1] <= 0xBF) {
            out[n++] = latin[p[1] - 0x80];
            p += 2;
        } else {
            p++;
            while ((*p & 0xC0) == 0x80) p++;
        }
    }
    out[n] = 0;
}

// From control.nacp in the game's control content, read through ncm and fsp-srv: control content isn't encrypted with a
// title key, so any installed game's opens from here. ns's control data calls fail from homebrew.

// Finds the control content's path and attributes for a program's application in the first storage that has it. The
// update's content meta comes first. A Switch 2 program ID (0x04 at the top) of a Switch 1 game is installed under the
// Switch 1 application (0x01). A program index other than 0, such as a Switch 2 Edition's, has its own control content.
static bool findControl(u64 program, char path[FS_MAX_PATH], u8 *attributes) {
    const u8 index = program & 0xFF;
    const u64 base = program - index;
    const u64 switch1 = (base >> 56) == 0x04 ? (base & 0x00FFFFFFFFFFFFFFull) | (0x01ull << 56) : 0;
    const u64 ids[] = {base | 0x800, base, switch1 ? switch1 | 0x800 : 0, switch1};
    const NcmStorageId storages[] = {NcmStorageId_BuiltInUser, NcmStorageId_SdCard, NcmStorageId_GameCard};
    for (unsigned s = 0; s < sizeof storages / sizeof *storages; s++) {
        NcmContentMetaDatabase db;
        if (R_FAILED(ncmOpenContentMetaDatabase(&db, storages[s]))) continue;
        NcmContentId content;
        bool found = false;
        for (unsigned i = 0; i < sizeof ids / sizeof *ids && !found; i++) {
            NcmContentMetaKey key;
            NcmContentInfo infos[16];
            s32 count = 0;
            if (!ids[i] || R_FAILED(ncmContentMetaDatabaseGetLatestContentMetaKey(&db, &key, ids[i])) ||
                R_FAILED(ncmContentMetaDatabaseListContentInfo(&db, &count, infos, 16, &key, 0)))
                continue;
            for (s32 k = 0; k < count && !found; k++) {
                if (infos[k].content_type != NcmContentType_Control || infos[k].id_offset != index) continue;
                content = infos[k].content_id;
                *attributes = infos[k].attr;
                found = true;
            }
        }
        ncmContentMetaDatabaseClose(&db);
        NcmContentStorage storage;
        if (found && R_SUCCEEDED(ncmOpenContentStorage(&storage, storages[s]))) {
            const Result rc = ncmContentStorageGetPath(&storage, path, FS_MAX_PATH, &content);
            ncmContentStorageClose(&storage);
            if (R_SUCCEEDED(rc)) return true;
        }
    }
    return false;
}

// control.nacp from a control content's RomFS: the header's tables, then the root directory's files, by name.
static bool readNacp(const char *path, u8 attributes, NacpStruct *out) {
    // OpenDataStorageByPath (fsp-srv 206): the attributes, the content's kind, then the path.
    const struct {
        u8 attributes, padding[3];
        u32 type;
    } in = {attributes, {0}, FsFileSystemType_ContentControl};
    char buffer[FS_MAX_PATH];
    snprintf(buffer, sizeof buffer, "%s", path);
    FsStorage storage;
    Service *fsp = fsGetServiceSession();
    serviceAssumeDomain(fsp);  // as libnx's own fs calls do: the session is a domain
    if (R_FAILED(serviceDispatchIn(fsp, 206, in, .buffer_attrs = {SfBufferAttr_HipcPointer | SfBufferAttr_In},
                                   .buffers = {{buffer, sizeof buffer}}, .out_num_objects = 1,
                                   .out_objects = &storage.s)))
        return false;
    // The RomFS header: u64 header size, then offset and size of the directory hash table, directory table, file hash
    // table and file table, then the data's offset.
    u64 header[10];
    bool ok = false;
    if (R_SUCCEEDED(fsStorageRead(&storage, 0, header, sizeof header)) && header[0] == 0x50 && header[8] <= 0x10000) {
        const u64 files_at = header[7], files_size = header[8], data_at = header[9];
        u8 root[0x18], *files = malloc(files_size ? files_size : 1);
        // The root directory entry: parent, sibling, first child, first file, hash, name length.
        if (files && R_SUCCEEDED(fsStorageRead(&storage, header[3], root, sizeof root)) &&
            R_SUCCEEDED(fsStorageRead(&storage, files_at, files, files_size))) {
            u32 file;
            memcpy(&file, root + 12, 4);
            // A file entry: parent, sibling, data offset (u64), data size (u64), hash, name length, then the name.
            for (int guard = 0; file != 0xFFFFFFFF && file + 0x20 <= files_size && guard < 256; guard++) {
                const u8 *e = files + file;
                u32 sibling, name_length;
                u64 offset, size;
                memcpy(&sibling, e + 4, 4);
                memcpy(&offset, e + 8, 8);
                memcpy(&size, e + 16, 8);
                memcpy(&name_length, e + 28, 4);
                if (name_length == 12 && file + 0x20 + 12 <= files_size && !memcmp(e + 0x20, "control.nacp", 12)) {
                    ok = size >= sizeof *out &&
                         R_SUCCEEDED(fsStorageRead(&storage, data_at + offset, out, sizeof *out));
                    break;
                }
                file = sibling;
            }
        }
        free(files);
    }
    fsStorageClose(&storage);
    return ok;
}

// A name from control.nacp: the system language's, or the first there is. Newer games keep the names deflated
// (TitlesDataFormat 1): a u16 size, then raw DEFLATE of 32 language entries.
static bool nacpName(NacpStruct *nacp, char *out, size_t size) {
    if (nacp->titles_data_format == 1) {
        static NacpLanguageEntry entries[32];
        memset(entries, 0, sizeof entries);
        z_stream z = {0};
        z.next_in = nacp->lang_data.compressed_data.buffer;
        z.avail_in = nacp->lang_data.compressed_data.buffer_size;
        z.next_out = (Bytef *)entries;
        z.avail_out = sizeof entries;
        int rc = inflateInit2(&z, -15);
        if (rc == Z_OK) rc = inflate(&z, Z_FINISH);
        inflateEnd(&z);
        if (rc != Z_STREAM_END) return false;
        for (int i = 0; i < 32; i++)
            if (entries[i].name[0]) return fold(entries[i].name, out, size), out[0] != 0;
        return false;
    }
    NacpLanguageEntry *entry = NULL;
    if (R_SUCCEEDED(nacpGetLanguageEntry(nacp, &entry)) && entry && entry->name[0])
        return fold(entry->name, out, size), out[0] != 0;
    for (int i = 0; i < 16; i++)
        if (nacp->lang_data.lang[i].name[0]) return fold(nacp->lang_data.lang[i].name, out, size), out[0] != 0;
    return false;
}

void programName(u64 program, const char *process, char *out, size_t size) {
    if (systemName(program, process, out, size)) return;
    static NacpStruct nacp;
    char path[FS_MAX_PATH] = {0};
    u8 attributes = 0;
    if (!program || systemProgram(program) || !findControl(program, path, &attributes) || !readNacp(path, attributes, &nacp) ||
        !nacpName(&nacp, out, size))
        snprintf(out, size, "%016lX", program);
}

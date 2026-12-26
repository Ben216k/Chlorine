// Reads and deletes the reports in the console's error log.
//
// chlorine-creport files each crash as an error report with a chlorine-creport.txt attachment, and sometimes a
// screenshot. kaiHEN's own creport names the attachment crash-report.txt, and the system's creport attaches an encrypted
// dump, nxdmp.gz. The dump and the system's logs are never opened.
//
// erpt:r (23.0.1):
//   0  opens a report object
//   1  opens the manager
//   2  opens an attachment object
// The manager:
//   0  lists the reports, newest first: in u32 kind, out buffer. Each is 0x70 bytes after an 8-byte header: the ID at 4,
//      the time written at 0x40
//   2  deletes every report on the console. Never send it
//   3  deletes one report and its attachments: in the report ID
//   6  lists a report's attachments: in the report ID, out u32 count, out buffer. Each is 0x3C bytes: the ID, u32 flags,
//      u32 size at 0x18, the name at 0x1C
// A report object and an attachment object:
//   0  opens a report or attachment: in its ID
//   1  reads: out u32 bytes read, out buffer
//   4  closes it
//   5  gets its size: out s64
#include <switch.h>

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "error.h"
#include "names.h"
#include "plugins.h"
#include "reports.h"

#define LIST_SIZE 0x15E8
#define INFO_SIZE 0x70
#define ENTRY_SIZE 0x3C
#define MAX_RECORD (1u << 20)
#define MAX_ERROR_LINES 32
#define OPEN_REPORT 0
#define OPEN_ATTACHMENT 2
#define MANAGER_LIST 0
#define MANAGER_DELETE 3
#define MANAGER_ATTACHMENTS 6
#define ATTACHMENT "chlorine-creport.txt"
#define OLD_ATTACHMENT "lastlight-creport.txt"  // before 1.1.1
#define KAIHEN_ATTACHMENT "crash-report.txt"
#define SCREENSHOT "screenshot"
#define STOCK_DUMP "nxdmp.gz"

char g_error[96];

// ---- requests -------------------------------------------------------------------------------------------------------

// Reads a whole report body or attachment. NULL if any step fails.
static char *readObject(Service *erpt, u32 open, const Id *id, size_t *out_length) {
    Service object;
    if (R_FAILED(serviceDispatch(erpt, open, .out_num_objects = 1, .out_objects = &object))) return NULL;
    char *data = NULL;
    s64 size = 0;
    if (R_SUCCEEDED(serviceDispatchIn(&object, 0, *id)) && R_SUCCEEDED(serviceDispatchOut(&object, 5, size)) &&
        size > 0 && (u64)size <= MAX_RECORD && (data = malloc(size + 1))) {
        u64 have = 0;
        while (have < (u64)size) {
            u32 got = 0;
            const Result rc = serviceDispatchOut(&object, 1, got,
                                                 .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                                 .buffers = {{data + have, (u64)size - have}});
            if (R_FAILED(rc) || !got) break;
            have += got;
        }
        data[have] = 0;
        *out_length = have;
        if (have != (u64)size) {
            free(data);
            data = NULL;
        }
    }
    serviceDispatch(&object, 4);
    serviceClose(&object);
    return data;
}

// Points `entries` at a report's attachment list and returns how many it has. The next call overwrites it.
static u32 listAttachments(Service *manager, const Id *report, const u8 **entries) {
    static u8 list[0x1000];
    static const u32 sizes[] = {0x58 * 8, 0x1000};
    u32 count = 0, size = 0;
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes && !size; k++) {
        memset(list, 0, sizeof list);
        if (R_SUCCEEDED(serviceDispatchInOut(manager, MANAGER_ATTACHMENTS, *report, count,
                                             .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                             .buffers = {{list, sizes[k]}})))
            size = sizes[k];
    }
    *entries = list;
    return count < size / ENTRY_SIZE ? count : size / ENTRY_SIZE;
}

// Reads a report's record, and notes its kind and its screenshot's ID. NULL if it has no record.
static char *readRecord(Service *erpt, const u8 *entries, u32 count, size_t *length, Report *r) {
    const u8 *record = NULL;
    r->kind = KIND_OTHER;
    r->has_screenshot = false;
    for (u32 i = 0; i < count; i++) {
        const u8 *entry = entries + i * ENTRY_SIZE;
        if (!memcmp(entry + 0x1C, ATTACHMENT, sizeof ATTACHMENT) ||
            !memcmp(entry + 0x1C, OLD_ATTACHMENT, sizeof OLD_ATTACHMENT) ||
            !memcmp(entry + 0x1C, KAIHEN_ATTACHMENT, sizeof KAIHEN_ATTACHMENT)) {
            record = entry;
        } else if (!memcmp(entry + 0x1C, SCREENSHOT, sizeof SCREENSHOT)) {
            memcpy(r->screenshot.id, entry, sizeof r->screenshot.id);
            r->has_screenshot = true;
        } else if (!memcmp(entry + 0x1C, STOCK_DUMP, sizeof STOCK_DUMP)) {
            r->kind = KIND_STOCK;
        }
    }
    if (!record) return NULL;
    Id id;
    memcpy(id.id, record, sizeof id.id);
    char *text = readObject(erpt, OPEN_ATTACHMENT, &id, length);
    if (text) r->kind = KIND_RECORD;
    return text;
}

static Result openManager(Service *erpt, Service *manager) {
    Result rc = smGetService(erpt, "erpt:r");
    if (R_FAILED(rc)) return rc;
    rc = serviceDispatch(erpt, 1, .out_num_objects = 1, .out_objects = manager);
    if (R_FAILED(rc)) serviceClose(erpt);
    return rc;
}

// Points `infos` at the report list. The next call overwrites it.
static Result listReports(Service *manager, const u8 **infos, u32 *count) {
    static u8 list[LIST_SIZE];
    const u32 kind = 2;
    const Result rc = serviceDispatchIn(manager, MANAGER_LIST, kind,
                                        .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                        .buffers = {{list, sizeof list}});
    const u32 most = (LIST_SIZE - 8) / INFO_SIZE;
    *infos = list + 8;
    *count = R_FAILED(rc) ? 0 : *(const u32 *)list;
    if (*count > most) *count = most;
    return rc;
}

// ---- the game's name --------------------------------------------------------------------------------------------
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

// The program's name, or its ID when there's no name to read. For a game a loader ran inside another game's process,
// it's the name of the game whose process it was. `process` is a system program's process name, or empty.
static void programName(u64 program, const char *process, char *out, size_t size) {
    if (systemName(program, process, out, size)) return;
    static NacpStruct nacp;
    char path[FS_MAX_PATH] = {0};
    u8 attributes = 0;
    if (!program || systemProgram(program) || !findControl(program, path, &attributes) || !readNacp(path, attributes, &nacp) ||
        !nacpName(&nacp, out, size))
        snprintf(out, size, "%016lX", program);
}

static void times(s64 written, char *when, size_t when_size, char *file, size_t file_size) {
    TimeCalendarTime t;
    TimeCalendarAdditionalInfo info;
    if (R_FAILED(timeToCalendarTimeWithMyRule(written, &t, &info))) {
        snprintf(when, when_size, "?");
        snprintf(file, file_size, "%lld", (long long)written);
        return;
    }
    snprintf(when, when_size, "%04u-%02u-%02u %02u:%02u", t.year, t.month, t.day, t.hour, t.minute);
    snprintf(file, file_size, "%04u-%02u-%02u %02u-%02u-%02u", t.year, t.month, t.day, t.hour, t.minute, t.second);
}

// ---- loading and deleting -------------------------------------------------------------------------------------------

__attribute__((format(printf, 2, 3))) static void addLine(Report *r, const char *format, ...) {
    if (r->line_count == MAX_ERROR_LINES) return;
    Line *line = &r->lines[r->line_count++];
    line->kind = LINE_TEXT;
    va_list args;
    va_start(args, format);
    vsnprintf(line->text, sizeof line->text, format, args);
    va_end(args);
}

static void addHeading(Report *r, const char *text) {
    addLine(r, "%s", text);
    r->lines[r->line_count - 1].kind = LINE_HEADING;
}

// A program ID field of a report's body, or 0.
static u64 programField(const char *body, size_t length, const char *key) {
    char id[24];
    return errorField((const u8 *)body, length, key, id, sizeof id) ? strtoull(id, NULL, 16) : 0;
}

// Names and describes a report that has no record, from its body and its attachments' names.
static void describeError(Service *erpt, const u8 *entries, u32 count, Report *r) {
    r->lines = malloc(MAX_ERROR_LINES * sizeof *r->lines);
    if (!r->lines) return;
    size_t length = 0;
    char *body = readObject(erpt, OPEN_REPORT, &r->id, &length);
    char code[16] = "unknown", name[48] = "";
    if (body) errorField((const u8 *)body, length, "ErrorCode", code, sizeof code);
    const u64 program = body ? programField(body, length, "ProgramId") : 0;
    const u64 running = body ? programField(body, length, "RunningApplicationId") : 0;
    free(body);
    if (program) programName(program, "", name, sizeof name);

    if (r->kind == KIND_STOCK) {
        snprintf(r->game, sizeof r->game, "%s", program ? name : "Unknown program");
        addLine(r, "Chlorine's creport replacement wasn't installed or wasn't enabled when this");
        addLine(r, "crash happened. This is the limited information provided by stock creport.");
        addLine(r, "Check a replacement creport and a compatible kaiHEN are installed correctly.");
    } else {
        snprintf(r->game, sizeof r->game, "Error %s%s%s%s", code, program ? " (" : "", name, program ? ")" : "");
        addHeading(r, "Not a Chlorine report");
        addLine(r, "The system logged this error. This is all Chlorine can read from it.");
    }
    addLine(r, "%s", "");
    addLine(r, "Error code  %s", code);
    if (program) addLine(r, "Program     %s", name);
    if (program) addLine(r, "Program ID  %016lx", program);
    if (running && running != program) {
        programName(running, "", name, sizeof name);
        addLine(r, "Running     %s", name);
    }
    if (!count) return;
    addLine(r, "%s", "");
    addHeading(r, "Attachments");
    for (u32 i = 0; i < count; i++) {
        const u8 *entry = entries + i * ENTRY_SIZE;
        u32 size;
        memcpy(&size, entry + 0x18, sizeof size);
        addLine(r, "  %-24.32s%u bytes", (const char *)entry + 0x1C, size);
    }
}

// Adds the crashes in the error log, or everything else in it.
static void load(bool others) {
    Service erpt, manager;
    Result rc = openManager(&erpt, &manager);
    if (R_FAILED(rc)) {
        snprintf(g_error, sizeof g_error, "Couldn't open the error reports (%08X).", rc);
        return;
    }
    const u8 *infos;
    u32 count;
    rc = listReports(&manager, &infos, &count);
    if (R_FAILED(rc)) snprintf(g_error, sizeof g_error, "Couldn't list the error reports (%08X).", rc);
    for (u32 i = 0; i < count; i++) {
        const u8 *info = infos + i * INFO_SIZE;
        Report r = {.on_console = true};
        memcpy(r.id.id, info + 4, sizeof r.id.id);
        const u8 *entries;
        const u32 attachments = listAttachments(&manager, &r.id, &entries);
        r.text = readRecord(&erpt, entries, attachments, &r.length, &r);
        if ((r.kind == KIND_OTHER) != others) {
            free(r.text);
            continue;
        }
        if (r.text) {
            const RecordInfo crashed = recordInfo(r.text, r.length);
            if (!pluginName(&crashed, r.game, sizeof r.game))
                programName(crashed.program, crashed.process, r.game, sizeof r.game);
        } else {
            describeError(&erpt, entries, attachments, &r);
        }
        s64 written;
        memcpy(&written, info + 0x40, sizeof written);
        times(written, r.when, sizeof r.when, r.file_time, sizeof r.file_time);
        addReport(&r);
    }
    serviceClose(&manager);
    serviceClose(&erpt);
}

void loadConsole(void) { load(false); }

void loadOthers(void) { load(true); }

bool deleteFromConsole(Report *report, uint32_t *rc) {
    Service erpt, manager;
    if (R_FAILED(*rc = openManager(&erpt, &manager))) return false;
    *rc = serviceDispatchIn(&manager, MANAGER_DELETE, report->id);
    const u8 *infos;
    u32 count;
    if (R_SUCCEEDED(listReports(&manager, &infos, &count))) {
        for (int i = 0; i < g_report_count; i++) {
            Report *r = &g_reports[i];
            bool listed = false;
            for (u32 k = 0; k < count && !listed; k++)
                listed = !memcmp(infos + k * INFO_SIZE + 4, r->id.id, sizeof r->id.id);
            if (!listed) r->on_console = false;
        }
    } else if (R_SUCCEEDED(*rc)) {
        report->on_console = false;
    }
    serviceClose(&manager);
    serviceClose(&erpt);
    return !report->on_console;
}

char *consoleScreenshot(const Report *report, size_t *length) {
    Service erpt;
    if (R_FAILED(smGetService(&erpt, "erpt:r"))) return NULL;
    char *jpeg = readObject(&erpt, OPEN_ATTACHMENT, &report->screenshot, length);
    serviceClose(&erpt);
    return jpeg;
}

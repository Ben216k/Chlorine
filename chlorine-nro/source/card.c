// Keeps the list of reports and handles the ones on the SD card.
#include "reports.h"

#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "game.h"
#include "names.h"
#include "plugins.h"

#define MAX_FILE (4l << 20)
#define MAX_LINES 256

Report *g_reports;
int g_report_count;

// ---- the list -------------------------------------------------------------------------------------------------------

void addReport(const Report *report) {
    Report *grown = realloc(g_reports, (g_report_count + 1) * sizeof *grown);
    if (!grown) {
        free(report->text);
        free(report->lines);
        return;
    }
    g_reports = grown;
    int at = 0;
    while (at < g_report_count && strcmp(g_reports[at].file_time, report->file_time) >= 0) at++;
    memmove(&g_reports[at + 1], &g_reports[at], (g_report_count - at) * sizeof *g_reports);
    g_report_count++;
    Report *r = &g_reports[at];
    *r = *report;
    if (!r->text) return;
    r->lines = malloc(MAX_LINES * sizeof *r->lines);
    r->line_count = r->lines ? recordLines(r->text, r->length, r->lines, MAX_LINES) : 0;
}

void dropDeleted(void) {
    int kept = 0;
    for (int i = 0; i < g_report_count; i++) {
        Report *r = &g_reports[i];
        if (r->on_console || r->path[0]) {
            if (kept != i) g_reports[kept] = *r;
            kept++;
        } else {
            free(r->text);
            free(r->lines);
        }
    }
    g_report_count = kept;
}

void dropOthers(void) {
    for (int i = 0; i < g_report_count; i++)
        if (g_reports[i].kind == KIND_OTHER) g_reports[i].on_console = false;
    dropDeleted();
}

void freeReports(void) {
    for (int i = 0; i < g_report_count; i++) {
        free(g_reports[i].text);
        free(g_reports[i].lines);
    }
    free(g_reports);
    g_reports = NULL;
    g_report_count = 0;
}

// ---- reading --------------------------------------------------------------------------------------------------------

static char *readFile(const char *path, size_t *length) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *text = NULL;
    long size = 0;
    if (!fseek(f, 0, SEEK_END) && (size = ftell(f)) > 0 && size <= MAX_FILE && !fseek(f, 0, SEEK_SET) &&
        (text = malloc(size + 1))) {
        if (fread(text, 1, size, f) == (size_t)size) {
            text[size] = 0;
            *length = size;
        } else {
            free(text);
            text = NULL;
        }
    }
    fclose(f);
    return text;
}

// Reads the time and game from a name saveToCard gave. A renamed file shows its whole name and no time.
static void readName(const char *name, Report *r) {
    static const char form[] = "0000-00-00 00-00-00 ";
    bool ours = strlen(name) > strlen(form) + strlen(".txt");
    for (int i = 0; ours && form[i]; i++) ours = form[i] == '0' ? isdigit((unsigned char)name[i]) : name[i] == form[i];
    if (ours) {
        snprintf(r->file_time, sizeof r->file_time, "%.19s", name);
        snprintf(r->when, sizeof r->when, "%.10s %.2s:%.2s", name, name + 11, name + 14);
        name += strlen(form);
    }
    char game[256];
    snprintf(game, sizeof game, "%.*s", (int)strlen(name) - 4, name);
    fold(game, r->game, sizeof r->game);
}

void loadCard(void) {
    DIR *folder = opendir(FOLDER);
    if (!folder) return;
    for (struct dirent *e; (e = readdir(folder));) {
        const size_t n = strlen(e->d_name);
        if (n < 5 || strcasecmp(e->d_name + n - 4, ".txt")) continue;
        Report r = {0};
        if ((size_t)snprintf(r.path, sizeof r.path, FOLDER "/%s", e->d_name) >= sizeof r.path) continue;
        if (!(r.text = readFile(r.path, &r.length))) continue;
        bool listed = !recordIs(r.text);
        for (int i = 0; i < g_report_count && !listed; i++) {
            Report *other = &g_reports[i];
            if (!other->text || !other->on_console || other->path[0]) continue;
            const RecordCopy copy = recordCompare(other->text, other->length, r.text, r.length);
            if (copy == COPY_WHOLE) memcpy(other->path, r.path, sizeof r.path);
            listed = copy != COPY_NONE;  // saving again replaces a partial copy
        }
        if (listed) {
            free(r.text);
            continue;
        }
        readName(e->d_name, &r);
        // A file from before 1.3.0 is named with a system program's ID. A plugin's can have the system program's name.
        const RecordInfo info = recordInfo(r.text, r.length);
        char id[17], system[sizeof r.game] = "";
        snprintf(id, sizeof id, "%016llX", (unsigned long long)info.program);
        systemName(info.program, info.process, system, sizeof system);
        if ((!strcasecmp(r.game, id) || !strcmp(r.game, system)) && !pluginName(&info, r.game, sizeof r.game) &&
            system[0])
            memcpy(r.game, system, sizeof system);
        addReport(&r);
    }
    closedir(folder);
}

// ---- saving and deleting --------------------------------------------------------------------------------------------

static void jpegPath(const char *path, char *out, size_t size) {
    snprintf(out, size, "%.*s.jpg", (int)strlen(path) - 4, path);
}

// Makes "<time> <game>" and replaces the characters that FAT doesn't allow.
static void fileName(const Report *r, char *out, size_t size) {
    snprintf(out, size, "%s %s", r->file_time, r->game);
    for (char *c = out; *c; c++)
        if (strchr("\\/:*?\"<>|", *c)) *c = '-';
}

void errorFolder(const Report *r, char *out, size_t size) {
    char name[sizeof r->file_time + sizeof r->game];
    fileName(r, name, sizeof name);
    // A folder's name can't end in a dot or a space.
    for (size_t n = strlen(name); n && (name[n - 1] == '.' || name[n - 1] == ' ');) name[--n] = 0;
    snprintf(out, size, ERRORS "/%s", name);
}

bool writeFile(const char *path, const char *data, size_t length) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, length, f) == length;
    if (fclose(f)) ok = false;
    if (!ok) remove(path);
    return ok;
}

static bool saveScreenshot(const Report *r, const char *path) {
    if (!r->has_screenshot) return false;
    size_t length = 0;
    char *jpeg = consoleScreenshot(r, &length);
    if (!jpeg) return false;
    char jpg[sizeof r->path];
    jpegPath(path, jpg, sizeof jpg);
    const bool ok = writeFile(jpg, jpeg, length);
    free(jpeg);
    return ok;
}

bool saveToCard(Report *r, bool *with_screenshot) {
    char path[sizeof r->path], name[sizeof r->file_time + sizeof r->game];
    fileName(r, name, sizeof name);
    mkdir(FOLDER, 0777);
    snprintf(path, sizeof path, FOLDER "/%s.txt", name);
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = recordWrite(f, r->text, r->length);
    if (fclose(f)) ok = false;
    if (!ok) {
        remove(path);
        return false;
    }
    *with_screenshot = saveScreenshot(r, path);
    memcpy(r->path, path, sizeof path);
    return true;
}

bool deleteFromCard(Report *r) {
    if (remove(r->path)) return false;
    char jpg[sizeof r->path];
    jpegPath(r->path, jpg, sizeof jpg);
    remove(jpg);
    r->path[0] = 0;
    return true;
}

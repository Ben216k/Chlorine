#include "plugins.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>

#include "names.h"
#include "setup.h"

#define PLUGINS CARD "/kaihen/plugins"
#define HEN CARD "/kaihen/bin/hen/main"
#define HEN_NAME "kaiHEN (HEN)"
#define MAX_PLUGINS 64

typedef struct {
    char name[40];
    char build[41];
} Plugin;

static Plugin g_plugins[MAX_PLUGINS];
static int g_plugin_count = -1;
static char g_hen[41];

// Reads the build ID in an NSO's header and writes it the way records do. Empty if it can't be read or there is none.
static void readBuild(const char *path, char out[41]) {
    out[0] = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    uint8_t header[0x60];
    if (fread(header, 1, sizeof header, f) == sizeof header && !memcmp(header, "NSO0", 4)) {
        bool any = false;
        for (int i = 0; i < 20; i++) {
            snprintf(out + 2 * i, 3, "%02x", header[0x40 + i]);
            any |= header[0x40 + i] != 0;
        }
        if (!any) out[0] = 0;
    }
    fclose(f);
}

static void readPlugins(void) {
    g_plugin_count = 0;
    readBuild(HEN, g_hen);
    DIR *folder = opendir(PLUGINS);
    if (!folder) return;
    for (struct dirent *e; g_plugin_count < MAX_PLUGINS && (e = readdir(folder));) {
        if (e->d_name[0] == '.') continue;
        // <name>/<name>.nso, or <name>.nso in older versions of kaiHEN.
        const size_t n = strlen(e->d_name);
        const bool loose = n > 4 && !strcmp(e->d_name + n - 4, ".nso");
        char path[600];
        if (loose) snprintf(path, sizeof path, PLUGINS "/%s", e->d_name);
        else snprintf(path, sizeof path, PLUGINS "/%s/%s.nso", e->d_name, e->d_name);
        Plugin *p = &g_plugins[g_plugin_count];
        readBuild(path, p->build);
        if (!p->build[0]) continue;
        snprintf(p->name, sizeof p->name, "%.*s", (int)(loose ? n - 4 : n), e->d_name);
        g_plugin_count++;
    }
    closedir(folder);
}

bool pluginName(const RecordInfo *info, char *out, size_t size) {
    if (!systemProgram(info->program)) return false;
    if (g_plugin_count < 0) readPlugins();
    if (info->build[0]) {
        if (!strcmp(info->build, g_hen)) return snprintf(out, size, HEN_NAME), true;
        for (int i = 0; i < g_plugin_count; i++)
            if (!strcmp(info->build, g_plugins[i].build))
                return snprintf(out, size, "%s (plugin)", g_plugins[i].name), true;
    }
    // Nintendo's system programs have no module names, so one with a name is homebrew that has since been updated or
    // removed. More than one module means a mod in a system program.
    if (info->modules != 1 || !info->module[0]) return false;
    if (!strcmp(info->module, "hen")) snprintf(out, size, HEN_NAME);
    else snprintf(out, size, "%s (plugin?)", info->module);
    return true;
}

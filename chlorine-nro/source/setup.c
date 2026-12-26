#include "setup.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "record.h"

#define MOD_CREPORT CARD "/kaihen/contents/0400000000000036/exefs/rtld"
#define BUILT_IN_CREPORT CARD "/kaihen/bin/creport/rtld"
#define KAIHEN_CONFIG CARD "/kaihen/config/kaihen.ini"
#define KAIHEN_SYSTEM CARD "/kaihen/system.json"
#define MAX_FILE (1l << 20)

// Releases named with only a date, up to this one, don't serve system programs.
#define LAST_CHECKED 20261222

static char *readFile(const char *path, size_t *length) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *data = malloc(MAX_FILE + 1);
    if (data) {
        *length = fread(data, 1, MAX_FILE, f);
        data[*length] = 0;
    }
    fclose(f);
    return data;
}

// ---- the installed creport ------------------------------------------------------------------------------------------

// Decompresses an LZ4 block. Returns how much was written, and stops early if the block is damaged.
static size_t lz4(const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size) {
    size_t i = 0, n = 0;
    while (i < in_size) {
        const uint8_t token = in[i++];
        size_t literals = token >> 4, match = token & 15;
        if (literals == 15) {
            uint8_t more;
            do {
                if (i >= in_size) return n;
                literals += more = in[i++];
            } while (more == 255);
        }
        if (literals > in_size - i || literals > out_size - n) return n;
        memcpy(out + n, in + i, literals);
        i += literals;
        n += literals;
        if (in_size - i < 2) return n;
        const size_t offset = in[i] | in[i + 1] << 8;
        i += 2;
        if (match == 15) {
            uint8_t more;
            do {
                if (i >= in_size) return n;
                match += more = in[i++];
            } while (more == 255);
        }
        match += 4;
        if (!offset || offset > n || match > out_size - n) return n;
        for (; match; match--, n++) out[n] = out[n - offset];
    }
    return n;
}

// Finds the first line of the records that an rtld writes, such as "chlorine-creport 1.2.1". It's a string in the NSO's
// read-only data. Empty if it isn't one of ours. False if there's no file.
static bool readCreport(const char *path, char *out, size_t size) {
    out[0] = 0;
    size_t length = 0;
    uint8_t *nso = (uint8_t *)readFile(path, &length);
    if (!nso) return false;
    uint32_t flags, offset, full, stored;
    if (length >= 0x100 && !memcmp(nso, "NSO0", 4)) {
        memcpy(&flags, nso + 0x0C, 4);
        memcpy(&offset, nso + 0x20, 4);
        memcpy(&full, nso + 0x28, 4);
        memcpy(&stored, nso + 0x64, 4);
        const bool compressed = flags & 2;
        if (!compressed) stored = full;
        uint8_t *data = full <= MAX_FILE && offset <= length && stored <= length - offset ? malloc(full + 1) : NULL;
        if (data) {
            size_t n = full;
            if (compressed) n = lz4(nso + offset, stored, data, full);
            else memcpy(data, nso + offset, full);
            data[n] = 0;
            for (size_t i = 0; i < n; i++) {
                if ((i && data[i - 1]) || !recordIs((const char *)data + i)) continue;
                snprintf(out, size, "%.*s", (int)strcspn((const char *)data + i, "\n"), (const char *)data + i);
                break;
            }
            free(data);
        }
    }
    free(nso);
    return true;
}

// ---- kaiHEN ---------------------------------------------------------------------------------------------------------

// A bool from kaihen.ini, read as kaiHEN reads it: the last valid value counts, and a ';' starts a comment.
static bool setting(const char *section, const char *key, bool value) {
    size_t length = 0;
    char *text = readFile(KAIHEN_CONFIG, &length), *save = NULL;
    bool here = false;
    for (char *line = text ? strtok_r(text, "\n", &save) : NULL; line; line = strtok_r(NULL, "\n", &save)) {
        for (char *c = line; *c; c++)
            if (*c == ';' && (c == line || isspace((unsigned char)c[-1]))) *c = 0;
        char name[64], word[64];
        if (sscanf(line, " [%63[^]]", name) == 1) {
            here = !strcmp(name, section);
        } else if (here && sscanf(line, " %63[^= \t\r] = %63s", name, word) == 2 && !strcmp(name, key)) {
            if (!strcmp(word, "1") || !strcmp(word, "true")) value = true;
            if (!strcmp(word, "0") || !strcmp(word, "false")) value = false;
        }
    }
    free(text);
    return value;
}

// The release's version from system.json, which is the first "version" in it.
static void readKaihen(char *out, size_t size) {
    out[0] = 0;
    size_t length = 0;
    char *text = readFile(KAIHEN_SYSTEM, &length);
    const char *at = text ? strstr(text, "\"version\"") : NULL;
    char version[64];
    if (at && sscanf(at + strlen("\"version\""), " : \"%63[^\"]", version) == 1) snprintf(out, size, "%s", version);
    free(text);
}

// The date of a release named with only a date and a number, such as 20261201.1, or 0. Upstream and SeanHeuc's fork name
// their releases that way. The forks that serve system programs add a word or use other numbers.
static long plainDate(const char *version) {
    if (strspn(version, "0123456789") != 8) return 0;
    const char *rest = version + 8;
    if (*rest && (*rest != '.' || !rest[1] || rest[1 + strspn(rest + 1, "0123456789")])) return 0;
    return strtol(version, NULL, 10);
}

// ---- the check ------------------------------------------------------------------------------------------------------

static Setup *result(Setup *s, SetupState state, const char *message) {
    s->state = state;
    snprintf(s->message, sizeof s->message, "%s", message);
    return s;
}

static void judge(Setup *s, const char *newest, bool crashes) {
    char mod[64], own[64];
    const bool has_mod = readCreport(MOD_CREPORT, mod, sizeof mod);
    bool has_own = readCreport(BUILT_IN_CREPORT, own, sizeof own);
    const bool own_on = has_own && setting("modules", "creport", true);
    const HenInfo hen = henInfo();
    if (hen.okaihen) {
        // It has no creport of its own and installs over another kaiHEN, whose creport and system.json can still be there.
        has_own = false;
        own[0] = 0;
        snprintf(s->kaihen, sizeof s->kaihen, "okaihen");
    } else {
        readKaihen(s->kaihen, sizeof s->kaihen);
    }
    s->layeredfs_live = hen.layeredfs != LAYEREDFS_UNKNOWN;
    s->layeredfs = s->layeredfs_live ? hen.layeredfs == LAYEREDFS_ON : setting("layeredfs", "enabled", true);
    s->built_in = !has_mod && has_own;
    snprintf(s->creport, sizeof s->creport, "%s", has_mod ? mod : own);

    if (!has_mod && !has_own) {
        result(s, SETUP_BROKEN, "Chlorine's creport isn't installed, so new crashes won't be caught.");
        return;
    }
    if (has_mod && !mod[0]) {
        result(s, SETUP_BROKEN, "Another mod replaces creport, so Chlorine can't read new crashes.");
        return;
    }
    if (!s->layeredfs) {
        result(s, SETUP_BROKEN, "kaiHEN's LayeredFS is off, so new crashes won't be caught.");
        return;
    }
    if (!has_mod && !own_on) {
        result(s, SETUP_BROKEN, "creport is turned off in kaihen.ini, so new crashes won't be caught.");
        return;
    }

    // A built-in creport with the release's own version came with it, so the release serves it.
    const char *own_version = strchr(own, ' ');
    if (own_version && s->kaihen[0] && !strcmp(own_version + 1, s->kaihen)) return;
    if (hen.okaihen) return;
    // Ben216k's fork names the releases that serve system programs.
    if (strstr(s->kaihen, ".chlorine") || strstr(s->kaihen, ".sysprog")) return;
    const long date = plainDate(s->kaihen);
    if (date && date <= LAST_CHECKED && !has_own) {
        char message[128];
        snprintf(message, sizeof message, "Chlorine isn't supported on kaiHEN %.12s. New crashes won't be caught.", s->kaihen);
        result(s, SETUP_BROKEN, message);
        return;
    }
    const size_t n = strlen(s->creport);
    if (newest && n && !strncmp(newest, s->creport, n) && newest[n] == '\n') return;
    if (crashes && !newest) {
        result(s, SETUP_BROKEN, "The newest crash wasn't caught. This kaiHEN may not be supported.");
        return;
    }
    result(s, SETUP_UNSURE, "Can't tell if this kaiHEN is supported until something crashes.");
}

Setup checkSetup(const char *newest, bool crashes) {
    Setup s = {.state = SETUP_WORKS};
    judge(&s, newest, crashes);
    return s;
}

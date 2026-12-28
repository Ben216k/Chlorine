#include "error.h"

#include <string.h>

// The length and start of the string at `at`. False if there's no whole string there.
static bool stringAt(const uint8_t *body, size_t length, size_t at, size_t *start, size_t *n) {
    if (at >= length) return false;
    const uint8_t type = body[at];
    size_t header;
    if ((type & 0xE0) == 0xA0) {
        header = 1;
        *n = type & 0x1F;
    } else if (type == 0xD9 && at + 2 <= length) {
        header = 2;
        *n = body[at + 1];
    } else if (type == 0xDA && at + 3 <= length) {
        header = 3;
        *n = (size_t)body[at + 1] << 8 | body[at + 2];
    } else {
        return false;
    }
    *start = at + header;
    return *start <= length && *n <= length - *start;
}

bool errorField(const uint8_t *body, size_t length, const char *key, char *out, size_t size) {
    const size_t key_length = strlen(key);
    for (size_t i = 0; i < length; i++) {
        size_t start, n;
        if (!stringAt(body, length, i, &start, &n) || n != key_length || memcmp(body + start, key, n)) continue;
        if (!stringAt(body, length, start + n, &start, &n)) continue;
        if (n >= size) n = size - 1;
        memcpy(out, body + start, n);
        out[n] = 0;
        return out[0] != 0;
    }
    return false;
}

typedef struct {
    const uint8_t *data;
    size_t length, at;
} Body;

// Reads a big-endian number of `size` bytes.
static bool number(Body *b, size_t size, uint64_t *out) {
    if (size > b->length - b->at) return false;
    *out = 0;
    for (size_t i = 0; i < size; i++) *out = *out << 8 | b->data[b->at++];
    return true;
}

static bool writeBytes(FILE *f, Body *b, uint64_t n, bool text) {
    if (n > b->length - b->at) return false;
    for (uint64_t i = 0; i < n; i++) {
        const uint8_t c = b->data[b->at++];
        if (!text) fprintf(f, "%02x", c);
        else fputc(c < 0x20 ? ' ' : c, f);
    }
    return true;
}

static bool writeValue(FILE *f, Body *b, int depth);

static bool writeList(FILE *f, Body *b, uint64_t n, bool map, int depth) {
    fputc(map ? '{' : '[', f);
    for (uint64_t i = 0; i < n; i++) {
        if (i) fputs(", ", f);
        if (!writeValue(f, b, depth + 1)) return false;
        if (!map) continue;
        fputs(": ", f);
        if (!writeValue(f, b, depth + 1)) return false;
    }
    fputc(map ? '}' : ']', f);
    return true;
}

static bool writeValue(FILE *f, Body *b, int depth) {
    uint64_t type, n;
    if (depth > 8 || !number(b, 1, &type)) return false;
    if (type < 0x80) return fprintf(f, "%d", (int)type) > 0;
    if (type < 0x90) return writeList(f, b, type & 0x0F, true, depth);
    if (type < 0xA0) return writeList(f, b, type & 0x0F, false, depth);
    if (type < 0xC0) return writeBytes(f, b, type & 0x1F, true);
    if (type >= 0xE0) return fprintf(f, "%d", (int)type - 0x100) > 0;
    switch (type) {
    case 0xC0: return fputs("nil", f) >= 0;
    case 0xC2: return fputs("false", f) >= 0;
    case 0xC3: return fputs("true", f) >= 0;
    case 0xC4: case 0xC5: case 0xC6: return number(b, 1u << (type - 0xC4), &n) && writeBytes(f, b, n, false);
    case 0xCA: case 0xCB: {
        if (!number(b, type == 0xCA ? 4 : 8, &n)) return false;
        const uint32_t low = (uint32_t)n;
        float small;
        double value;
        memcpy(&small, &low, sizeof small);
        memcpy(&value, &n, sizeof value);
        return fprintf(f, "%g", type == 0xCA ? small : value) > 0;
    }
    case 0xCC: case 0xCD: case 0xCE: case 0xCF:
        return number(b, 1u << (type - 0xCC), &n) && fprintf(f, "%llu", (unsigned long long)n) > 0;
    case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
        const int size = 1 << (type - 0xD0), unused = 64 - 8 * size;
        return number(b, size, &n) && fprintf(f, "%lld", (long long)(n << unused) >> unused) > 0;
    }
    case 0xD9: case 0xDA: case 0xDB: return number(b, 1u << (type - 0xD9), &n) && writeBytes(f, b, n, true);
    case 0xDC: case 0xDD: return number(b, type == 0xDC ? 2 : 4, &n) && writeList(f, b, n, false, depth);
    case 0xDE: case 0xDF: return number(b, type == 0xDE ? 2 : 4, &n) && writeList(f, b, n, true, depth);
    default: return false;  // erpt doesn't use extension types.
    }
}

bool errorWrite(FILE *f, const uint8_t *body, size_t length) {
    Body b = {body, length, 0};
    uint64_t type, n;
    if (!number(&b, 1, &type)) return false;
    if ((type & 0xF0) == 0x80) n = type & 0x0F;
    else if ((type != 0xDE && type != 0xDF) || !number(&b, type == 0xDE ? 2 : 4, &n)) return false;
    for (uint64_t i = 0; i < n; i++) {
        if (!writeValue(f, &b, 1)) return false;
        fputs(": ", f);
        if (!writeValue(f, &b, 1)) return false;
        fputc('\n', f);
    }
    return !ferror(f);
}

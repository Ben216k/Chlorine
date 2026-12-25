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

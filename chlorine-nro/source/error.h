// Reading an error report that has no Chlorine record. Its body is a MessagePack map with string keys.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// Copies a string field's value. False if the report doesn't have it.
bool errorField(const uint8_t *body, size_t length, const char *key, char *out, size_t size);

// Writes every field to `f` on its own line. Returns false if a write fails or the body can't be read to its end.
bool errorWrite(FILE *f, const uint8_t *body, size_t length);

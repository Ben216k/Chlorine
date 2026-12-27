// The names of crashed programs. Needs ncm to be open for games.
#pragma once

#include <stddef.h>
#include <stdint.h>

// The program's name, or its ID when there's no name to read. For a game a loader ran inside another game's process,
// it's the name of the game whose process it was. `process` is a system program's process name, or empty.
void programName(uint64_t program, const char *process, char *out, size_t size);

// A name in the console's font, which has ASCII only: Latin letters lose their accents, anything else is left out.
void fold(const char *in, char *out, size_t size);

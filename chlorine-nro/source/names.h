// Names for the programs that aren't games.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Whether a program is part of the system: a module or an applet.
bool systemProgram(uint64_t program);

// A system program's name. `process` is its process name from a crash record, or empty. It's used for programs that
// aren't in the table: process names are cut to 12 characters, and the HOME Menu's is "System". False if there's no name.
bool systemName(uint64_t program, const char *process, char *out, size_t size);

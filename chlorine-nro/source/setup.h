// Whether a creport that Chlorine can read is installed and turned on.
#pragma once

#include <stdbool.h>

#ifndef CARD
#define CARD "sdmc:"
#endif

typedef struct {
    char message[77];     // why new crashes won't be caught, or empty
    char creport[64];     // the installed creport's name and version, or empty
    char kaihen[64];      // kaiHEN's version, or empty
    bool built_in;        // `creport` is kaiHEN's own, not the one in contents
    bool layeredfs;
    bool layeredfs_live;  // `layeredfs` is what HEN says, not kaihen.ini
} Setup;

typedef enum {
    LAYEREDFS_UNKNOWN,
    LAYEREDFS_ON,
    LAYEREDFS_OFF,
} LayeredFs;

// What the running HEN says (hen.c).
LayeredFs henLayeredFs(void);

Setup checkSetup(void);

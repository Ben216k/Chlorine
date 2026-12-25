// Whether crashes on this console reach Chlorine: which creport is installed, and whether this kaiHEN serves it.
#pragma once

#include <stdbool.h>

#ifndef CARD
#define CARD "sdmc:"
#endif

typedef enum {
    SETUP_WORKS,
    SETUP_UNSURE,
    SETUP_BROKEN,
} SetupState;

typedef struct {
    SetupState state;
    char message[77];     // why it's broken or unsure
    char creport[64];     // the installed creport's name and version, or empty
    char kaihen[64];      // kaiHEN's version, "okaihen", or empty
    bool built_in;        // `creport` is kaiHEN's own, not the one in contents
    bool layeredfs;
    bool layeredfs_live;  // `layeredfs` is what HEN says, not kaihen.ini
} Setup;

typedef enum {
    LAYEREDFS_UNKNOWN,
    LAYEREDFS_ON,
    LAYEREDFS_OFF,
} LayeredFs;

typedef struct {
    LayeredFs layeredfs;
    bool okaihen;
} HenInfo;

// What the running HEN says (hen.c).
HenInfo henInfo(void);

// `newest` is the newest crash's record if Chlorine caught it, and NULL if it didn't. `crashes` is whether there is a
// crash on the console at all.
Setup checkSetup(const char *newest, bool crashes);

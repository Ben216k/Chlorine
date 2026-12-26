// Names for kaiHEN's plugins and HEN. They all run as the same system program, so a crash is matched by its build ID to the
// files on the SD card.
#pragma once

#include "record.h"

// The name of the plugin or HEN that a record is for. False if it's for something else.
bool pluginName(const RecordInfo *info, char *out, size_t size);

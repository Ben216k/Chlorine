#include "names.h"

#include <stdio.h>

typedef struct {
    uint32_t id;  // the program ID without its top byte
    const char *name;
} Name;

// From 23.0.1. The modules have the names in their NPDMs, and so do the applets that have no better known one.
static const Name NAMES[] = {
    {0x0000, "fs"},
    {0x0006, "usb"},
    {0x0008, "boot2"},
    {0x0009, "settings"},
    {0x000A, "Bus"},
    {0x000B, "bluetooth"},
    {0x000C, "bcat"},
    {0x000E, "friends"},
    {0x000F, "nifm"},
    {0x0010, "ptm"},
    {0x0012, "bsdsocket"},
    {0x0013, "hid"},
    {0x0014, "audio"},
    {0x0015, "LogManager"},
    {0x0016, "wlan"},
    {0x0018, "ldn"},
    {0x0019, "nvservices"},
    {0x001A, "pcv"},
    {0x001B, "capmtp"},
    {0x001D, "pcie"},
    {0x001E, "account"},
    {0x001F, "ns"},
    {0x0020, "nfc"},
    {0x0021, "psc"},
    {0x0022, "capsrv"},
    {0x0023, "am"},
    {0x0024, "ssl"},
    {0x0025, "nim"},
    {0x002B, "erpt"},
    {0x002E, "pctl"},
    {0x002F, "npns"},
    {0x0030, "eupld"},
    {0x0031, "glue"},
    {0x0032, "eclct"},
    {0x0033, "es"},
    {0x0034, "fatal"},
    {0x0035, "grc"},
    {0x0036, "creport"},
    {0x0037, "ro"},
    {0x0039, "sdb"},
    {0x003A, "migration"},
    {0x003C, "jpegdec"},
    {0x003E, "olsc"},
    {0x0042, "pgl"},
    {0x0045, "omm"},
    {0x0046, "eth"},
    {0x0047, "imf"},
    {0x004A, "chat"},
    {0x004D, "lrp"},
    {0x004F, "nvkernel"},
    {0x0050, "ngc"},
    {0x0052, "cmptldr"},
    {0x0062, "gc"},
    {0x0063, "vi2"},
    {0x0065, "host1x"},
    {0x0070, "camera"},
    {0x0071, "capsrv2"},
    {0x0072, "adraw"},
    {0x0080, "gsvm"},
    {0x0081, "gsv1"},
    {0x0083, "gsv3"},
    {0x0084, "gsv4"},
    {0x0088, "speech"},
    {0x0089, "sdcard"},
    {0x008D, "tsec"},
    {0x1000, "HOME Menu"},
    {0x1001, "PIN Entry"},
    {0x1003, "Controllers"},
    {0x1005, "Error Viewer"},
    {0x1007, "User Select"},
    {0x1008, "Software Keyboard"},
    {0x1009, "Mii Editor"},
    {0x100C, "Overlay"},
    {0x100D, "Album"},
    {0x100E, "System Settings"},
    {0x100F, "Offline Web Browser"},
    {0x1013, "My Page"},
    {0x1015, "Maintenance Mode"},
    {0x1041, "NxSwkbd"},
    {0x1042, "SystemWeb"},
    {0x1043, "LibAppletWeb"},
    {0x1045, "News"},
    {0x1048, "Splay"},
    {0x104B, "LibAppletOff"},
    {0x104C, "QuestSA"},
    {0x104D, "Hdr"},
    {0x1054, "Vgc"},
    {0xB240, "htc.stub"},
};

bool systemProgram(uint64_t program) {
    const uint64_t top = program >> 56;
    return (top == 0x01 || top == 0x04) && (program & 0x00FFFFFFFFFFFFFFull) < 0x10000;
}

bool systemName(uint64_t program, const char *process, char *out, size_t size) {
    if (!systemProgram(program)) return false;
    const uint32_t id = program & 0xFFFF;
    const char *name = NULL;
    for (size_t i = 0; i < sizeof NAMES / sizeof *NAMES && !name; i++)
        if (NAMES[i].id == id) name = NAMES[i].name;
    if (!name && process[0]) name = process;
    if (!name) return false;
    snprintf(out, size, "%s", name);
    return true;
}

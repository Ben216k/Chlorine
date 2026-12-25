// Asks the running HEN about itself. hbloader gives a homebrew RO's session as a service override, and RO opens a HEN
// session with command 65004. On that session:
//   24  the LayeredFS status
//   32  okaihen's notification setting, which no other HEN has
#include <switch.h>

#include "setup.h"

#define PHASE_READY 10
#define PHASE_FAILED 11

static bool openHen(Service *hen) {
    const Handle override = smGetServiceOverride(smEncodeName("ldr:ro"));
    if (override == INVALID_HANDLE) return false;
    Service ro;
    serviceCreate(&ro, override);
    ro.own_handle = 0;
    Handle session = INVALID_HANDLE;
    const u64 pid = 0;
    if (R_FAILED(serviceDispatchIn(&ro, 65004, pid, .in_send_pid = true,
                                   .out_handle_attrs = {SfOutHandleAttr_HipcCopy}, .out_handles = &session)))
        return false;
    serviceCreate(hen, session);
    return true;
}

HenInfo henInfo(void) {
    HenInfo info = {LAYEREDFS_UNKNOWN, false};
    Service hen;
    if (!openHen(&hen)) return info;
    struct {
        u32 phase, result;
        u64 detail;
    } status;
    // The phases before Ready are the ones of installing it, and the ones after are the ways it's off.
    if (R_SUCCEEDED(serviceDispatchOut(&hen, 24, status))) {
        if (status.phase == PHASE_READY) info.layeredfs = LAYEREDFS_ON;
        else if (status.phase >= PHASE_FAILED) info.layeredfs = LAYEREDFS_OFF;
    }
    u8 notifications;
    info.okaihen = R_SUCCEEDED(serviceDispatchOut(&hen, 32, notifications));
    serviceClose(&hen);
    return info;
}

// Asks the running HEN whether LayeredFS is on. hbloader gives a homebrew RO's session as a service override, and RO opens
// a HEN session with command 65004. Command 24 on that session returns the LayeredFS status.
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

LayeredFs henLayeredFs(void) {
    LayeredFs layeredfs = LAYEREDFS_UNKNOWN;
    Service hen;
    if (!openHen(&hen)) return layeredfs;
    struct {
        u32 phase, result;
        u64 detail;
    } status;
    // HEN is still installing it in the phases before Ready. In the ones after, it's off.
    if (R_SUCCEEDED(serviceDispatchOut(&hen, 24, status))) {
        if (status.phase == PHASE_READY) layeredfs = LAYEREDFS_ON;
        else if (status.phase >= PHASE_FAILED) layeredfs = LAYEREDFS_OFF;
    }
    serviceClose(&hen);
    return layeredfs;
}

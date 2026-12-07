// The offline Epic Online Services stand-in (eos_standin.h), on with DM_EOS_STANDIN=1. Its calls arrive through the unimplemented-import stubs (hle.c unimpl_c): an EOS_*
// import no module defines is a named stub, and with the switch on that stub answers from here instead of returning 0. nn::ro's side (LoadModule of the SDK succeeding
// without loading it, LookupModuleSymbol giving the same stubs) is in hle_ro.c. One log line names each stood-in call, with its answer, the first time it is called
#include "hle.h"
#include "eos_standin.h"

static pthread_mutex_t g_eos_mu = PTHREAD_MUTEX_INITIALIZER;
static _Alignas(16) uint8_t g_eos_platform[64];   // the platform handle's address: the game only passes it back, the SDK's own object is opaque to it
static eos_state g_eos = {0, 0};

int eos_standin_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("DM_EOS_STANDIN"); on = e && atoi(e) == 1; if (on) LOG("EOS stand-in on (DM_EOS_STANDIN=1): EOS_* calls get offline answers"); }
    return on;
}

uint64_t eos_standin_call(const char *name, const uint64_t *regs, int first) {
    pthread_mutex_lock(&g_eos_mu);
    if (!g_eos.platform) g_eos.platform = (uint64_t)(uintptr_t)g_eos_platform;
    eos_answer a = eos_standin_answer(name, regs, &g_eos);
    pthread_mutex_unlock(&g_eos_mu);
    if (first) LOG("EOS stand-in: %s → %#llx, %s", name, (unsigned long long)a.value, a.what);
    return a.value;
}

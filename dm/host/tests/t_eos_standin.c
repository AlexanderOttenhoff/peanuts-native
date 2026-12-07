// The offline Epic Online Services stand-in's answers (eos_standin.h), driven without the host: what each EOS_* call returns on a console with no network.
#include "../eos_standin.h"
#include <assert.h>
#include <stdio.h>

static uint64_t call(const char *name, uint64_t x0, eos_state *st) {
    uint64_t args[8] = {x0};
    return eos_standin_answer(name, args, st).value;
}

int main(void) {
    eos_state st = {0, 0x7000001000};
    assert(eos_is_name("EOS_Platform_Create") && !eos_is_name("nnMain") && !eos_is_name("EOSX") && !eos_is_name(NULL));
    // No platform before EOS_Initialize; Initialize succeeds once, then reports EOS_AlreadyConfigured, as the SDK does
    assert(call("EOS_Platform_Create", 0, &st) == 0);
    assert(call("EOS_Initialize", 0, &st) == EOS_R_Success && st.initialized);
    assert(call("EOS_Initialize", 0, &st) == EOS_R_AlreadyConfigured);
    assert(call("EOS_Platform_Create", 0, &st) == 0x7000001000);
    // Every interface getter: no interface
    const char *ifs[] = {"EOS_Platform_GetAuthInterface", "EOS_Platform_GetConnectInterface", "EOS_Platform_GetUIInterface", "EOS_Platform_GetEcomInterface",
                         "EOS_Platform_GetPlayerDataStorageInterface", "EOS_Platform_GetIntegratedPlatformInterface"};
    for (unsigned i = 0; i < sizeof ifs / sizeof *ifs; i++) assert(call(ifs[i], st.platform, &st) == 0);
    assert(call("EOS_Platform_GetNetworkStatus", st.platform, &st) == EOS_NS_Offline && EOS_NS_Offline == 1);
    assert(call("EOS_Platform_SetNetworkStatus", st.platform, &st) == EOS_R_Success);
    assert(call("EOS_Platform_GetApplicationStatus", st.platform, &st) == EOS_AS_Foreground);
    assert(call("EOS_Platform_GetActiveCountryCode", st.platform, &st) == EOS_R_NotFound);
    assert(call("EOS_Platform_GetOverrideLocaleCode", st.platform, &st) == EOS_R_NotFound);
    assert(call("EOS_Platform_Tick", st.platform, &st) == 0 && call("EOS_Platform_Release", st.platform, &st) == 0);
    assert(call("EOS_Logging_SetLogLevel", 0, &st) == EOS_R_Success && call("EOS_Logging_SetCallback", 0, &st) == EOS_R_Success);
    // Result helpers
    assert(!strcmp((const char *)(uintptr_t)call("EOS_EResult_ToString", EOS_R_InvalidParameters, &st), "EOS_InvalidParameters"));
    assert(!strcmp((const char *)(uintptr_t)call("EOS_EResult_ToString", EOS_R_Success, &st), "EOS_Success"));
    assert(call("EOS_EResult_IsOperationComplete", EOS_R_NoConnection, &st) == 1 && call("EOS_EResult_IsOperationComplete", EOS_R_OperationWillRetry, &st) == 0);
    // No account offline
    assert(call("EOS_ProductUserId_IsValid", 0, &st) == 0 && call("EOS_EpicAccountId_FromString", 0, &st) == 0);
    assert(call("EOS_EpicAccountId_ToString", 0, &st) == EOS_R_InvalidParameters);
    // Calls on a (null) interface: no notification, nothing to release, a Copy fails as on a null handle; the rest return 0, as the stub did
    assert(call("EOS_UI_AddNotifyDisplaySettingsUpdated", 0, &st) == 0);
    assert(call("EOS_Connect_RemoveNotifyAuthExpiration", 0, &st) == 0);
    assert(call("EOS_Auth_Token_Release", 0, &st) == 0);
    assert(call("EOS_Auth_CopyUserAuthToken", 0, &st) == EOS_R_InvalidParameters);
    assert(call("EOS_Connect_CopyProductUserInfo", 0, &st) == EOS_R_InvalidParameters);
    assert(call("EOS_Auth_Login", 0, &st) == 0 && call("EOS_Auth_GetLoggedInAccountsCount", 0, &st) == 0);
    assert(call("EOS_Shutdown", 0, &st) == EOS_R_Success);
    puts("EOS stand-in: offline answers OK");
    return 0;
}

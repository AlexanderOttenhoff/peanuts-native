// An offline stand-in for the Epic Online Services SDK (the EOS_* C API a game imports from rom:/nro/EOSSDK-Switch-Shipping.nro), behind DM_EOS_STANDIN=1 (off by default).
// The host never loads the SDK (hle_ro.c, nro_collect.py ONLINE_SDKS): without the switch the game's LoadModule fails and its EOS_* imports stay unimplemented stubs that
// return 0, which reads as EOS_Success to every call that returns a result. With the switch, LoadModule of the SDK succeeds without loading it and each EOS_* import answers
// as the SDK does on a console with no network: EOS_Initialize succeeds, EOS_Platform_Create gives a platform handle, every EOS_Platform_Get*Interface gives no interface (null),
// the network status is offline, and the calls a game makes on a null interface fail as the SDK fails them (EOS_InvalidParameters for a Copy*, no notification for an
// AddNotify*). Every other EOS_* call returns 0, as the stub did. No callback is ever called: with no interface there is no request to complete.
// The enum values are the SDK's own (eos_result.h, eos_types.h). Kept apart from hle_eos.c, which logs and locks, so a test can drive it without the host.
#ifndef DM_EOS_STANDIN_H
#define DM_EOS_STANDIN_H
#include <stdint.h>
#include <string.h>

enum {
    EOS_R_Success = 0, EOS_R_NoConnection = 1, EOS_R_InvalidParameters = 10, EOS_R_NotConfigured = 14, EOS_R_AlreadyConfigured = 15, EOS_R_NotFound = 18,
    EOS_R_OperationWillRetry = 19,
};
enum { EOS_NS_Offline = 1 };      // EOS_ENetworkStatus: Disabled 0, Offline 1, Online 2
enum { EOS_AS_Foreground = 3 };   // EOS_EApplicationStatus: the default active state on all platforms

typedef struct { int initialized; uint64_t platform; } eos_state;   // platform: the handle EOS_Platform_Create gives (an address the caller owns, never read through)
typedef struct { uint64_t value; const char *what; } eos_answer;

static inline int eos_is_name(const char *name) { return name && !strncmp(name, "EOS_", 4); }

static inline const char *eos_result_name(uint64_t r) {
    switch ((uint32_t)r) {
        case EOS_R_Success: return "EOS_Success";
        case EOS_R_NoConnection: return "EOS_NoConnection";
        case EOS_R_InvalidParameters: return "EOS_InvalidParameters";
        case EOS_R_NotConfigured: return "EOS_NotConfigured";
        case EOS_R_AlreadyConfigured: return "EOS_AlreadyConfigured";
        case EOS_R_NotFound: return "EOS_NotFound";
        case EOS_R_OperationWillRetry: return "EOS_OperationWillRetry";
        default: return "EOS_UnexpectedError";
    }
}

static inline int eos_starts(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }
static inline int eos_ends(const char *s, const char *p) { size_t n = strlen(s), k = strlen(p); return n >= k && !strcmp(s + n - k, p); }

// The answer to one call of `name` with the guest's argument registers x0-x7 (args).
static inline eos_answer eos_standin_answer(const char *name, const uint64_t *args, eos_state *st) {
    if (!strcmp(name, "EOS_Initialize")) {   // no network needed; a second call is EOS_AlreadyConfigured, as in the SDK
        if (st->initialized) return (eos_answer){EOS_R_AlreadyConfigured, "EOS_AlreadyConfigured (initialized already)"};
        st->initialized = 1; return (eos_answer){EOS_R_Success, "EOS_Success (initialized offline)"};
    }
    if (!strcmp(name, "EOS_Shutdown")) return (eos_answer){EOS_R_Success, "EOS_Success"};
    if (!strcmp(name, "EOS_Platform_Create"))   // the SDK gives no platform before EOS_Initialize
        return st->initialized ? (eos_answer){st->platform, "a platform handle with no interfaces"} : (eos_answer){0, "null (EOS_Initialize was not called)"};
    if (!strcmp(name, "EOS_Platform_Release") || !strcmp(name, "EOS_Platform_Tick")) return (eos_answer){0, "nothing to do offline"};
    if (eos_starts(name, "EOS_Platform_Get") && eos_ends(name, "Interface")) return (eos_answer){0, "null (no interface offline)"};
    if (!strcmp(name, "EOS_Platform_GetNetworkStatus")) return (eos_answer){EOS_NS_Offline, "EOS_NS_Offline"};
    if (!strcmp(name, "EOS_Platform_SetNetworkStatus")) return (eos_answer){EOS_R_Success, "EOS_Success (stays offline)"};
    if (!strcmp(name, "EOS_Platform_GetApplicationStatus")) return (eos_answer){EOS_AS_Foreground, "EOS_AS_Foreground"};
    if (!strcmp(name, "EOS_Platform_SetApplicationStatus")) return (eos_answer){EOS_R_Success, "EOS_Success"};
    if (eos_starts(name, "EOS_Platform_Get") && eos_ends(name, "Code")) return (eos_answer){EOS_R_NotFound, "EOS_NotFound (no account country or locale offline)"};
    if (!strcmp(name, "EOS_Logging_SetCallback") || !strcmp(name, "EOS_Logging_SetLogLevel")) return (eos_answer){EOS_R_Success, "EOS_Success"};
    if (!strcmp(name, "EOS_EResult_ToString")) return (eos_answer){(uint64_t)(uintptr_t)eos_result_name(args[0]), "the result's name"};
    if (!strcmp(name, "EOS_EResult_IsOperationComplete")) return (eos_answer){(uint32_t)args[0] != EOS_R_OperationWillRetry, "true unless EOS_OperationWillRetry"};
    if (!strcmp(name, "EOS_ProductUserId_IsValid") || !strcmp(name, "EOS_EpicAccountId_IsValid")) return (eos_answer){0, "false (no account offline)"};
    if (!strcmp(name, "EOS_ProductUserId_FromString") || !strcmp(name, "EOS_EpicAccountId_FromString")) return (eos_answer){0, "null (no account offline)"};
    if (!strcmp(name, "EOS_ProductUserId_ToString") || !strcmp(name, "EOS_EpicAccountId_ToString")) return (eos_answer){EOS_R_InvalidParameters, "EOS_InvalidParameters (no account offline)"};
    // The calls of an interface (EOS_<interface>_<call>): the game can only hold a null handle
    const char *call = strchr(name + 4, '_');
    if (call) {
        call++;
        if (eos_starts(call, "AddNotify")) return (eos_answer){0, "EOS_INVALID_NOTIFICATIONID (null interface)"};
        if (eos_starts(call, "RemoveNotify") || eos_ends(call, "Release")) return (eos_answer){0, "nothing to do offline"};
        if (eos_starts(call, "Copy")) return (eos_answer){EOS_R_InvalidParameters, "EOS_InvalidParameters (null interface)"};
    }
    return (eos_answer){0, "0, as the unimplemented stub"};
}
#endif

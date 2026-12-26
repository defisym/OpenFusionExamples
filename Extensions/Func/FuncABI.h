#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { OFE_FUNC_CONDITION, OFE_FUNC_ACTION, OFE_FUNC_EXPRESSION, OFE_FUNC_MAX_ARGS = 5 };
typedef struct {
    const uint16_t* text;
    uint32_t length;
    double number;
} OFEFuncArg;
typedef int (*OFEFuncEvent)(void* context, int id);
typedef void (*OFEFuncText)(void* context, const uint16_t* text, uint32_t length);

// The Runtime owns all argument buffers. Copy the borrowed output during the callback.
// Return type followed by inputs: v void, b condition, n number, s UTF-16,
// i integer, f float, o Runtime object. Null indicates an unknown ACE.
const char* ofe_func_signature(int group, int id);
uint64_t ofe_func_create(void);
void ofe_func_destroy(uint64_t handle);
// Synchronous, reentrant on the Fusion thread. A zero event result stops dispatch.
int ofe_func_invoke(uint64_t handle, int group, int id, const OFEFuncArg args[OFE_FUNC_MAX_ARGS],
                    void* context, OFEFuncEvent event, OFEFuncText text, double* number);

#ifdef __cplusplus
}
#endif

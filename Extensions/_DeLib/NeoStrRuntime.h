#pragma once
#include <stdint.h>

// Fusion-facing ABI. Strings use UTF-16 code units. Input pointers and event
// contexts are borrowed for one call, including synchronous, nested events.
#ifdef __cplusplus
extern "C" {
#endif

typedef struct NeoStrApp NeoStrApp;
typedef struct NeoStrInstance NeoStrInstance;
typedef struct { const uint16_t* data; uint32_t size; } NeoStrString16;
typedef struct {
    double number[3];
    NeoStrString16 text[2];
} NeoStrArgs;

typedef struct {
    int32_t width, height, hotX, hotY;
    float sx, sy, angle;
    int32_t fontHeight, weight, decoration, rgb;
} NeoStrView;

typedef struct {
    void* context;
    void (*event)(void*, int32_t);
    int32_t (*active)(void*, int32_t fixed, int32_t frame, int32_t direction, int32_t animation);
    uint32_t (*texture)(void*, int32_t width, int32_t height);
    // Image -1 selects the text texture. All positions are object-relative.
    void (*blit)(void*, int32_t image, int32_t x, int32_t y, int32_t w, int32_t h, int32_t smooth);
    void (*string)(void*, NeoStrString16);
} NeoStrHost;

enum NeoStrOperation {
    NS_CONDITION, NS_ACTION, NS_EXPRESSION, NS_SET_FONT, NS_SET_COLOR, NS_FACE,
    NS_TICK, NS_DISPLAY, NS_RELEASE, NS_CONTEXT_LOST
};

NeoStrApp* NeoStr_CreateApp(void);
void NeoStr_DestroyApp(NeoStrApp* app);
// The payload starts after extHeader. Text follows the 228-byte EDITDATA v1 prefix.
NeoStrInstance* NeoStr_Create(NeoStrApp* app, const uint8_t* properties, uint32_t length, NeoStrString16 text);
void NeoStr_Destroy(NeoStrInstance* instance);
int32_t NeoStr_View(NeoStrInstance* instance, NeoStrView* view);
// A negative index imports all faces. Otherwise report a family name without registering it.
// Use a native file path for mapped fonts, or provide the contents of a Fusion resource.
int32_t NeoStr_Font(NeoStrInstance* instance, const NeoStrHost* host, const char* path,
    const uint8_t* bytes, uint32_t size, NeoStrString16 key, int32_t index);
double NeoStr_Call(NeoStrInstance* instance, const NeoStrHost* host, int32_t operation,
    int32_t id, const NeoStrArgs* args);
#ifdef __cplusplus
}
#endif

// Fusion's loader requires an Objective-C entry point. The adapter is built as Objective-C++.
#import <TargetConditionals.h>
#if TARGET_OS_SIMULATOR
__asm__(".linker_option \"-lNeoStr_iphonesimulator\"");
#else
__asm__(".linker_option \"-lNeoStr_iphoneos\"");
#endif
__asm__(".linker_option \"-lc++\"");
__asm__(".linker_option \"-framework\", \"CoreText\"");
__asm__(".linker_option \"-framework\", \"OpenGLES\"");

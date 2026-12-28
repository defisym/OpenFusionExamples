#import "OFEMixer.h"
#include "AudioRuntime.h"
#include "Mixer.h"

static const char* utf8(NSString* value) { return value.UTF8String ?: ""; }
@implementation OFEMixer {
    NSTimer* maintenance;
    uint64_t client;
    std::unique_ptr<ofe::audio::Mixer> mixer;
}
- (instancetype)init {
    if ((self = [super init])) {
        client = OFEAudio_Acquire();
        if (!client) return nil;
        try { mixer = std::make_unique<ofe::audio::Mixer>(); }
        catch (...) { return nil; }
        // No frame instance calls handleRunObject between frames.
        __weak OFEMixer* owner = self;
        maintenance = [NSTimer scheduledTimerWithTimeInterval:0.1 repeats:YES block:^(NSTimer*) {
            [owner update];
        }];
    }
    return self;
}
- (void)dealloc {
    [maintenance invalidate];
    mixer.reset();
    if (client) OFEAudio_Release(client);
}
- (void)update {
    try { mixer->update(); } catch (...) { NSLog(@"SDL_Mixer update failed"); }
}
- (void)suspend:(BOOL)value {
    try { mixer->setSuspended(value); } catch (...) { NSLog(@"SDL_Mixer interruption failed"); }
    OFEAudio_SetSuspended(client,value);
}
- (BOOL)condition:(int)op channel:(int)c exclusive:(BOOL)ex name:(NSString*)name {
    try { return mixer->condition(op,c,ex,utf8(name)); } catch (...) { return NO; }
}
- (void)action:(int)op channel:(int)c exclusive:(BOOL)ex first:(double)x second:(double)y text:(NSString*)text path:(NSString*)path {
    try {
        switch (op) {
        case 0: case 1: mixer->play(utf8(text),utf8(path),c,op==0,int(x),int(y)); break;
        case 10: case 12: mixer->cache(utf8(text),utf8(path),op==12); break;
        case 11: mixer->erase(utf8(text)); break;
        default: mixer->action(op,c,ex,x,y,utf8(text)); break;
        }
    } catch (const std::exception& e) { NSLog(@"SDL_Mixer action %d: %s",op,e.what()); }
      catch (...) { NSLog(@"SDL_Mixer action %d failed",op); }
}
- (double)number:(int)op channel:(int)c exclusive:(BOOL)ex name:(NSString*)name {
    try { return mixer->number(op,c,ex,utf8(name)); } catch (...) { return 0; }
}
- (NSString*)name:(int)c {
    try { return [NSString stringWithUTF8String:mixer->channelName(c).c_str()]; }
    catch (...) { return @""; }
}
- (NSString*)view:(NSString*)access binary:(NSString*)binary offset:(int)offset size:(int)size {
    try { return [NSString stringWithUTF8String:mixer->memoryName(utf8(access),utf8(binary),offset,size).c_str()]; }
    catch (...) { return @""; }
}
@end

#import "CRunSDL_Mixer.h"
#import "CActExtension.h"
#import "CCndExtension.h"
#import "CExtension.h"
#import "CFile.h"
#import "CRun.h"
#import "CRunApp.h"
#import "CValue.h"
#import "FusionFiles.h"
#import <OFEMixer/OFEMixer.h>
#import <OFEEncryption/CAPI.h>
#import <objc/runtime.h>

@implementation CRunSDL_Mixer {
    OFEMixer* mixer;
}
- (int)getNumberOfConditions { return 7; }
- (BOOL)createRunObject:(CFile*)file withCOB:(CCreateObjectInfo*)cob andVersion:(int)version {
    static char key;
    mixer = objc_getAssociatedObject(rh->rhApp,&key);
    if (!mixer) {
        mixer = [[[OFEMixer alloc] init] autorelease];
        objc_setAssociatedObject(rh->rhApp,&key,mixer,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    return mixer != nil;
}
- (void)destroyRunObject:(BOOL)fast { mixer = nil; }
- (int)handleRunObject { [mixer update]; return 0; }
- (void)pauseRunObject { [mixer suspend:YES]; }
- (void)continueRunObject { [mixer suspend:NO]; }
- (BOOL)condition:(int)n withCndExtension:(CCndExtension*)c {
    int channel = 0;
    BOOL ex = YES;
    NSString* name = nil;
    switch (n) {
    case 0: case 3: case 5:
        channel = [c getParamExpression:rh withNum:0];
        ex = [c getParamExpression:rh withNum:1] != 0;
        break;
    case 2: channel = [c getParamExpression:rh withNum:0]; break;
    case 6: name = [c getParamExpString:rh withNum:0]; break;
    }
    return [mixer condition:n channel:channel exclusive:ex name:name];
}
- (NSString*)temporaryAudio:(NSString*)name key:(NSString*)password {
    NSData* data = ofe::apple::read(rh->rhApp,name,nullptr);
    if (!data.length) return nil;
    if (password.length) {
        NSData* bytes = [password dataUsingEncoding:NSUTF16LittleEndianStringEncoding];
        uint8_t key[16], iv[16];
        size_t size = 0;
        NSMutableData* result = [NSMutableData dataWithLength:data.length];
        if (Encryption_DeriveKeyAndIv(bytes.bytes,bytes.length,key,iv) != ENCRYPTION_OK ||
            Encryption_DecryptBuffer(key,iv,(const uint8_t*)data.bytes,data.length,
                (uint8_t*)result.mutableBytes,result.length,&size) != ENCRYPTION_OK) return nil;
        result.length = size;
        data = result;
    }
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:[[NSUUID UUID] UUIDString]];
    return [data writeToFile:path atomically:YES] ? path : nil;
}
- (void)action:(int)n withActExtension:(CActExtension*)a {
    auto integer = [&](int i){ return [a getParamExpression:rh withNum:i]; };
    auto real = [&](int i){ return [a getParamExpDouble:rh withNum:i]; };
    auto string = [&](int i){ return [a getParamExpString:rh withNum:i] ?: @""; };
    int c = 0;
    BOOL ex = YES;
    double x = 0, y = 0;
    NSString *text = nil, *path = nil, *temp = nil;
    switch (n) {
    case 0: case 1: case 10: case 12: {
        text = string(0);
        NSString* key = string(1);
        if (n < 2) { c = integer(2); x = integer(3); y = integer(4); }
        if (n >= 10 || ![text hasPrefix:@"ofe-mixer-memory://"]) {
            if (!key.length) path = ofe::apple::localPath(rh->rhApp,text);
            if (!path) path = temp = [self temporaryAudio:text key:key];
            if (!path) { NSLog(@"SDL_Mixer cannot read audio"); return; }
        }
        break;
    }
    case 2: case 3: c = integer(0); x = integer(1); ex = integer(2) != 0; break;
    case 4: case 5: c = integer(0); ex = integer(1) != 0; break;
    case 6: c = integer(0); x = real(1); break;
    case 7: case 13: x = integer(0); break;
    case 8: c = integer(0); x = real(1); y = real(2); break;
    case 9: c = integer(0); x = integer(1); text = string(2); y = integer(3); break;
    case 11: text = string(0); break;
    case 14: case 15: c = integer(0); x = integer(1); y = integer(2); ex = integer(3) != 0; break;
    case 16: c = integer(0); x = integer(1); ex = integer(2) != 0; break;
    default: return;
    }
    [mixer action:n channel:c exclusive:ex first:x second:y text:text path:path];
    // POSIX retains the open stream until SDL_RWclose.
    if (temp) [[NSFileManager defaultManager] removeItemAtPath:temp error:nullptr];
}
- (CValue*)expression:(int)n {
    auto integer = [&](){ return [[ho getExpParam] getInt]; };
    auto string = [&](){ return [[ho getExpParam] getString]; };
    int c = 0;
    BOOL ex = YES;
    NSString* name = nil;
    switch (n) {
    case 0: case 1: case 10: case 11: case 12: case 13: c = integer(); ex = integer() != 0; break;
    case 2: case 3: c = integer(); break;
    case 4: name = string(); ex = integer() != 0; break;
    case 5: return [rh getTempString:[mixer name:integer()] ?: @""];
    case 6: string(); integer(); integer(); return [rh getTempString:@""];
    case 7: {
        NSString* access = string();
        NSString* binary = string();
        int offset = integer();
        int size = integer();
        return [rh getTempString:[mixer view:access binary:binary offset:offset size:size] ?: @""];
    }
    case 8: string(); integer(); return [rh getTempValue:0];
    case 9: break;
    default: return [rh getTempValue:0];
    }
    double result = [mixer number:n channel:c exclusive:ex name:name];
    if (n == 2 || n == 3) return [rh getTempDouble:result];
    return [rh getTempValue:(int)result];
}
@end

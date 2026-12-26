#import "CRunFunc.h"
#import "CObject.h"
#import "CRCom.h"
#import "CRSpr.h"
#import "CBitmap.h"
#import "CSpriteGen.h"
#import "CServices.h"
#import "CActExtension.h"
#import "CCndExtension.h"
#import "CExtension.h"
#import "CFile.h"
#import "CRun.h"
#import "CRunApp.h"
#import "CValue.h"
#include "../../Helpers/ObjectSelection.h"
#include <map>
extern "C" void ofe_func_message(NSString* message);
#include <string>
#include <vector>

#if defined(__APPLE__)
#import <TargetConditionals.h>
#if TARGET_OS_IPHONE
#if TARGET_OS_SIMULATOR
__asm__(".linker_option \"-lFuncCore_iphonesimulator\"");
#else
__asm__(".linker_option \"-lFuncCore_iphoneos\"");
#endif
__asm__(".linker_option \"-lc++\"");
#endif
#endif

namespace {
using Selection = FusionIOS::ObjectSelection;
using Scopes = std::map<std::u16string, Selection::Scope>;

struct Arguments {
    OFEFuncArg values[OFE_FUNC_MAX_ARGS]{};
    std::u16string strings[OFE_FUNC_MAX_ARGS];
    void set(int i, NSString* value) {
        strings[i].resize([value length]);
        if (!strings[i].empty())
            [value getCharacters:reinterpret_cast<unichar*>(&strings[i][0]) range:NSMakeRange(0, strings[i].size())];
        values[i].text = reinterpret_cast<const uint16_t*>(strings[i].data());
        values[i].length = static_cast<uint32_t>(strings[i].size());
    }
    NSString* string(int i) const {
        return [NSString stringWithCharacters:values[i].text length:values[i].length];
    }
};

struct Call {
    CRunFunc* extension;
    uint64_t owner;
    NSString* output = @"";
    NSString* name = nil;
    std::vector<FusionIOS::ObjectRef> objects;
    FusionIOS::ObjectRef current{-1,0};

    explicit Call(CRunFunc* ext) : extension(ext), owner(ext->funcHandle) {}
    CObject* resolve() const {
        CRun* run = extension->rh;
        if (current.slot < 0 || current.slot >= run->rhMaxObjects) return nil;
        CObject* object = run->rhObjectList[current.slot];
        return object && object->hoCreationId == current.generation && !(object->hoFlags & HOF_DESTROYED) ? object : nil;
    }

    static int fire(void* context, int code) {
        Call& call = *static_cast<Call*>(context);
        CRunFunc* ext = call.extension;
        // No Objective-C exception may unwind across the C callback.
        @try {
            if (code == 0) [ext->ho generateEvent:0 withParam:0];
            else {
                void* parent = ext->iteration;
                ext->iteration = &call;
                @try {
                    for (auto ref : call.objects) {
                        if (ext->funcHandle != call.owner) break;
                        call.current = ref;
                        if (call.resolve()) [ext->ho generateEvent:9 withParam:0];
                    }
                } @finally { if (ext->funcHandle == call.owner) ext->iteration = parent; }
            }
        } @catch (NSException* error) {
            NSLog(@"Func event failed: %@", error);
            return 0;
        }
        return ext->funcHandle == call.owner;
    }
    static void receive(void* context, const uint16_t* value, uint32_t count) {
        static_cast<Call*>(context)->output = [NSString stringWithCharacters:value length:count];
    }
    double invoke(int group, int code, const Arguments& args) {
        double result = 0;
        ofe_func_invoke(owner, group, code, args.values, this, fire, receive, &result);
        return result;
    }
};
}

@implementation CRunFunc
-(int)getNumberOfConditions { return 15; }
-(BOOL)createRunObject:(CFile*)file withCOB:(CCreateObjectInfo*)cob andVersion:(int)version {
    [self destroyRunObject:NO];
    (void)[file readAByte]; // This Runtime already preserves rh4ExpToken in generateEvent.
    BOOL enabled = [file readAByte] != 0;
    keepScope = [file readAByte] != 0 && enabled;
    funcHandle = ofe_func_create();
    if (enabled && funcHandle) savedScopes = new Scopes;
    return funcHandle != 0;
}
-(void)destroyRunObject:(BOOL)fast {
    ofe_func_destroy(funcHandle);
    funcHandle = 0;
    delete static_cast<Scopes*>(savedScopes);
    savedScopes = iteration = nullptr;
}
-(int)handleRunObject { return REFLAG_ONESHOT; }

-(CObject*)funcObject:(int)fixed {
    CObject* object = [ho getObjectFromFixed:fixed];
    return object && [object fixedValue] == fixed && !(object->hoFlags & HOF_DESTROYED) ? object : nil;
}

-(BOOL)condition:(int)code withCndExtension:(CCndExtension*)cnd {
    const char* sig = ofe_func_signature(OFE_FUNC_CONDITION, code);
    if (!sig || !funcHandle) return NO;
    Selection selection(rh);
    switch (code) {
    case 9: {
        int oil = Selection::GetOil(cnd, rh);
        NSString* name = [cnd getParamExpString:rh withNum:1];
        auto* active = static_cast<Call*>(iteration);
        CObject* current = active ? active->resolve() : nil;
        if (!current || ![active->name isEqualToString:name] || !selection.ObjectIsOfType(current, oil)) return NO;
        selection.SelectOneObject(current);
        return YES;
    }
    case 10: selection.SelectAll(Selection::GetOil(cnd, rh)); return YES;
    case 11: return NO;
    case 12: return rh->rhApp->parentApp != nil;
    case 13: return selection.OILHasObject([cnd getParamExpString:rh withNum:0]);
    }
    Arguments args;
    for (int i=0; sig[i+1]; ++i) {
        if (sig[i+1]=='s') args.set(i, [cnd getParamExpString:rh withNum:i]);
        else args.values[i].number = [cnd getParamExpression:rh withNum:i];
    }
    return Call(self).invoke(OFE_FUNC_CONDITION, code, args) != 0;
}

-(void)action:(int)code withActExtension:(CActExtension*)act {
    const char* sig = ofe_func_signature(OFE_FUNC_ACTION, code);
    if (!sig || !funcHandle) return;
    Arguments args;
    int oil = -1;
    CObject* object = nil;
    for (int i=0; sig[i+1]; ++i) {
        switch (sig[i+1]) {
        case 's': args.set(i, [act getParamExpString:rh withNum:i]); break;
        case 'i': args.values[i].number = [act getParamExpression:rh withNum:i]; break;
        case 'f': args.values[i].number = [act getParamExpDouble:rh withNum:i]; break;
        case 'o':
            if (code == 15 || code == 28) oil = [act getParamObjectType:rh withNum:i];
            else object = [act getParamObject:rh withNum:i];
            break;
        }
    }
    Selection selection(rh);
    Call call(self);
    auto* scopes = static_cast<Scopes*>(savedScopes);
    switch (code) {
    case 15: case 28:
        call.objects = selection.Snapshot(oil, selection.ObjectIsSelected(oil)
            ? FusionIOS::ForEachFlag_SelectedOnly : FusionIOS::ForEachFlag_Default);
        if (call.objects.empty()) return;
        call.name = args.string(1);
        // fall through to generate the event with the same scope as a normal call
    case 2: case 3:
        [self retain];
        @try { selection.KeepScopeCall(keepScope, [&] { call.invoke(OFE_FUNC_ACTION, code, args); }); }
        @finally { [self release]; }
        break;
    case 18: case 20: case 21: break; // RunOnly assert and disabled WinToast
    case 19: if (args.values[0].number) ofe_func_message(args.string(1)); break;
    case 22: case 23: case 24: case 25:
        if (code & 1) object = [self funcObject:(int)args.values[0].number];
        [self setFuncEffect:object alpha:(code <= 23) value:(int)args.values[1].number];
        break;
    case 26:
        if (scopes) {
            scopes->erase(args.strings[0]);
            scopes->emplace(args.strings[0], selection.SaveScope());
        }
        break;
    case 27:
        if (scopes) {
            auto it = scopes->find(args.strings[0]);
            if (it != scopes->end()) {
                it->second.RestoreActionState();
                selection.RestoreScope(it->second);
                scopes->erase(it);
            }
        }
        break;
    default: call.invoke(OFE_FUNC_ACTION, code, args);
    }
}

-(CValue*)expression:(int)code {
    const char* sig = ofe_func_signature(OFE_FUNC_EXPRESSION, code);
    if (!sig) return [rh getTempValue:0];
    Arguments args;
    for (int i=0; sig[i+1]; ++i) {
        CValue* value = [ho getExpParam];
        if (sig[i+1]=='s') args.set(i, [value getString]);
        else args.values[i].number = sig[i+1]=='f' ? [value getDouble] : [value getInt];
    }
    if (code == 30) return [rh getTempValue:[self funcAlpha:[self funcObject:(int)args.values[0].number]]];
    Call call(self);
    double result = call.invoke(OFE_FUNC_EXPRESSION, code, args);
    if (*sig=='s') return [rh getTempString:call.output];
    if (result >= INT32_MIN && result <= INT32_MAX && result == (int)result) return [rh getTempValue:(int)result];
    return [rh getTempDouble:result];
}
@end

@implementation CRunFunc (Platform)
-(int)funcAlpha:(CObject*)object {
    if (!object || !object->ros) return 0;
    CRSpr* sprite = object->ros;
    int mode = sprite->rsEffect & BOP_MASK;
    if ((sprite->rsEffect & BOP_RGBAFILTER) || mode == BOP_EFFECTEX)
        return 255 - ((unsigned)sprite->rsEffectParam >> 24);
    return mode == BOP_BLEND && sprite->rsEffectParam >= 0 ? 255 - SemiTranspToAlpha(sprite->rsEffectParam) : 0;
}

-(void)setFuncEffect:(CObject*)object alpha:(BOOL)alpha value:(int)value {
    if (!object || !object->ros || !object->roc || (object->hoFlags & HOF_DESTROYED)) return;
    CRSpr* sprite = object->ros;
    int mode = sprite->rsEffect & BOP_MASK;
    unsigned color = (sprite->rsEffect & BOP_RGBAFILTER) || mode == BOP_EFFECTEX ? sprite->rsEffectParam : 0xffffff;
    unsigned opacity = 255 - (alpha ? (value & 255) : [self funcAlpha:object]);
    if (!alpha) color = swapRGB(value & 0xffffff);
    sprite->rsEffectParam = (opacity << 24) | (color & 0xffffff);
    if (mode != BOP_EFFECTEX) sprite->rsEffect = (mode == BOP_BLEND ? BOP_COPY : mode) | BOP_RGBAFILTER;
    object->roc->rcChanged = YES;
    if (object->roc->rcSprite)
        [sprite->spriteGen modifSpriteEffect:object->roc->rcSprite withInkEffect:sprite->rsEffect
            andInkEffectParam:sprite->rsEffectParam andEffectShader:sprite->rsEffectShader];
}

@end

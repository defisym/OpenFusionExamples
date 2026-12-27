#import "CRunNeoPic.h"
#import "OFENeoPic.h"
#import "CRun.h"
#import "CRunApp.h"
#import "CFile.h"
#import "CObject.h"
#import "CObjInfo.h"
#import "CExtension.h"
#import "CActExtension.h"
#import "CCndExtension.h"
#import "CValue.h"
#import "CRCom.h"
#import "CRSpr.h"
#import "CBitmap.h"
#import "CImage.h"
#import "CImageBank.h"
#import "CEffectEx.h"
#import "CEffectParam.h"
#import "CRenderer.h"
#import "CServices.h"
#import <objc/runtime.h>

// The exporter builds extension sources with manual reference counting.
static char applicationKey, texturesKey, samplersKey;

@interface OFENeoPicSampler : NSObject {
@public
    OFENeoPicTexture texture;
    unsigned short bankHandle;
    CImage* image;
}
@end
@implementation OFENeoPicSampler
- (void)dealloc { [image release]; [super dealloc]; }
@end

static NSString* Normalize(NSString* path) {
    return [path stringByReplacingOccurrencesOfString:@"\\" withString:@"/"] ?: @"";
}
static NSString* Relative(NSString* path,NSString* base) {
    NSString* prefix = [base hasSuffix:@"/"] ? base : [base stringByAppendingString:@"/"];
    return [path hasPrefix:prefix] ? [path substringFromIndex:prefix.length] : path;
}

@implementation CRunNeoPic
- (int)getNumberOfConditions { return 10; }
- (BOOL)createRunObject:(CFile*)file withCOB:(CCreateObjectInfo*)cob andVersion:(int)version {
    ho->hoImgWidth = [file readAUnsignedShort];
    ho->hoImgHeight = [file readAUnsignedShort];
    library = [file readAByte] != 0;
    [file skipBytes:1];
    BOOL keep = [file readAByte] != 0;
    [file skipBytes:1];
    BOOL filter = [file readAByte] != 0;
    [file skipBytes:3];
    int limit = [file readAInt];
    [file skipBytes:4];
    BOOL clean = [file readAByte] != 0;
    [file skipBytes:3];
    int anchor = [file readAInt];
    engine = objc_getAssociatedObject(rh->rhApp,&applicationKey);
    if (!engine) {
        engine = [[[OFENeoPic alloc] init] autorelease];
        objc_setAssociatedObject(rh->rhApp,&applicationKey,engine,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        objc_setAssociatedObject(engine,&texturesKey,[NSMapTable strongToWeakObjectsMapTable],
                                 OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    [engine retain];
    object = [engine create:ho->hoOiList->oilName library:library keep:keep filter:filter
                     anchor:anchor clean:clean limit:limit];
    return object != 0;
}
- (void)resetImage {
    [image release];
    image = nil;
    imageToken = 0;
}
- (void)destroyRunObject:(BOOL)fast {
    [self resetImage];
    [samplers removeAllObjects];
    [samplers release];
    samplers = nil;
    if (object) [engine close:object];
    object = 0;
    [engine release];
    engine = nil;
}
- (void)dealloc {
    if (engine) [self destroyRunObject:YES];
    [super dealloc];
}
- (CEffectEx*)currentEffect {
    return (ho->ros->rsEffect & BOP_MASK) == BOP_EFFECTEX ? ho->hoEffect : nil;
}
- (void)syncEffect {
    if (!samplers) return;
    CEffectEx* effect = [self currentEffect];
    // Associate the dictionary with the effect so address reuse cannot revive
    // stale bindings. Retaining the effect itself would delay shader teardown.
    if (!effect || !effect->eParams || objc_getAssociatedObject(effect,&samplersKey) != samplers) {
        [samplers removeAllObjects];
        [engine clearEffectImage:object parameter:-1];
    } else {
        for (int i = 0; i < effect->nParams; ++i) {
            OFENeoPicSampler* s = [samplers objectForKey:@(i)];
            if (s && s->bankHandle != effect->eParams[i]->img_handle) {
                [samplers removeObjectForKey:@(i)];
                [engine clearEffectImage:object parameter:i];
            }
        }
    }
    if (!samplers.count) {
        [samplers release];
        samplers = nil;
    }
}
- (void)setEffectImage:(int64_t)peer path:(NSString*)path key:(NSString*)key name:(NSString*)name {
    if (library || !peer || !name.length) return;
    [self syncEffect];
    CEffectEx* effect = [self currentEffect];
    if (!effect || !effect->eParams || [effect getIndexShader] < 0) return;
    // The iOS getParamIndex: helper also accepts substrings.
    for (int i = 0; i < effect->nParams; ++i) {
        CEffectParam* param = effect->eParams[i];
        if (param->nValueType != EFFECTPARAM_SURFACE || ![param->name isEqualToString:name]) continue;
        auto texture = [engine effectImage:object peer:peer parameter:i path:Normalize(path) key:key
                                  resources:(id<OFENeoPicResources>)rh->rhApp];
        if (!texture.token) return;
        if (!samplers) {
            samplers = [[NSMutableDictionary alloc] init];
            objc_setAssociatedObject(effect,&samplersKey,samplers,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
        OFENeoPicSampler* s = [samplers objectForKey:@(i)];
        if (!s) {
            s = [[OFENeoPicSampler alloc] init];
            [samplers setObject:s forKey:@(i)];
            [s release];
        }
        if (s->texture.token != texture.token) {
            [s->image release];
            s->image = nil;
        }
        s->texture = texture;
        s->bankHandle = param->img_handle;
        ho->roc->rcChanged = YES;
        return;
    }
}
- (int)handleRunObject {
    if (!object) return 0;
    [self syncEffect];
    int events = [engine tick:object resources:(id<OFENeoPicResources>)rh->rhApp];
    for (int i = 0; i < events && object; ++i)
        [ho generateEvent:(library ? 0 : 5) withParam:0];
    if (object && !library) [self getZoneInfos];
    return library ? 0 : REFLAG_DISPLAY;
}
- (OFENeoPicFrame)prepare {
    if (!object || library) return OFENeoPicFrame{};
    const int effect = ho->ros->rsEffect, param = ho->ros->rsEffectParam;
    int rgba = -1;
    if (effect & BOP_RGBAFILTER) rgba = param;
    else if ((effect & BOP_MASK) == BOP_BLEND)
        rgba = (unsigned(SemiTranspToAlpha(param)) << 24) | 0xffffff;
    auto f = [engine frame:object x:ho->hoX y:ho->hoY windowX:rh->rhWindowX windowY:rh->rhWindowY rgba:rgba];
    if (f.token) {
        displayed = YES;
        ho->hoImgWidth = f.info[6]; ho->hoImgHeight = f.info[7];
        ho->hoImgXSpot = f.info[8]; ho->hoImgYSpot = f.info[9];
        ho->roc->rcScaleX = f.transform[0]; ho->roc->rcScaleY = f.transform[1];
        ho->roc->rcAngle = f.transform[2];
    } else if (displayed) {
        ho->hoImgWidth = ho->hoImgHeight = ho->hoImgXSpot = ho->hoImgYSpot = 0;
        displayed = NO;
        [self resetImage];
    }
    return f;
}
- (void)getZoneInfos { [self prepare]; }
- (CImage*)newImage:(OFENeoPicTexture)texture sampler:(BOOL)sampler {
    NSMapTable* cache = objc_getAssociatedObject(engine,&texturesKey);
    // Repeat sampling must not change the sprite's clamp or filtering state.
    NSNumber* token = sampler ? @(-int64_t(texture.token)) : @(texture.token);
    CImage* result = [[cache objectForKey:token] retain];
    if (result) return result;
    CBitmap* bitmap = [[CBitmap alloc] initWithoutContext:texture.width withHeight:texture.height];
    BOOL premul = (rh->rhApp->hdr2Options2 & AH2OPT2_PREMULTIPLIEDIMAGES) != 0;
    if (bitmap && bitmap->data && [engine upload:object token:texture.token rgba:bitmap->data
         capacity:size_t(texture.width)*texture.height*4 premultiply:premul])
        result = [CImage loadBitmap:bitmap]; // Exporter returns an owned CImage.
    [bitmap release];
    if (result) [cache setObject:result forKey:token];
    return result;
}
- (BOOL)applyEffectImages:(CRenderer*)renderer {
    if (!samplers) return YES;
    CEffectEx* effect = ho->hoEffect;
    int shader = ho->ros->rsEffectShader;
    if (shader < 0 || shader != [effect getIndexShader]) return YES;
    // Match Fusion's compact order, including ordinary image-bank parameters.
    // CShader has seven extra slots, with texture unit 0 reserved for the sprite.
    constexpr int maxExtras = 7;
    CImage* textures[maxExtras];
    NSString* names[maxExtras];
    int count = 0;
    for (int i = 0; i < effect->nParams; ++i) {
        CEffectParam* param = effect->eParams[i];
        if (param->nValueType != EFFECTPARAM_SURFACE) continue;
        OFENeoPicSampler* s = [samplers objectForKey:@(i)];
        CImage* extra = nil;
        if (s) {
            if (!s->image) s->image = [self newImage:s->texture sampler:YES];
            if (!s->image) return NO;
            extra = s->image;
        } else if (param->img_handle != (unsigned short)-1) {
            extra = [rh->rhApp->imageBank getImageFromHandle:param->img_handle];
        }
        if (!extra) continue;
        if (count == maxExtras) break;
        textures[count] = extra;
        names[count++] = param->name;
    }
    renderer->setEffectShader(shader);
    for (int i = 0; i < count; ++i) {
        renderer->setSurfaceTextureAtIndex(textures[i],names[i],i+1);
        [textures[i] updateTextureMode:GL_REPEAT];
    }
    renderer->removeEffectShader();
    return YES;
}
- (void)displayRunObject:(CRenderer*)renderer {
    [self syncEffect];
    auto f = [self prepare];
    if (!renderer || !f.token) return;
    auto* g = f.info;
    if (imageToken != f.token) {
        [self resetImage];
        OFENeoPicTexture texture{f.token,g[2],g[3]};
        image = [self newImage:texture sampler:NO];
        if (!image) return;
        imageToken = f.token;
    }
    [image setResampling:g[10] != 0];
    int effect = ho->ros->rsEffect, param = ho->ros->rsEffectParam;
    if (g[11] && (effect & BOP_MASK) != BOP_EFFECTEX) {
        if ((effect & BOP_MASK) == BOP_BLEND) effect = BOP_COPY;
        effect |= BOP_RGBAFILTER;
        param = g[12];
    }
    if (![self applyEffectImages:renderer]) return;
    renderer->renderScaledRotatedImage(image,f.transform[2],f.transform[0],f.transform[1],
        g[4],g[5],g[0],g[1],g[2],g[3],ho->ros->rsEffectShader,effect,param);
}
- (BOOL)condition:(int)op withCndExtension:(CCndExtension*)cnd {
    NSString* path = op == 4 ? Normalize([cnd getParamExpString:rh withNum:0]) : @"";
    return object && (op == 0 || op == 5 || [engine condition:object op:op name:path]);
}
- (void)action:(int)op withActExtension:(CActExtension*)act {
    if (!object) return;
    int64_t peer = 0;
    NSString *path = @"", *key = @"", *list = @"";
    double x = 0, y = 0, z = 0;
    auto string = [&](int i) { return [act getParamExpString:rh withNum:i]; };
    auto number = [&](int i) { return [act getParamExpDouble:rh withNum:i]; };
    if (op == 1 || op == 8 || op == 17 || op == 25 || op == 33 || op == 42) {
        CObject* selected = [act getParamObject:rh withNum:0];
        if ([selected isKindOfClass:[CExtension class]]) {
            CRunNeoPic* other = (CRunNeoPic*)((CExtension*)selected)->ext;
            if ([other isKindOfClass:[CRunNeoPic class]] && other->engine == engine) peer = other->object;
        }
    }
    switch (op) {
    case 0: case 4: case 19: case 34: case 43: path = string(0); key = string(1); break;
    case 1: case 33: case 42: path = string(1); key = string(2); break;
    case 25: {
        path = string(1);
        key = string(2);
        NSString* name = string(3);
        [self setEffectImage:peer path:path key:key name:name];
        return;
    }
    case 18: case 27:
        x = number(0); path = string(1);
        if (op == 18) key = string(2);
        if (x != 0) return;
        break;
    case 21: case 26:
        list = string(0); path = string(1);
        if (op == 26) key = string(2);
        break;
    case 3: path = string(0); break;
    case 8: path = string(1); break;
    case 17: x = number(1); break;
    case 5: case 16: x = number(0); y = number(1); z = number(2); break;
    case 6: case 10: case 28: x = number(0); y = number(1); break;
    case 7: case 14: case 20: case 36: case 39: case 40: case 41: x = number(0); break;
    case 2: case 9: case 35: case 37: case 38: case 44: case 45: break;
    default: return;
    }
    [engine change:object action:op peer:peer path:Normalize(path) key:key list:list x:x y:y z:z
         resources:(id<OFENeoPicResources>)rh->rhApp];
    if (!library) { [self getZoneInfos]; ho->roc->rcChanged = YES; }
}
- (CValue*)expression:(int)op {
    auto next = [&] { return Normalize([[ho getExpParam] getString]); };
    switch (op) {
    case 9: return [rh getTempString:[engine text:object op:14].lastPathComponent];
    case 10: case 14: case 26: case 33: return [rh getTempString:[engine text:object op:op]];
    case 11: case 12: case 13: [ho getExpParam]; [ho getExpParam]; return [rh getTempValue:0];
    case 15: return [rh getTempString:Relative([engine text:object op:14],next())];
    case 16: case 31: return [rh getTempString:@""];
    case 19: return [rh getTempString:next().lastPathComponent];
    case 20: { NSString* file = next(); return [rh getTempString:Relative(file,next())]; }
    case 22: [ho getExpParam]; return [rh getTempString:@""];
    case 23: case 24: case 25: [ho getExpParam]; return [rh getTempValue:0];
    default: {
        double value = [engine number:object op:op];
        return ((op >= 6 && op <= 8) || op == 30) ? [rh getTempDouble:value] : [rh getTempValue:int(value)];
    }
    }
}
@end

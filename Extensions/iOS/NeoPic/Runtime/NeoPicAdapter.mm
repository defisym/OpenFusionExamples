#import "CRunNeoPic.h"
#import "OFENeoPic.h"
#import "CRun.h"
#import "CRunApp.h"
#import "CFile.h"
#import "CObject.h"
#import "CObjInfo.h"
#import "CExtension.h"
#import "../../Helpers/StringListRef.h"
#import "CActExtension.h"
#import "CCndExtension.h"
#import "CValue.h"
#import "CRCom.h"
#import "CRSpr.h"
#import "CImage.h"
#import "CImageBank.h"
#import "CBkd2.h"
#import "COIList.h"
#import "CSpriteGen.h"
#include <cstring>
#import "CEffectEx.h"
#import "CEffectParam.h"
#import "CRenderer.h"
#import "CServices.h"
#import <objc/runtime.h>

// Fusion's loadBitmap makes another full RGBA copy. Allocate the final CImage
// directly and complete the metadata normally initialized by loadBitmap.
static CImage* NewRGBAImage(int width, int height) {
    if (width <= 0 || height <= 0 || width > 32768 || height > 32768 ||
        int64_t(width)*height > 67108864) return nil;
    CImage* image = [[CImage alloc] initWithWidth:width andHeight:height];
    if (!image || !image->data) { [image release]; return nil; }
    image->dataLength = size_t(width)*height*4;
    [image updateTextureMatrix];
    return image;
}

// Detect the actual exporter declaration. A missing overload keeps C++ mirroring.
template<class R>
static auto SupportsFlip(int) -> decltype(&R::renderScaledRotatedImageWrapAndFlip, bool()) {
#if __has_include("CoreMath.h")
    // Some SDK call sites use the returned matrix, but WrapAndFlip ignores it.
    // Only opt in if flipping changes the matrix in place.
    static const bool supported = [] {
        auto m = Mat3f::textureMatrix(0, 0, 8, 8, 8, 8);
        unsigned char original[sizeof(m)];
        std::memcpy(original, &m, sizeof(m));
        m.flippedTexCoord(true, false);
        return std::memcmp(original, &m, sizeof(m)) != 0;
    }();
    return supported;
#else
    return true;
#endif
}
template<class R> static bool SupportsFlip(...) { return false; }

template<class R>
static auto DrawFlip(R* r, CImage* image, const OFENeoPicFrame& f, int flip,
                     int shader, int effect, int param) -> decltype(&R::renderScaledRotatedImageWrapAndFlip, void()) {
    const int* g = f.info;
    r->renderScaledRotatedImageWrapAndFlip(image,f.transform[2],f.transform[0],f.transform[1],
        g[4],g[5],g[0],g[1],g[2],g[3],0,0,0,flip & 1,flip >> 1,g[10],1,shader,effect,param);
}
static void DrawFlip(...) {}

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
static NSString* Relative(NSString* path,NSString* base,BOOL current) {
    NSUInteger offset = base.length + (current || ![base hasSuffix:@"/"] ? 1 : 0);
    return offset <= path.length ? [path substringFromIndex:offset] : path;
}

@implementation CRunNeoPic
- (int)getNumberOfConditions { return 10; }
- (BOOL)createRunObject:(CFile*)file withCOB:(CCreateObjectInfo*)cob andVersion:(int)version {
    ho->hoImgWidth = [file readAUnsignedShort];
    ho->hoImgHeight = [file readAUnsignedShort];
    library = [file readAByte] != 0;
    callback = [file readAByte] != 0;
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
    if (object && callback)
        [engine change:object action:13 peer:0 path:@"" key:@"" list:@"" x:1 y:0 z:0
              resources:(id<OFENeoPicResources>)rh->rhApp];
    return object != 0;
}
- (OFENeoPic*)sharedRuntime { return engine; }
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
- (OFENeoPicFrame)prepareWithFlip:(int*)flip {
    if (!object || library) return OFENeoPicFrame{};
    const int effect = ho->ros->rsEffect, param = ho->ros->rsEffectParam;
    int rgba = -1;
    if (effect & BOP_RGBAFILTER) rgba = param;
    else if ((effect & BOP_MASK) == BOP_BLEND)
        rgba = (unsigned(SemiTranspToAlpha(param)) << 24) | 0xffffff;
    // The Fusion WrapAndFlip implementation explicitly disables premultiplication.
    if ((rh->rhApp->hdr2Options2 & AH2OPT2_PREMULTIPLIEDIMAGES) || !SupportsFlip<CRenderer>(0))
        flip = nullptr;
    auto f = [engine frame:object x:ho->hoX y:ho->hoY windowX:rh->rhWindowX windowY:rh->rhWindowY rgba:rgba flip:flip];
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
- (void)getZoneInfos { int flip = 0; [self prepareWithFlip:&flip]; }
- (CImage*)newImage:(OFENeoPicTexture)texture sampler:(BOOL)sampler {
    NSMapTable* cache = objc_getAssociatedObject(engine,&texturesKey);
    // Repeat sampling must not change the sprite's clamp or filtering state.
    NSNumber* token = sampler ? @(-int64_t(texture.token)) : @(texture.token);
    CImage* result = [[cache objectForKey:token] retain];
    if (result) return result;
    result = NewRGBAImage(texture.width,texture.height);
    if (!result) return nil;
    BOOL premul = (rh->rhApp->hdr2Options2 & AH2OPT2_PREMULTIPLIEDIMAGES) != 0;
    if (![engine upload:object token:texture.token rgba:result->data
         capacity:result->dataLength premultiply:premul]) {
        [result release];
        return nil;
    }
    [cache setObject:result forKey:token];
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
    int flip = 0;
    auto f = [self prepareWithFlip:&flip];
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
    if (flip) {
        DrawFlip(renderer,image,f,flip,ho->ros->rsEffectShader,effect,param);
        return;
    }
    renderer->renderScaledRotatedImage(image,f.transform[2],f.transform[0],f.transform[1],
        g[4],g[5],g[0],g[1],g[2],g[3],ho->ros->rsEffectShader,effect,param);
}
- (BOOL)condition:(int)op withCndExtension:(CCndExtension*)cnd {
    NSString* path = op == 4 ? Normalize([cnd getParamExpString:rh withNum:0]) : @"";
    return object && (op == 0 || op == 5 || [engine condition:object op:op name:path]);
}
- (void)dispatchEvents {
    BOOL begin = YES;
    while (object) {
        int event = [engine eventStep:object begin:begin];
        if (event < 0) return;
        begin = NO;
        [ho generateEvent:event withParam:0];
    }
}
- (BOOL)ensure:(NSString*)path key:(NSString*)key {
    if (!object) return NO;
    if (!library || !callback || [engine condition:object op:4 name:path]) return YES;
    [engine change:object action:0 peer:0 path:path key:key list:@"" x:0 y:0 z:0
         resources:(id<OFENeoPicResources>)rh->rhApp];
    [self dispatchEvents];
    return object && [engine condition:object op:4 name:path];
}
- (void)addBackdrop:(short)obstacle {
    int g[4]{};
    BOOL premul = (rh->rhApp->hdr2Options2 & AH2OPT2_PREMULTIPLIEDIMAGES) != 0;
    NSData* data = [engine backdrop:object geometry:g premultiply:premul];
    if (!data || data.length != size_t(g[0])*g[1]*4) return;
    CImage* source = NewRGBAImage(g[0],g[1]);
    if (!source) return;
    std::memcpy(source->data,data.bytes,data.length);
    unsigned short handle = [rh->rhApp->imageBank addImage:source withXSpot:0 andYSpot:0
                                                   andXAP:0 andYAP:0 andCount:1];
    [source release];
    if (handle == (unsigned short)-1) return;
    // addBackdrop2 takes ownership. The exported CExtension convenience
    // method has an empty implementation in this Runtime.
    CBkd2* item = [[CBkd2 alloc] initWithCRun:rh];
    item->img = handle;
    item->x = ho->hoX-g[2];
    item->y = ho->hoY-g[3];
    item->nLayer = (short)ho->hoLayer;
    item->obstacleType = obstacle;
    item->colMode = CM_BITMAP;
    item->inkEffect = ho->ros->rsEffect;
    item->inkEffectParam = ho->ros->rsEffectParam;
    if (ho->ros->rsEffectShader != -1)
        item->bkdEffectShader = [item checkOrCreateEffectIfNeeded:rh->rhApp
                                         andCOI:[rh->rhApp->OIList getOIFromHandle:ho->hoOi]];
    [rh addBackdrop2:item];
    if (ho->hoLayer == 0) rh->rh3Scrolling |= RH3SCROLLING_REDRAWALL;
}
- (void)captureFrame {
    CRenderer* renderer = rh->rhApp->renderer;
    if (!renderer || !renderer->renderScene.frameRtt) return;
    const auto& scene = renderer->renderScene;
    if (scene.width <= 0 || scene.height <= 0 || scene.width > 32768 || scene.height > 32768 ||
        int64_t(scene.width)*scene.height > 67108864) return;
    // The frame RTT already uses Fusion's swapped projection. readFBO
    // restores the previous read framebuffer and returns a retained image.
    UIImage* frame = renderer->readFBO(1);
    if (!frame) return;
    int handle = [engine publishImage:frame];
    [frame release];
    if (!handle) return;
    [engine change:object action:23 peer:0 path:@"_TempCapture" key:@"" list:@"" x:handle y:0 z:0
         resources:(id<OFENeoPicResources>)rh->rhApp];
    [engine releaseHandle:handle];
}
- (void)action:(int)op withActExtension:(CActExtension*)act {
    if (!object) return;
    int64_t peer = 0;
    CRunNeoPic* target = nil;
    NSString *path = @"", *key = @"", *list = @"";
    double x = 0, y = 0, z = 0;
    auto string = [&](int i) { return [act getParamExpString:rh withNum:i]; };
    auto number = [&](int i) { return [act getParamExpDouble:rh withNum:i]; };
    if (op == 1 || op == 8 || op == 17 || op == 25 || op == 33 || op == 42) {
        CObject* selected = [act getParamObject:rh withNum:0];
        if ([selected isKindOfClass:[CExtension class]]) {
            CRunNeoPic* other = (CRunNeoPic*)((CExtension*)selected)->ext;
            if ([other isKindOfClass:[CRunNeoPic class]] && other->engine == engine) {
                target = other;
                peer = other->object;
            }
        }
    }
    switch (op) {
    case 0: case 4: case 19: case 34: case 43: path = string(0); key = string(1); break;
    case 1: case 33: case 42: path = string(1); key = string(2); break;
    case 25: {
        path = string(1);
        key = string(2);
        NSString* name = string(3);
        if (target && target->library && [target ensure:Normalize(path) key:key] && object)
            [self setEffectImage:peer path:path key:key name:name];
        return;
    }
    case 18: case 27: {
        const int ref = [act getParamExpression:rh withNum:0];
        x = ref; path = string(1);
        if (op == 18) key = string(2);
        // Leave the zero sentinel and application-owned NeoPic handles intact.
        NSArray<NSString*>* names = ref ? OFEResolveStringList(ho, ref) : nil;
        if (names) {
            for (NSString* name in names) if ([name containsString:@"|"]) return;
            list = [names componentsJoinedByString:@"|"];
            op = op == 18 ? 26 : 21;
            x = 0;
        }
        break;
    }
    case 21: case 26:
        list = string(0); path = string(1);
        if (op == 26) key = string(2);
        break;
    case 3: case 15: path = string(0); break;
    case 11: [self addBackdrop:[act getParamAltValue:rh withNum:0]]; return;
    case 12: case 13: case 22: x = number(0); break;
    case 23: x = number(0); path = string(1); break;
    case 24: x = number(0); y = number(1); z = number(2); break;
    case 29: case 31: {
        path = Normalize(string(0));
        key = string(1);
        NSString* output = Normalize(string(2));
        int width = op == 31 ? [act getParamExpression:rh withNum:3] : 0;
        int height = op == 31 ? [act getParamExpression:rh withNum:4] : 0;
        if ([self ensure:path key:key] &&
            ![engine save:object op:op path:path key:key output:output width:width height:height
                   resources:(id<OFENeoPicResources>)rh->rhApp]) NSLog(@"NeoPic export failed");
        return;
    }
    case 30:
        [self captureFrame];
        if (!library) { [self getZoneInfos]; ho->roc->rcChanged = YES; }
        return;
    case 32: x = number(0); y = number(1); break;
    case 8: path = string(1); break;
    case 17: x = number(1); break;
    case 5: case 16: x = number(0); y = number(1); z = number(2); break;
    case 6: case 10: case 28: x = number(0); y = number(1); break;
    case 7: case 14: case 20: case 36: case 39: case 40: case 41: x = number(0); break;
    case 2: case 9: case 35: case 37: case 38: case 44: case 45: break;
    default: return;
    }
    if (op == 1 && target && (![target ensure:Normalize(path) key:key] || !object)) return;
    [engine change:object action:op peer:peer path:Normalize(path) key:key list:list x:x y:y z:z
         resources:(id<OFENeoPicResources>)rh->rhApp];
    if (op == 13) callback = x != 0;
    if (op == 0 || op == 4 || op == 22) [self dispatchEvents];
    if (object && !library) { [self getZoneInfos]; ho->roc->rcChanged = YES; }
}
- (CValue*)expression:(int)op {
    auto next = [&] { return Normalize([[ho getExpParam] getString]); };
    switch (op) {
    case 9: return [rh getTempString:[engine text:object op:14].lastPathComponent];
    case 10: case 14: case 26: case 33: return [rh getTempString:[engine text:object op:op]];
    case 11: case 32: {
        NSString* file = op == 11 ? next() : @"";
        NSString* key = op == 11 ? [[ho getExpParam] getString] : @"";
        if (op == 11 && ![self ensure:file key:key]) return [rh getTempValue:0];
        return [rh getTempValue:[engine imageHandle:object op:op path:file key:key
                                    resources:(id<OFENeoPicResources>)rh->rhApp]];
    }
    case 12: case 13: {
        int value = [[ho getExpParam] getInt];
        BOOL real = [[ho getExpParam] getInt] != 0;
        return [rh getTempValue:[engine coordinate:object op:op value:value real:real
            origin:(op == 12 ? rh->rh3DisplayX : rh->rh3DisplayY)
            extent:(op == 12 ? rh->rh3WindowSx : rh->rh3WindowSy)]];
    }
    case 15: return [rh getTempString:Relative([engine text:object op:14],next(),YES)];
    case 16: case 31: return [rh getTempString:[engine text:object op:op]];
    case 19: return [rh getTempString:next().lastPathComponent];
    case 20: { NSString* file = next(); return [rh getTempString:Relative(file,next(),NO)]; }
    case 21: return [rh getTempValue:int([engine number:object op:op])];
    case 22: case 34: {
        int index = op == 22 ? [[ho getExpParam] getInt] : 0;
        const auto* renderer = index == 0 ? glGetString(GL_RENDERER) : nullptr;
        if (op == 34) return [rh getTempValue:renderer ? 1 : 0];
        return [rh getTempString:renderer ? [NSString stringWithUTF8String:(const char*)renderer] : @""];
    }
    case 23: {
        uint64_t bytes = 0;
        if ([[ho getExpParam] getInt] == 0) {
            NSMapTable* cache = objc_getAssociatedObject(engine,&texturesKey);
            for (CImage* entry in [cache objectEnumerator]) {
                if (entry->textureId != (unsigned)-1 && entry->textureWidth > 0 && entry->textureHeight > 0)
                    bytes += uint64_t(entry->textureWidth)*entry->textureHeight*4;
            }
        }
        return [rh getTempValue:int(bytes >> 20)];
    }
    case 24: case 25: [ho getExpParam]; return [rh getTempValue:-1];
    default: {
        double value = [engine number:object op:op];
        return ((op >= 6 && op <= 8) || op == 30) ? [rh getTempDouble:value] : [rh getTempValue:int(value)];
    }
    }
}
@end

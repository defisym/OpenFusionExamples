#import <UIKit/UIKit.h>
#import <CoreText/CoreText.h>
#import <objc/runtime.h>
#import "CRenderer.h"
#import "CRunNeoStr.h"
#import "NeoStrRuntime.h"
#import "CRun.h"
#import "CRunApp.h"
#import "CExtension.h"
#import "CObject.h"
#import "CRCom.h"
#import "CRSpr.h"
#import "CRAni.h"
#import "CAnim.h"
#import "CAnimDir.h"
#import "CImage.h"
#import "CImageBank.h"
#import "CTexture.h"
#import "CRect.h"
#import "CFontInfo.h"
#import "CActExtension.h"
#import "CCndExtension.h"
#import "CFile.h"
#import "CValue.h"
#import "FusionFiles.h"
#include <vector>
#include <cmath>

@interface OFENeoStrStorage : NSObject {
@public
    NeoStrApp* app;
    CValue* generation;
    BOOL loaded;
}
@end
@implementation OFENeoStrStorage
- (void)dealloc {
    NeoStr_DestroyApp(app);
    [generation release];
    [super dealloc];
}
@end

namespace {
OFENeoStrStorage* storage(CRunApp* owner) {
    static char key;
    OFENeoStrStorage* s = objc_getAssociatedObject(owner, &key);
    if (!s || s->generation != owner->tempGValue) {
        s = [[[OFENeoStrStorage alloc] init] autorelease];
        s->generation = [owner->tempGValue retain];
        s->app = NeoStr_CreateApp();
        objc_setAssociatedObject(owner, &key, s, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    return s;
}

struct Units {
    std::vector<unichar> data;
    explicit Units(NSString* s) : data([s length]) {
        if (!data.empty()) [s getCharacters:data.data() range:NSMakeRange(0,data.size())];
    }
    NeoStrString16 view() const { return {data.data(),uint32_t(data.size())}; }
};

struct Binding {
    CRunNeoStr* extension;
    NeoStrInstance* object = nullptr;
    NeoStrView view{};
    CRenderer* renderer = nullptr;
    EAGLContext* context = nil;
    CTexture* texture = nil;
    NSString* value = nil;
    NeoStrHost host{this, event, active, prepare, blit, string};

    explicit Binding(CRunNeoStr* owner) : extension(owner) {}
    ~Binding() {
        release();
        NeoStr_Destroy(object);
        [value release];
    }
    void release() {
        const bool current = context && context == [EAGLContext currentContext];
        NeoStr_Call(object, &host, current ? NS_RELEASE : NS_CONTEXT_LOST, 0, nullptr);
        if (texture && current) glDeleteTextures(1, &texture->textureId);
        [texture release]; texture = nil;
        [context release]; context = nil;
    }
    double call(int op, int code=0, double a=0, double b=0, double c=0, NSString* s=nil) {
        const Units text(s);
        const NeoStrArgs args{{a,b,c},{text.view(),{}}};
        return NeoStr_Call(object,&host,op,code,&args);
    }
    void sync() {
        if (!NeoStr_View(object,&view)) return;
        CExtension* ho = extension->ho;
        ho->hoImgWidth = view.width; ho->hoImgHeight = view.height;
        ho->hoImgXSpot = view.hotX; ho->hoImgYSpot = view.hotY;
        ho->roc->rcScaleX = view.sx; ho->roc->rcScaleY = view.sy; ho->roc->rcAngle = view.angle;
        ho->roc->rcChanged = YES;
    }
    static void string(void* ctx, NeoStrString16 text) {
        auto& self = *static_cast<Binding*>(ctx);
        [self.value release];
        self.value = [[NSString alloc] initWithCharacters:text.data length:text.size];
    }
    static void event(void* ctx, int32_t code) {
        auto& self = *static_cast<Binding*>(ctx);
        if (self.object) [self.extension->ho generateEvent:code withParam:0];
    }
    static int32_t active(void* ctx, int32_t fixed, int32_t frame, int32_t direction, int32_t animation) {
        CObject* o = [static_cast<Binding*>(ctx)->extension->ho getObjectFromFixed:fixed];
        if (!o || (o->hoFlags & HOF_DESTROYED) || !o->roa || !o->roa->raAnimOffset ||
            frame < 0 || direction < 0 || direction >= 32 || animation < 0) return -1;
        CAnimDir* dir = o->roa->raAnimOffset->anDirs[direction];
        return dir && frame < dir->adNumberOfFrame ? dir->adFrames[frame] : -1;
    }
    static uint32_t prepare(void* ctx, int32_t w, int32_t h) {
        auto& self = *static_cast<Binding*>(ctx);
        self.renderer->flush();
        auto& t = self.texture;
        if (t && t->width == w && t->height == h) return t->textureId;
        GLint binding = 0, limit = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &binding);
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
        if (w <= 0 || h <= 0 || w > limit || h > limit) return 0;
        CTexture* next = [[CTexture alloc] init];
        next->width = next->originalWidth = next->textureWidth = w;
        next->height = next->originalHeight = next->textureHeight = h;
        next->bPrunable = NO;
        next->handle = (unsigned short)-1;
        next->premultimage = self.extension->rh->rhApp->bPremultiply;
        next->coordsAreSwapped = YES;
        [next updateTextureMatrix];
        glGenTextures(1, &next->textureId);
        glBindTexture(GL_TEXTURE_2D, next->textureId);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        next->resample = YES;
        [next updateFilterNoBind];
        if (t) {
            if (GLuint(binding) == t->textureId) binding = 0;
            glDeleteTextures(1,&t->textureId);
            [t release];
        }
        t = next;
        glBindTexture(GL_TEXTURE_2D,GLuint(binding));
        return t->textureId;
    }
    static void blit(void* ctx,int32_t image,int32_t x,int32_t y,int32_t w,int32_t h,int32_t smooth) {
        auto& self = *static_cast<Binding*>(ctx);
        CRun* run = self.extension->rh;
        CExtension* obj = self.extension->ho;
        if (image < -1 || image >= 65535) return;
        CTexture* tex = image == -1 ? self.texture : [run->rhApp->imageBank getImageFromHandle:(unsigned short)image];
        if (!tex) return;
        BOOL old = tex->resample;
        if (old != !!smooth) [tex setResampling:!!smooth];
        auto& v = self.view;
        self.renderer->renderScaledRotatedImage(tex, v.angle,v.sx,v.sy,v.hotX-x,v.hotY-y,
            obj->hoX-run->rhWindowX,obj->hoY-run->rhWindowY,w,h,
            obj->ros->rsEffectShader,obj->ros->rsEffect,obj->ros->rsEffectParam);
        if (old != !!smooth) { self.renderer->flush(); [tex setResampling:old]; }
    }
    void font(NSString* path, NSString* key, int index) {
        if (!path.length) return;
        const Units password(key);
        NSURL* url = [path hasPrefix:@"file://"] ? [NSURL URLWithString:path] : [NSURL fileURLWithPath:path];
        BOOL scoped = [url startAccessingSecurityScopedResource];
        @try {
            NSFileManager* fm = [NSFileManager defaultManager];
            BOOL folder = NO;
            NSString* local = path.isAbsolutePath || [path hasPrefix:@"file://"] ? url.path :
                ofe::apple::localPath(extension->rh->rhApp,path);
            if (local && [fm fileExistsAtPath:local isDirectory:&folder]) {
                if (folder && index < 0) {
                    NSArray* entries = [fm contentsOfDirectoryAtPath:local error:nullptr];
                    for (NSString* name in [entries sortedArrayUsingSelector:@selector(compare:)]) {
                        if (!key.length && ![@[@"ttf",@"otf",@"ttc",@"otc"] containsObject:name.pathExtension.lowercaseString]) continue;
                        NSString* item = [local stringByAppendingPathComponent:name];
                        if ([[[fm attributesOfItemAtPath:item error:nullptr] fileType] isEqual:NSFileTypeRegular])
                            NeoStr_Font(object,&host,item.fileSystemRepresentation,nullptr,0,password.view(),-1);
                    }
                } else if (!folder) NeoStr_Font(object,&host,local.fileSystemRepresentation,nullptr,0,password.view(),index);
            } else {
                NSData* data = [extension->rh->rhApp loadResourceData:path];
                if (data.length && data.length <= UINT32_MAX)
                    NeoStr_Font(object,&host,nullptr,(const uint8_t*)data.bytes,uint32_t(data.length),password.view(),index);
            }
        } @finally { if (scoped) [url stopAccessingSecurityScopedResource]; }
    }
    void systemFont(NSString* name) {
        CTFontRef face = CTFontCreateWithName((CFStringRef)name, 16, nullptr);
        if (!face) return;
        CFURLRef url = (CFURLRef)CTFontCopyAttribute(face, kCTFontURLAttribute);
        if (url) { font([(NSURL*)url path],nil,-1); CFRelease(url); }
        CFRelease(face);
    }
};
}

#include <memory>
using Owner = std::shared_ptr<Binding>;

@implementation CRunNeoStr
- (int)getNumberOfConditions { return 4; }
- (BOOL)createRunObject:(CFile*)file withCOB:(CCreateObjectInfo*)cob andVersion:(int)version {
    uint8_t bytes[228] = {};
    [file readACharBuffer:(char*)bytes withLength:sizeof(bytes)];
    Units text([file readAString]);
    OFENeoStrStorage* resources = storage(rh->rhApp);
    auto owner = std::make_shared<Binding>(self);
    owner->object = NeoStr_Create(resources->app,bytes,sizeof(bytes),text.view());
    if (!owner->object) return NO;
    native = new Owner(owner);
    owner->sync();
    if (!resources->loaded) {
        owner->systemFont([UIFont systemFontOfSize:16].fontName);
        owner->systemFont(@"PingFangSC-Regular");
        owner->systemFont(@"HiraginoSans-W3");
        resources->loaded = YES;
    }
    owner->call(NS_FACE);
    if (owner->value.length) owner->systemFont(owner->value);
    return YES;
}
- (void)destroyRunObject:(BOOL)fast {
    auto* ref = static_cast<Owner*>(native);
    native = nullptr;
    if (!ref) return;
    auto& b = **ref;
    b.release();
    NeoStr_Destroy(b.object); b.object=nullptr;
    delete ref;
}
- (int)handleRunObject {
    if (!native) return 0;
    auto owner = *static_cast<Owner*>(native);
    return owner->call(NS_TICK,rh->rhApp->gaCxWin,ho->hoX-rh->rhWindowX,ho->hoY-rh->rhWindowY,
        rh->rhApp->gaCyWin) ? REFLAG_DISPLAY : 0;
}
- (void)displayRunObject:(CRenderer*)renderer {
    if (!native || !renderer) return;
    auto owner = *static_cast<Owner*>(native);
    EAGLContext* current = [EAGLContext currentContext];
    if (!current || current.API != kEAGLRenderingAPIOpenGLES3) return;
    if (owner->context != current) {
        if (owner->context) owner->release();
        owner->context = [current retain];
    }
    owner->renderer = renderer;
    owner->call(NS_DISPLAY,rh->rhApp->bPremultiply);
    owner->renderer = nullptr;
}
- (BOOL)condition:(int)code withCndExtension:(CCndExtension*)c {
    if (!native) return NO;
    auto owner = *static_cast<Owner*>(native);
    if (code == 3) {
        int x=[c getParamExpression:rh withNum:0]-ho->hoX;
        int y=[c getParamExpression:rh withNum:1]-ho->hoY;
        return owner->call(NS_CONDITION,code,x,y,0,[c getParamExpString:rh withNum:2]) != 0;
    }
    return owner->call(NS_CONDITION,code,0,0,0,code==2 ? nil : [c getParamExpString:rh withNum:0]) != 0;
}
- (void)action:(int)code withActExtension:(CActExtension*)act {
    if (!native) return;
    auto owner = *static_cast<Owner*>(native);
    double a=0,b=0,c=0;
    NSString* s=nil;
    auto integer = [&](int i) { return [act getParamExpression:rh withNum:i]; };
    auto real = [&](int i) { return [act getParamExpDouble:rh withNum:i]; };
    auto string = [&](int i) { return [[[act getParamExpString:rh withNum:i] copy] autorelease]; };
    switch (code) {
        case 0: case 10: case 25: a=integer(0); b=integer(1); break;
        case 1: case 6: case 7: case 27: case 28: case 34: s=string(0); break;
        case 2: case 3: case 4: case 5: case 16: case 17: case 20: case 30: case 31: a=integer(0); break;
        case 8: case 19: a=integer(0); b=integer(1); c=integer(2); break;
        case 9: case 14: case 26: case 33: a=real(0); b=real(1); break;
        case 11: case 15: a=real(0); break;
        case 12: s=string(0); owner->font(s,string(1),-1); return;
        case 13: case 18: {
            CObject* target=[act getParamObject:rh withNum:0];
            if (code==18) s=string(1);
            if (!target || (target->hoFlags & HOF_DESTROYED)) return;
            a=[target fixedValue];
            break;
        }
        case 21: case 22: case 23: case 32: break;
        case 24: a=real(0); b=integer(1); break;
        case 29: a=real(0); s=string(1); break;
        default: return;
    }
    owner->call(NS_ACTION,code,a,b,c,s);
    if (code==0 || (code>=8 && code<=11)) owner->sync();
    else if (owner->object) ho->roc->rcChanged=YES;
}
- (CValue*)expression:(int)code {
    if (!native) return [rh getTempValue:0];
    auto owner=*static_cast<Owner*>(native);
    int a=0,b=0;
    NSString* s=nil;
    auto string = [&] { return [[[[ho getExpParam] getString] copy] autorelease]; };
    auto integer = [&] { return [[ho getExpParam] getInt]; };
    switch (code) {
        case 16: {
            NSString* file=string();
            NSString* key=string();
            int index=integer();
            [owner->value release]; owner->value=nil;
            if(index>=0) owner->font(file,key,index);
            return [rh getTempString:owner->value ?: @""];
        }
        case 17: case 18: case 29: case 39: a=integer(); break;
        case 24: case 26: case 31: s=string(); a=integer(); if(code==31) b=integer(); break;
        case 25: case 27: s=string(); break;
    }
    double number=owner->call(NS_EXPRESSION,code,a,b,0,s);
    switch(code) {
        case 0: case 24: case 25: case 29: case 31: case 37: case 39: case 40: case 43: case 44:
            return [rh getTempString:owner->value ?: @""];
        case 13: case 14: case 15: case 19: case 20: case 21: case 32: case 35: case 36: case 41: case 42:
            return [rh getTempDouble:number];
        default: return [rh getTempValue:int(number)];
    }
}
- (CFontInfo*)getRunObjectFont {
    if (!native) return nil;
    auto owner=*static_cast<Owner*>(native);
    owner->call(NS_FACE);
    auto& v=owner->view;
    CFontInfo* info=[[[CFontInfo alloc] init] autorelease];
    [info setName:owner->value];
    info->lfHeight=std::abs(v.fontHeight); info->lfWeight=v.weight;
    info->lfItalic=v.decoration&1; info->lfUnderline=(v.decoration>>1)&1; info->lfStrikeOut=(v.decoration>>2)&1;
    return info;
}
- (void)setRunObjectFont:(CFontInfo*)info withRect:(CRect)rc {
    if (!native || !info) return;
    auto owner=*static_cast<Owner*>(native);
    owner->systemFont(info->lfFaceName);
    owner->call(NS_SET_FONT,0,-std::abs(info->lfHeight),info->lfWeight,
        (info->lfItalic?1:0)|(info->lfUnderline?2:0)|(info->lfStrikeOut?4:0),info->lfFaceName);
    if (!rc.isNil()) owner->call(NS_ACTION,0,rc.width(),rc.height());
    owner->sync();
}
- (int)getRunObjectTextColor {
    return native ? (*static_cast<Owner*>(native))->view.rgb : 0;
}
- (void)setRunObjectTextColor:(int)rgb {
    if (!native) return;
    auto owner=*static_cast<Owner*>(native);
    owner->call(NS_SET_COLOR,rgb);
    owner->sync();
}
@end

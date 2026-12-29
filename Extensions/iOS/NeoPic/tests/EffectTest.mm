// Run the exported MRC adapter on macOS with a recording renderer and ABI stub.
// The separate iOS link check uses the actual NeoPic and encryption binaries.
#import "FusionFixture.h"
#import "CRunNeoPic.h"
#import "OFENeoPic.h"
#include <cassert>
#include <cstdlib>

static bool readLibrary;
static int operation,changes,released;
@implementation UIImage
@end
UIImage* CRenderer::readFBO(int scene) {
    assert(scene == 1);
    return [[UIImage alloc] init];
}
static CExtension* lib;
static NSString* name;
static int loads, cleared, live, draws, unit;
static bool active;
static CImage* bank;
static CTexture* bound[3];

@interface CRunNeoPic (Test)
- (BOOL)createRunObject:(CFile*)file withCOB:(CCreateObjectInfo*)cob andVersion:(int)version;
- (void)action:(int)op withActExtension:(CActExtension*)act;
- (void)displayRunObject:(CRenderer*)renderer;
- (void)destroyRunObject:(BOOL)fast;
@end

@implementation CFile
- (unsigned short)readAUnsignedShort { return 1; }
- (int)readAInt { return 0; }
- (unsigned char)readAByte { bool value = readLibrary; readLibrary = false; return value; }
- (void)skipBytes:(NSUInteger)n {}
@end
@implementation CCndExtension
- (NSString*)getParamExpString:(CRun*)run withNum:(int)i {
    if (operation == 31) return i == 0 ? @"input" : i == 1 ? @"key" : @"out.png";
    assert(i >= 1 && i <= 3);
    return i == 1 ? @"dir\\file" : i == 2 ? @"password" : name;
}
@end
@implementation CActExtension
- (CObject*)getParamObject:(CRun*)run withNum:(int)i { assert(i == 0); return lib; }
- (int)getParamExpression:(CRun*)run withNum:(int)i { return i*10; }
- (short)getParamAltValue:(CRun*)run withNum:(int)i { return 2; }
- (double)getParamExpDouble:(CRun*)run withNum:(int)i { return i == 1 ? 1.5 : i+2; }
@end

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wincomplete-implementation"
@implementation OFENeoPic
- (int64_t)create:(NSString*)key library:(BOOL)library keep:(BOOL)keep filter:(BOOL)filter
           anchor:(int)anchor clean:(BOOL)clean limit:(int)limit {
    assert(library == [key isEqualToString:@"Lib"]);
    return library ? 1 : 2;
}
- (void)close:(int64_t)object {}
- (int)publishImage:(UIImage*)image { assert(image); return 72; }
- (void)releaseHandle:(int)handle { assert(handle == 72); ++released; }
- (NSData*)backdrop:(int64_t)object geometry:(int*)g premultiply:(BOOL)premultiply {
    unsigned int value = 0xff112233;
    g[0] = g[1] = 1;
    return [NSData dataWithBytes:&value length:4];
}
- (void)change:(int64_t)object action:(int)op peer:(int64_t)peer path:(NSString*)path
           key:(NSString*)key list:(NSString*)list x:(double)x y:(double)y z:(double)z
     resources:(id<OFENeoPicResources>)resources {
    assert(object == 2);
    if (operation == 30) assert(op == 23 && x == 72 && [path isEqualToString:@"_TempCapture"]);
    else assert(op == 24 && x == 2 && y == 1.5 && z == 4);
    ++changes;
}
- (BOOL)save:(int64_t)object op:(int)op path:(NSString*)path key:(NSString*)key output:(NSString*)output
       width:(int)w height:(int)h resources:(id<OFENeoPicResources>)resources {
    assert(object == 2 && op == 31 && w == 30 && h == 40);
    assert([path isEqualToString:@"input"] && [key isEqualToString:@"key"] && [output isEqualToString:@"out.png"]);
    ++changes;
    return YES;
}
- (OFENeoPicTexture)effectImage:(int64_t)object peer:(int64_t)peer parameter:(int)index
                           path:(NSString*)path key:(NSString*)key resources:(id<OFENeoPicResources>)resources {
    assert(object == 2 && peer == 1 && [path isEqualToString:@"dir/file"] && [key isEqualToString:@"password"]);
    assert(index == ([name isEqualToString:@"mask"] ? 3 : 1));
    ++loads;
    return {8,1,1};
}
- (void)clearEffectImage:(int64_t)object parameter:(int)index {
    assert(object == 2 && index == (cleared == 0 ? 3 : -1));
    ++cleared;
}
- (OFENeoPicFrame)frame:(int64_t)object x:(int)x y:(int)y windowX:(int)wx windowY:(int)wy rgba:(int)rgba flip:(int*)flip {
    OFENeoPicFrame f{};
    if (flip && draws == 1) *flip = 3;
    f.transform[0] = f.transform[1] = 1;
    f.token = 8; // The same pixels have separate sprite and repeat textures.
    f.info[2] = f.info[3] = 1;
    return f;
}
- (BOOL)upload:(int64_t)object token:(uint64_t)token rgba:(void*)data capacity:(size_t)n premultiply:(BOOL)p {
    assert(object == 2 && token == 8 && n == 4);
    return YES;
}
@end
#pragma clang diagnostic pop

@implementation CBitmap
- (id)initWithoutContext:(int)w withHeight:(int)h {
    if ((self = [super init])) data = (unsigned int*)calloc(w*h,4);
    return self;
}
- (void)dealloc { free(data); [super dealloc]; }
@end
@implementation CImageBank
- (unsigned short)addImage:(CImage*)source withXSpot:(short)x andYSpot:(short)y andXAP:(short)xa
                   andYAP:(short)ya andCount:(short)count { return 12; }
- (CImage*)getImageFromHandle:(unsigned short)handle { assert(handle == 12); return bank; }
@end
@implementation CTexture
- (void)updateTextureMode:(int)mode { assert(mode == GL_REPEAT); }
@end
@implementation CImage
- (id)initWithWidth:(int)width andHeight:(int)height {
    if ((self = [self init])) data = (unsigned int*)calloc(size_t(width)*height,4);
    return self;
}
- (void)updateTextureMatrix { assert(data && dataLength > 0); }
+ (CImage*)loadBitmap:(CBitmap*)bitmap { return [[CImage alloc] init]; }
- (id)init { if ((self = [super init])) ++live; return self; }
- (void)setResampling:(BOOL)enabled {}
- (void)dealloc { free(data); --live; [super dealloc]; }
@end
void CRenderer::setEffectShader(int s) { assert(!active && s == 42); active = true; unit = 0; }
void CRenderer::setSurfaceTextureAtIndex(CTexture* image,NSString* param,int i) {
    assert(active && i == unit+1 && i <= 3);
    assert([param isEqualToString:(i == 1 ? @"base" : i == 2 ? @"mask2" : @"mask")]);
    bound[unit++] = image;
}
void CRenderer::removeEffectShader() { assert(active && unit == 3); active = false; }
void CRenderer::renderScaledRotatedImage(CImage* image,float,float,float,int,int,int,int,int,int,int shader,int op,int) {
    assert(!active && image != bound[1] && shader == 42 && op == BOP_EFFECTEX);
    ++draws;
}

void CRenderer::renderScaledRotatedImageWrapAndFlip(CImage* image,float angle,float sx,float sy,
        int hx,int hy,int x,int y,int w,int h,int ox,int oy,int wrap,int fx,int fy,int filter,
        int transp,int shader,int op,int param) {
    assert(draws == 1 && fx && fy && !wrap && !ox && !oy && sx == 1 && sy == 1);
    renderScaledRotatedImage(image,angle,sx,sy,hx,hy,x,y,w,h,shader,op,param);
}

static CRunNeoPic* make(CRun* run,NSString* key) {
    CRunNeoPic* o = [[CRunNeoPic alloc] init];
    o->rh = run;
    o->ho = [[[CExtension alloc] init] autorelease];
    o->ho->ext = o;
    o->ho->hoOiList = [[[CObjInfo alloc] init] autorelease];
    o->ho->hoOiList->oilName = key;
    o->ho->roc = [[[CRCom alloc] init] autorelease];
    o->ho->ros = [[[CRSpr alloc] init] autorelease];
    readLibrary = [key isEqualToString:@"Lib"];
    BOOL created = [o createRunObject:[[[CFile alloc] init] autorelease] withCOB:nil andVersion:(readLibrary ? 2 : 1)];
    assert(created);
    return o;
}

int main() {
    @autoreleasepool {
        CRun* run = [[[CRun alloc] init] autorelease];
        run->rhApp = [[[CRunApp alloc] init] autorelease];
        run->rhApp->imageBank = [[[CImageBank alloc] init] autorelease];
        CRunNeoPic* source = make(run,@"Lib");
        lib = source->ho;
        CRunNeoPic* pic = make(run,@"Sprite");
        pic->ho->ros->rsEffect = BOP_EFFECTEX;
        pic->ho->ros->rsEffectShader = 42;
        CEffectEx* effect = [[[CEffectEx alloc] init] autorelease];
        pic->ho->hoEffect = effect;
        CEffectParam* params[4];
        NSString* labels[] = {@"base",@"mask2",@"tint",@"mask"};
        for (int i = 0; i < 4; ++i) {
            params[i] = [[[CEffectParam alloc] init] autorelease];
            params[i]->name = labels[i];
            params[i]->nValueType = i == 2 ? 1 : EFFECTPARAM_SURFACE;
            params[i]->img_handle = i == 0 ? 12 : (unsigned short)-1;
        }
        effect->eParams = params;
        effect->nParams = 4;
        CActExtension* act = [[[CActExtension alloc] init] autorelease];
        for (NSString* label in @[@"mas",@"tint",@"mask",@"mask2"]) {
            name = label;
            [pic action:25 withActExtension:act];
        }
        assert(loads == 2 && pic->ho->roc->rcChanged);
        bank = [[CImage alloc] init];
        CRenderer renderer;
        @autoreleasepool { [pic displayRunObject:&renderer]; }
        assert(draws == 1 && bound[0] == bank && bound[1] == bound[2] && live == 3);
        params[3]->img_handle = 12;
        @autoreleasepool { [pic displayRunObject:&renderer]; }
        assert(draws == 2 && bound[2] == bank && cleared == 1);
        pic->ho->hoEffect = nil;
        @autoreleasepool { [pic displayRunObject:&renderer]; }
        assert(cleared == 2 && live == 2);
        run->rhApp->renderer = &renderer;
        renderer.renderScene = {&renderer,2,2};
        pic->ho->ros->rsEffectShader = -1;
        operation = 11;
        [pic action:operation withActExtension:act];
        assert(run->rh3Scrolling == (2 | RH3SCROLLING_REDRAWALL));
        operation = 24;
        [pic action:operation withActExtension:act];
        operation = 30;
        [pic action:operation withActExtension:act];
        operation = 31;
        [pic action:operation withActExtension:act];
        assert(changes == 3 && released == 1);
        NSLog(@"PASS NeoPic backdrop, blur, frame capture and scaled export dispatch");
        [pic destroyRunObject:NO];
        [pic release];
        [source release];
        [bank release];
        assert(live == 0);
        NSLog(@"PASS NeoPic Action 25, mixed sampler order, replacement and MRC teardown");
    }
}

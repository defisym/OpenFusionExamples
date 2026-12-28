// Exporter symbols shared by the host behavior test and the iOS link check.
// Do not include these in the .ext or link them into a Fusion application.
#import "FusionFixture.h"

// The non-fragile Objective-C ABI resolves ivar offsets at link time.
@implementation CObjInfo
@end
@implementation CRCom
@end
@implementation CRSpr
@end
@implementation CEffectParam
@end
@implementation CEffectEx
- (int)getIndexShader { return 42; }
@end
@implementation CRunApp
- (NSData*)loadResourceData:(NSString*)path { return nil; }
@end
@implementation CBkd2
- (id)initWithCRun:(CRun*)run { return [super init]; }
- (int)checkOrCreateEffectIfNeeded:(CRunApp*)app andCOI:(id)oi { return -1; }
@end
#ifndef NEOPIC_HOST_TEST
UIImage* CRenderer::readFBO(int) { return nil; }
#endif
@implementation CRun
- (void)addBackdrop2:(CBkd2*)item {
    rh3Scrolling = item->obstacleType;
    [item release];
}
- (CValue*)getTempDouble:(double)d { return nil; }
- (CValue*)getTempValue:(int)n { return nil; }
- (CValue*)getTempString:(NSString*)s { return nil; }
@end
@implementation CRunExtension
- (void)getZoneInfos {}
@end
@implementation CObject
- (int)fixedValue { return 0; }
- (void)generateEvent:(int)event withParam:(int)param {}
@end
@implementation CExtension
- (CObject*)getObjectFromFixed:(int)ref { return nil; }
- (CValue*)getExpParam { return nil; }
@end
int SemiTranspToAlpha(int value) { return 255 - 2 * value; }
#ifndef NEOPIC_HOST_TEST
@implementation CBitmap
- (id)initWithoutContext:(int)width withHeight:(int)height { return [super init]; }
@end
@implementation CTexture
- (void)updateTextureMode:(int)mode {}
@end
@implementation CImage
- (id)initWithWidth:(int)width andHeight:(int)height { return [super init]; }
- (void)updateTextureMatrix {}
+ (CImage*)loadBitmap:(CBitmap*)bitmap { return nil; }
- (void)setResampling:(BOOL)enabled {}
@end

void CRenderer::setEffectShader(int) {}
void CRenderer::setSurfaceTextureAtIndex(CTexture*,NSString*,int) {}
void CRenderer::removeEffectShader() {}
void CRenderer::renderScaledRotatedImageWrapAndFlip(CImage*,float,float,float,int,int,int,int,int,int,int,int,int,int,int,int,int,int,int,int) {}
void CRenderer::renderScaledRotatedImage(CImage*,float,float,float,int,int,int,int,int,int,int,int,int) {}
int main() { return 0; }
#endif

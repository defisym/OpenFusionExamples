// Link-only definitions for the small set of exporter symbols NeoPic references.
// Do not include these in the .ext or link them into a Fusion application.
#import "FusionFixture.h"

// The non-fragile Objective-C ABI resolves ivar offsets at link time.
@implementation CObjInfo
@end
@implementation CRCom
@end
@implementation CRSpr
@end
@implementation CRunApp
- (NSData*)loadResourceData:(NSString*)path { return nil; }
@end
@implementation CRun
- (CValue*)getTempDouble:(double)d { return nil; }
- (CValue*)getTempValue:(int)n { return nil; }
- (CValue*)getTempString:(NSString*)s { return nil; }
@end
@implementation CRunExtension
- (void)getZoneInfos {}
@end
@implementation CObject
- (void)generateEvent:(int)event withParam:(int)param {}
@end
@implementation CExtension
- (CValue*)getExpParam { return nil; }
@end
@implementation CBitmap
- (id)initWithoutContext:(int)width withHeight:(int)height { return [super init]; }
@end
@implementation CImage
+ (CImage*)loadBitmap:(CBitmap*)bitmap { return nil; }
- (void)setResampling:(BOOL)enabled {}
@end

int SemiTranspToAlpha(int value) { return 255 - 2 * value; }
void CRenderer::renderScaledRotatedImage(CImage*,float,float,float,int,int,int,int,int,int,int,int,int) {}
int main() { return 0; }

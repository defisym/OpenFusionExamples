#pragma once
#import <Foundation/Foundation.h>

// Only signatures touched by the exporter glue. No licensed SDK is needed in CI.
@class CCreateObjectInfo, CRunExtension, CRun, CValue, CRunApp;
@interface UIImage : NSObject
@end
enum { CM_BITMAP=1, RH3SCROLLING_REDRAWALL=4, GL_RENDERER=7937 };
static inline const unsigned char* glGetString(int) { return (const unsigned char*)"test"; }
@interface COIList : NSObject
- (id)getOIFromHandle:(short)handle;
@end
@interface CBkd2 : NSObject {
@public unsigned short img; int x,y,inkEffect,inkEffectParam,bkdEffectShader;
    short nLayer,obstacleType,colMode;
}
- (id)initWithCRun:(CRun*)run;
- (int)checkOrCreateEffectIfNeeded:(CRunApp*)app andCOI:(id)oi;
@end
class CRenderer;
enum { HOF_DESTROYED=1, REFLAG_DISPLAY=1, BOP_COPY=0, BOP_BLEND=1, BOP_EFFECTEX=13, BOP_MASK=4095,
       BOP_RGBAFILTER=4096, AH2OPT2_PREMULTIPLIEDIMAGES=8 };
int SemiTranspToAlpha(int);
@interface CFile : NSObject
- (unsigned short)readAUnsignedShort;
- (int)readAInt;
- (unsigned char)readAByte;
- (void)skipBytes:(NSUInteger)n;
@end
@interface CValue : NSObject
- (NSString*)getString;
- (int)getInt;
@end
enum { EFFECTPARAM_SURFACE = 3, GL_REPEAT = 0x2901 };
@class CImage;
@interface CImageBank : NSObject
- (unsigned short)addImage:(CImage*)source withXSpot:(short)x andYSpot:(short)y andXAP:(short)xa
                   andYAP:(short)ya andCount:(short)count;
- (CImage*)getImageFromHandle:(unsigned short)handle;
@end
@interface CEffectParam : NSObject {
@public NSString* name; int nValueType; unsigned short img_handle;
}
@end
@interface CEffectEx : NSObject {
@public int nParams; CEffectParam** eParams;
}
- (int)getIndexShader;
@end
@interface CRunApp : NSObject { @public int hdr2Options2; CImageBank* imageBank; COIList* OIList; CRenderer* renderer; }
- (NSData*)loadResourceData:(NSString*)path;
@end
@interface CRun : NSObject { @public CRunApp* rhApp; int rhWindowX,rhWindowY;
    int rh3WindowSx,rh3WindowSy,rh3DisplayX,rh3DisplayY,rh3Scrolling;
}
- (void)addBackdrop2:(CBkd2*)item;
- (CValue*)getTempDouble:(double)d;
- (CValue*)getTempValue:(int)n;
- (CValue*)getTempString:(NSString*)s;
@end
@interface CObjInfo : NSObject { @public NSString* oilName; }
@end
@interface CRSpr : NSObject { @public int rsEffect,rsEffectParam,rsEffectShader; }
@end
@interface CRCom : NSObject { @public BOOL rcChanged; float rcAngle,rcScaleX,rcScaleY; }
@end
@interface CObject : NSObject {
@public CObjInfo* hoOiList; CRSpr* ros; CRCom* roc; CEffectEx* hoEffect;
    int hoFlags,hoX,hoY,hoImgWidth,hoImgHeight,hoImgXSpot,hoImgYSpot,hoLayer; short hoOi;
}
- (int)fixedValue;
- (void)generateEvent:(int)event withParam:(int)param;
@end
@interface CExtension : CObject { @public CRunExtension* ext; }
- (CObject*)getObjectFromFixed:(int)ref;
- (CValue*)getExpParam;
@end
@interface CRunExtension : NSObject { @public CExtension* ho; CRun* rh; }
- (void)getZoneInfos;
@end
@interface CCndExtension : NSObject
- (NSString*)getParamExpString:(CRun*)run withNum:(int)index;
@end
@interface CActExtension : CCndExtension
- (CObject*)getParamObject:(CRun*)run withNum:(int)index;
- (short)getParamAltValue:(CRun*)run withNum:(int)index;
- (int)getParamExpression:(CRun*)run withNum:(int)index;
- (double)getParamExpDouble:(CRun*)run withNum:(int)index;
@end
@interface CBitmap : NSObject { @public unsigned int* data; }
- (id)initWithoutContext:(int)w withHeight:(int)h;
@end
@interface CTexture : NSObject { @public unsigned textureId; int textureWidth,textureHeight; }
- (void)updateTextureMode:(int)mode;
@end
@interface CImage : CTexture { @public unsigned int* data; NSUInteger dataLength; }
- (id)initWithWidth:(int)width andHeight:(int)height;
- (void)updateTextureMatrix;
+ (CImage*)loadBitmap:(CBitmap*)bitmap;
- (void)setResampling:(BOOL)enabled;
@end
class CRenderer {
public:
    struct { void* frameRtt; int width,height; } renderScene{};
    UIImage* readFBO(int);
    void setEffectShader(int);
    void setSurfaceTextureAtIndex(CTexture*, NSString*, int);
    void removeEffectShader();
    void renderScaledRotatedImageWrapAndFlip(CImage*,float,float,float,int,int,int,int,int,int,int,int,int,int,int,int,int,int,int,int);
    void renderScaledRotatedImage(CImage*,float,float,float,int,int,int,int,int,int,int,int,int);
};

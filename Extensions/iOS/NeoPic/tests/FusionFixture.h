#pragma once
#import <Foundation/Foundation.h>

// Only signatures touched by the exporter glue. No licensed SDK is needed in CI.
@class CCreateObjectInfo, CRunExtension, CRun, CValue;
enum { REFLAG_DISPLAY=1, BOP_COPY=0, BOP_BLEND=1, BOP_EFFECTEX=13, BOP_MASK=4095,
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
@end
enum { EFFECTPARAM_SURFACE = 3, GL_REPEAT = 0x2901 };
@class CImage;
@interface CImageBank : NSObject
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
@interface CRunApp : NSObject { @public int hdr2Options2; CImageBank* imageBank; }
- (NSData*)loadResourceData:(NSString*)path;
@end
@interface CRun : NSObject { @public CRunApp* rhApp; int rhWindowX,rhWindowY; }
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
    int hoX,hoY,hoImgWidth,hoImgHeight,hoImgXSpot,hoImgYSpot;
}
- (void)generateEvent:(int)event withParam:(int)param;
@end
@interface CExtension : CObject { @public CRunExtension* ext; }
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
- (double)getParamExpDouble:(CRun*)run withNum:(int)index;
@end
@interface CBitmap : NSObject { @public unsigned int* data; }
- (id)initWithoutContext:(int)w withHeight:(int)h;
@end
@interface CTexture : NSObject
- (void)updateTextureMode:(int)mode;
@end
@interface CImage : CTexture
+ (CImage*)loadBitmap:(CBitmap*)bitmap;
- (void)setResampling:(BOOL)enabled;
@end
class CRenderer {
public:
    void setEffectShader(int);
    void setSurfaceTextureAtIndex(CTexture*, NSString*, int);
    void removeEffectShader();
    void renderScaledRotatedImage(CImage*,float,float,float,int,int,int,int,int,int,int,int,int);
};

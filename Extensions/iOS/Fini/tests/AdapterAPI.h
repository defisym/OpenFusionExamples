// Additional declarations for compiling the exported adapter against the owned test model.
#import "RuntimeAPI.h"
#define TYPE_INT 0
@interface CRCom : NSObject { @public BOOL rcChanged; }
@end
@interface CRunApp (FiniTest)
- (NSString*)getPathForWriting:(NSString*)path;
@end
@interface CRun (FiniTest)
- (CValue*)getTempDouble:(double)value;
@end
@interface CValue (FiniTest)
- (int)getType;
- (double)getDouble;
- (void)forceInt:(int)value;
- (void)forceDouble:(double)value;
@end
@interface CObject (FiniTest)
- (int)fixedValue;
@end
@interface CExtension (FiniTest)
- (CObject*)getObjectFromFixed:(int)fixed;
@end
@interface CRVal (FiniTest)
- (NSString*)getString:(int)index;
- (void)setString:(int)index withString:(NSString*)text;
@end
@interface CActExtension (FiniTest)
- (double)getParamExpDouble:(CRun*)run withNum:(int)index;
- (NSString*)getParamFilename2:(CRun*)run withNum:(int)index;
@end

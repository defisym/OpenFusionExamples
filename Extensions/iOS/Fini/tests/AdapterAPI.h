// Additional declarations for compiling the exported adapter against the owned test model.
#import "RuntimeAPI.h"
#define TYPE_INT 0
@interface CRunApp (FiniTest)
- (NSString*)getPathForWriting:(NSString*)path;
@end
@interface CValue (FiniTest)
- (int)getType;
- (void)forceInt:(int)value;
- (void)forceDouble:(double)value;
@end
@interface CRVal (FiniTest)
- (NSString*)getString:(int)index;
- (void)setString:(int)index withString:(NSString*)text;
@end
@interface CActExtension (FiniTest)
- (NSString*)getParamFilename2:(CRun*)run withNum:(int)index;
@end

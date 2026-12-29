#import "RuntimeAPI.h"

@interface CRunApp (SplitterTest)
- (NSString*)getPathForWriting:(NSString*)path;
@end
@interface CExtension (SplitterTest)
- (int)fixedValue;
@end
@interface CActExtension (SplitterTest)
- (NSString*)getParamFilename2:(CRun*)run withNum:(int)index;
@end

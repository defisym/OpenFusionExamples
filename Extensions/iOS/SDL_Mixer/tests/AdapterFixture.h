#import "RuntimeAPI.h"
// Declarations supplementing the repository's generic Runtime test model.
@interface CRunApp (MixerFixture)
- (NSString*)getPathForWriting:(NSString*)path;
@end
@interface CRun (MixerFixture)
- (CValue*)getTempDouble:(double)value;
@end
@interface CActExtension (MixerFixture)
- (double)getParamExpDouble:(CRun*)run withNum:(int)i;
@end
